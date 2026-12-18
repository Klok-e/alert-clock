"""NEPTUN tracks turned into the snapshot's counts, nearest track and markers."""

from __future__ import annotations

import math
from dataclasses import dataclass
from datetime import datetime

from . import geo
from .wire import KIND_UNKNOWN, KINDS, MAX_MARKERS, MAX_NEAR, MAX_TRAIL, Marker, track_id_hash


@dataclass(frozen=True)
class PredictionLimits:
    horizon_s: float
    max_distance_km: float


# NEPTUN SDK prediction limits.
PREDICTION_LIMITS = {
    "uav": PredictionLimits(720, 18),
    "recon": PredictionLimits(720, 12),
    "fpv": PredictionLimits(600, 10),
    "missile": PredictionLimits(300, 30),
    "ballistic": PredictionLimits(90, 20),
    "kab": PredictionLimits(240, 10),
    "aircraft": PredictionLimits(360, 24),
    "unknown": PredictionLimits(360, 10),
}
# NEPTUN's map assumes these for a track with a heading and no velocity; 0 keeps it still.
TYPICAL_SPEED_KMH = {
    "uav": 150.0, "recon": 120.0, "fpv": 60.0, "missile": 400.0,
    "ballistic": 0.0, "kab": 0.0, "aircraft": 0.0, "unknown": 80.0,
}
TRAIL_WINDOW_S = 900
OFFSCREEN_MARGIN_PX = 24
MAX_UNCERTAINTY_PX = 200
KEEP_FACTOR = 1.5  # tracks within 1.5 x the map radius count as nearby
_KIND_ALIASES = {"mig31k": "aircraft"}


def parse_time(text: object) -> float | None:
    if not isinstance(text, str) or not text:
        return None
    try:
        return datetime.fromisoformat(text.replace("Z", "+00:00")).timestamp()
    except ValueError:
        return None


def _number(value: object) -> float | None:
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value):
        return None
    return float(value)


@dataclass
class Track:
    id: str
    kind: int
    lat: float
    lon: float
    heading: int
    speed_kmh: float
    observed: float | None
    uncertainty_km: float
    approximate: bool
    stale: bool
    advisory: bool
    area_only: bool
    region: str
    region_key: str
    trail: list[tuple[float, float, float]]


@dataclass(frozen=True)
class Report:
    """A reported position and heading, and when NEPTUN first gave them.

    NEPTUN renews confirmedAt and updatedAt when another source repeats a report, without moving
    the position, so motion at an assumed speed starts from the first report.
    """
    place: tuple
    since: float | None


def next_report(previous: Report | None, item: dict) -> Report:
    place = (item.get("lat"), item.get("lon"), item.get("heading"))
    if previous is not None and previous.place == place and previous.since is not None:
        return previous
    return Report(place, parse_time(item.get("confirmedAt")) or parse_time(item.get("updatedAt")))


def parse_track(item: dict, report: Report | None = None) -> Track | None:
    """None for resolved or unusable entries. `report` defaults to one made from `item` alone."""
    if not isinstance(item, dict) or item.get("status") == "resolved":
        return None
    lat, lon = _number(item.get("lat")), _number(item.get("lon"))
    if lat is None or lon is None or abs(lat) > 90 or abs(lon) > 180:
        return None
    kind_name = str(item.get("type"))
    kind_name = _KIND_ALIASES.get(kind_name, kind_name)
    kind = KINDS.index(kind_name) if kind_name in KINDS else KIND_UNKNOWN
    velocity = item.get("velocity") if isinstance(item.get("velocity"), dict) else {}
    bearing, speed = _number(velocity.get("bearingDeg")), _number(velocity.get("speedKmh"))
    observed = parse_time(item.get("confirmedAt"))
    heading = _number(item.get("heading"))
    if item.get("status") != "active":
        speed = 0.0
    elif bearing is not None and speed is not None and observed is not None:
        heading = bearing
    else:
        if speed is None:
            speed = TYPICAL_SPEED_KMH[KINDS[kind]]
        observed = (report or next_report(None, item)).since
    trail = []
    for point in item.get("trail") or []:
        if isinstance(point, dict):
            plat, plon, t = _number(point.get("lat")), _number(point.get("lon")), parse_time(point.get("t"))
            if plat is not None and plon is not None and t is not None:
                trail.append((plat, plon, t))
    return Track(
        id=str(item.get("id", "")),
        kind=kind,
        lat=lat, lon=lon,
        heading=-1 if heading is None else round(heading % 360) % 360,
        speed_kmh=max(0.0, min(speed, 20000.0)),
        observed=observed,
        uncertainty_km=max(0.0, min(_number(item.get("uncertaintyKm")) or 0.0, 500.0)),
        approximate=item.get("positionQuality") == "approx",
        stale=item.get("status") == "stale",
        advisory=item.get("advisory") is True,
        area_only=item.get("areaOnly") is True,
        region=str(item.get("region") or ""),
        region_key=str(item.get("regionKey") or ""),
        trail=sorted(trail, key=lambda p: p[2]),
    )


def predicted(track: Track, now: float) -> tuple[float, float]:
    """NEPTUN prediction, bounded by the threat type's time and distance limits."""
    if track.heading < 0 or track.speed_kmh <= 0 or track.observed is None or now <= track.observed:
        return (track.lat, track.lon)
    limits = PREDICTION_LIMITS[KINDS[track.kind]]
    elapsed = min(now - track.observed, limits.horizon_s)
    distance = min(limits.max_distance_km, track.speed_kmh * elapsed / 3600)
    return geo.destination((track.lat, track.lon), track.heading, distance)


@dataclass
class Picture:
    threats_in_watch: int = 0
    area_only_in_region: int = 0
    nearest_km: float | None = None
    nearest: Track | None = None
    markers: list[Marker] | None = None
    near: list[tuple[int, int]] | None = None  # (id hash, kind) of the tracks in watch, nearest first


def build(tracks: list[Track], home: tuple[float, float], map_radius_km: float, watch_radius_km: float,
          now: float, oblast_key: str | None, oblast_names: tuple[str, ...]) -> Picture:
    projection = geo.Projection(home, map_radius_km)
    keep_km = map_radius_km * KEEP_FACTOR
    picture = Picture(markers=[])
    candidates: list[tuple[float, Track, tuple[float, float]]] = []
    in_watch: list[tuple[float, Track]] = []
    for track in tracks:
        if track.area_only:
            if (oblast_key and track.region_key == oblast_key) or (track.region and track.region in oblast_names):
                picture.area_only_in_region += 1
            continue
        position = predicted(track, now)
        distance = geo.distance_km(home, position)
        if not track.advisory and distance <= watch_radius_km:
            picture.threats_in_watch += 1
            in_watch.append((distance, track))
        if distance <= keep_km:
            candidates.append((distance, track, position))
    in_watch.sort(key=lambda c: c[0])
    picture.near = [(track_id_hash(track.id), track.kind) for _, track in in_watch[:MAX_NEAR]]
    candidates.sort(key=lambda c: c[0])
    if candidates:
        picture.nearest_km, picture.nearest = candidates[0][0], candidates[0][1]
    for distance, track, position in candidates:
        x, y = projection.project(position)
        if not (-OFFSCREEN_MARGIN_PX <= x <= geo.SCREEN + OFFSCREEN_MARGIN_PX
                and -OFFSCREEN_MARGIN_PX <= y <= geo.SCREEN + OFFSCREEN_MARGIN_PX):
            continue
        trail = [p for p in track.trail if now - TRAIL_WINDOW_S <= p[2] <= now]
        if len(trail) > MAX_TRAIL:
            trail = [trail[round(i * (len(trail) - 1) / (MAX_TRAIL - 1))] for i in range(MAX_TRAIL)]
        anchor = projection.project((track.lat, track.lon))
        uncertainty = 0
        if track.approximate and track.uncertainty_km > 0:
            uncertainty = min(MAX_UNCERTAINTY_PX, round(track.uncertainty_km * projection.px_per_km))
        picture.markers.append(Marker(
            x, y, track.heading, track.kind, track.approximate, track.stale, track.advisory, uncertainty,
            [projection.project((lat, lon)) for lat, lon, _ in trail],
            anchor if anchor != (x, y) else None))
        if len(picture.markers) == MAX_MARKERS:
            break
    return picture
