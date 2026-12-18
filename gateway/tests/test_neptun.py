import json

import mock_server
from alert_gateway import neptun


def make_neptun():
    clock = neptun.Clock()
    clock.set(1_000_000.0)
    return neptun.Neptun(config=None, clock=clock, on_change=lambda: None), clock


def test_heartbeats_keep_a_source_fresh_only_while_its_rest_fetch_succeeds():
    # NEPTUN's stream sends heartbeats even when its data has stopped updating. A heartbeat
    # vouches for a source only after that source's latest REST fetch worked.
    feed, clock = make_neptun()
    feed.handle_frame('{"type":"alerts","data":{"raions":[],"oblasts":[]}}')
    feed.sources["alerts"].rest_ok = True
    feed.sources["threats"].rest_ok = False  # its REST fetch failed

    clock.set(clock.now() + 200)
    feed.handle_frame('{"type":"heartbeat"}')

    assert not feed.sources["alerts"].stale(clock.now())
    assert feed.sources["threats"].stale(clock.now())


def test_a_repeated_report_does_not_restart_assumed_motion():
    # NEPTUN renews confirmedAt when a source repeats a report; restarting from it would make
    # the marker jump back to the reported position on every repeat.
    feed, _ = make_neptun()
    first = mock_server.track("t", "uav", 0, 10, heading=90)
    first.pop("velocity")
    repeated = {**first, "confirmedAt": mock_server.iso(mock_server.OBSERVED_UNIX + 60)}
    moved = {**repeated, "lat": first["lat"] + 0.1}

    feed.apply_threats([first])
    feed.handle_frame(json.dumps({"type": "upsert", "data": repeated}))
    assert feed.reports["t"].since == mock_server.OBSERVED_UNIX
    feed.apply_threats([repeated])
    assert feed.reports["t"].since == mock_server.OBSERVED_UNIX

    feed.handle_frame(json.dumps({"type": "upsert", "data": moved}))
    assert feed.reports["t"].since == mock_server.OBSERVED_UNIX + 60

    feed.handle_frame('{"type":"remove","data":{"id":"t"}}')
    assert feed.reports == {}
