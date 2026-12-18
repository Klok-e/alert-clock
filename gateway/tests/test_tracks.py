import mock_server
from alert_gateway import tracks, geo, wire


def area_only(track_id, region, region_key):
    return tracks.parse_track(mock_server.track(track_id, "uav", 0, 50, area_only=True, region=region,
                                                region_key=region_key))


def test_area_only_tracks_count_for_the_home_oblast_by_key_or_name():
    # NEPTUN's "region" wording varies; "regionKey" matches the region files' keys.
    feed = [
        area_only("by_key", "Kyiv region", "київська"),
        area_only("by_name", "Київська область", ""),
        area_only("elsewhere", "Чернігівська область", "чернігівська"),
    ]
    picture = tracks.build(feed, mock_server.HOME_VYSHHOROD, 30, 25, mock_server.OBSERVED_UNIX,
                           "київська", ("Київська область",))

    assert picture.area_only_in_region == 2
    assert picture.markers == []  # no position to draw


def test_near_list_names_the_tracks_that_count_in_watch_nearest_first():
    # The clock beeps for IDs it has not seen near; the list must hold exactly what
    # threats_in_watch counts, stale tracks included and advisories never.
    feed = [tracks.parse_track(raw) for raw in [
        mock_server.track("far", "uav", 0, 40, heading=90, speed=0),
        mock_server.track("advisory", "mig31k", 90, 3, heading=90, speed=0, advisory=True),
        mock_server.track("stale", "kab", 180, 9, heading=90, speed=0, status="stale"),
        mock_server.track("ballistic", "ballistic", 270, 4, heading=90, speed=0),
    ] + [mock_server.track(f"swarm_{i}", "uav", i * 30, 15 + i, heading=90, speed=0) for i in range(8)]]
    feed.append(area_only("area", "Київська область", "київська"))
    picture = tracks.build(feed, mock_server.HOME, 30, 25, mock_server.OBSERVED_UNIX, "київська",
                           ("Київська область",))

    assert picture.threats_in_watch == 10
    assert picture.near == [(wire.track_id_hash(i), wire.KINDS.index(k)) for i, k in
                            [("ballistic", "ballistic"), ("stale", "kab")] + [(f"swarm_{i}", "uav") for i in range(6)]]
    assert wire.track_id_hash("ballistic") == wire.track_id_hash("ballistic") != wire.track_id_hash("stale")


def test_near_list_survives_the_wire():
    snapshot = wire.Snapshot(threats_in_watch=2, near=[(0xBEEF, 4), (1, 0)])
    decoded = wire.decode_snapshot(wire.encode_snapshot(snapshot, 7, bytes(32)), bytes(32), 7)
    assert decoded.near == [(0xBEEF, 4), (1, 0)]


def moved_km(raw, seconds):
    parsed = tracks.parse_track(raw)
    return geo.distance_km((parsed.lat, parsed.lon), tracks.predicted(parsed, mock_server.OBSERVED_UNIX + seconds))


def without_velocity(kind="uav", **changes):
    raw = mock_server.track("motion", kind, 0, 2, heading=90)
    raw.pop("velocity")
    raw.update(changes)
    return raw


def test_tracks_without_an_active_status_a_heading_or_a_time_stay_still():
    for changes in ({"status": "stale"}, {"heading": None}, {"confirmedAt": None, "updatedAt": None}):
        assert moved_km(without_velocity(**changes), 120) == 0
    for changes in ({}, {"confirmedAt": None}, {"velocity": {"speedKmh": 0}}):  # a reported speed of 0
        assert moved_km({**mock_server.track("motion", "uav", 0, 2, heading=90, speed=0), **changes}, 120) == 0


def test_a_malformed_type_counts_as_unknown():
    for kind in (["uav"], {}, None):
        assert tracks.parse_track(without_velocity(type=kind)).kind == wire.KIND_UNKNOWN


def test_a_heading_without_velocity_moves_at_the_typical_speed_of_its_type():
    # NEPTUN's public feed sends no velocity; guessed headings (presumptiveCourse) often lack confirmedAt.
    for kind, km in {"uav": 2.5, "recon": 2, "fpv": 1, "missile": 400 / 60, "unknown": 80 / 60,
                     "ballistic": 0, "kab": 0, "mig31k": 0}.items():
        assert abs(moved_km(without_velocity(kind), 60) - km) < 0.01
    assert abs(moved_km(without_velocity(confirmedAt=None, presumptiveCourse=True), 60) - 2.5) < 0.01


def test_kind_specific_motion_caps_limit_time_and_distance():
    # With 1,200 km/h, the time caps would exceed each distance cap; both bounds matter.
    caps = {
        "uav": (12, 18), "recon": (12, 12), "fpv": (10, 10), "missile": (5, 30),
        "kab": (4, 10), "ballistic": (1.5, 20), "aircraft": (6, 24), "unknown": (6, 10),
    }
    for kind, (minutes, distance_cap) in caps.items():
        slow = tracks.parse_track(mock_server.track(kind, kind, 0, 1, heading=90, speed=60))
        slow_position = tracks.predicted(slow, mock_server.OBSERVED_UNIX + 3600)
        assert abs(geo.distance_km((slow.lat, slow.lon), slow_position) - minutes) < 0.1

        fast = tracks.parse_track(mock_server.track(kind, kind, 0, 1, heading=90, speed=1200))
        fast_position = tracks.predicted(fast, mock_server.OBSERVED_UNIX + 3600)
        assert abs(geo.distance_km((fast.lat, fast.lon), fast_position) - distance_cap) < 0.1


def test_trail_keeps_recent_history_evenly_sampled_and_separate_from_prediction():
    raw = mock_server.track("trail", "uav", 0, 2, heading=90, speed=100)
    reported = (raw["lat"], raw["lon"])
    raw["trail"] = [
        {"lat": mock_server.HOME[0], "lon": mock_server.HOME[1] + i / 100,
         "t": mock_server.iso(mock_server.OBSERVED_UNIX - 600 + i * 30)}
        for i in range(20)
    ]
    parsed = tracks.parse_track(raw)
    picture = tracks.build([parsed], mock_server.HOME, 30, 25,
                           mock_server.OBSERVED_UNIX + 300, None, ())
    marker = picture.markers[0]
    projection = geo.Projection(mock_server.HOME, 30)

    assert len(marker.trail) == 6
    all_points = [projection.project((p["lat"], p["lon"])) for p in raw["trail"]]
    selected = [all_points.index(p) for p in marker.trail]
    assert selected[0] == 0
    assert selected[-1] == 19
    assert all(3 <= right - left <= 4 for left, right in zip(selected, selected[1:]))
    assert marker.anchor == projection.project(reported)
    assert marker.anchor != (marker.x, marker.y)
