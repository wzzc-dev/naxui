#!/usr/bin/env python3
"""Check retained rows, focus and paint through the native smoke controls."""
import os
from pathlib import Path
import runpy
import sys
import time

controls = runpy.run_path(str(Path(__file__).with_name("window-controls.py")))
find, center = controls["find"], controls["center"]
framehash, nodes = controls["framehash"], controls["nodes"]
directory = Path(sys.argv[2])
os.environ["NAXUI_PROBE_STRUCTURE"] = "1"
with controls["launch"](Path(sys.argv[1]), directory) as window:
    tree = window.a11y("initial")
    color = "click " + center(find(tree, "button", "Color"))
    hashes = []
    for i in range(3):
        window.send(color)
        time.sleep(0.3)
        hashes.append(framehash(window.state(f"color{i}")))
    assert hashes[0] == hashes[2] and hashes[0] != hashes[1], hashes
    window.send("click " + center(find(tree, "textbox", "Row A")))
    window.send("type-exact x")
    tree = window.a11y("moved")
    row = find(tree, "textbox", "Row A")
    assert row["focused"] and row["value"] == "x", row
    assert find(tree, "text", "Row C 0")["y"] < row["y"], row
    find(tree, "text", "Details")
    window.send("type-exact y")
    assert find(window.a11y("typed"), "textbox", "Row A")["value"] == "xy"
    window.send("click " + center(find(tree, "button", "Remove")))
    tree = window.a11y("removed")
    find(tree, "text", "Row C 1")
    assert not {"Row A", "Details", "Row B 1"} & {node["label"] for node in nodes(tree)}
    window.send("close")
    assert window.process.wait(timeout=8) == 0
    log = window.log.read_text().splitlines()
    paint = log[log.index("PROBE color"):log.index("PROBE edit")]
    assert paint.count("PROBE color") == 3 and "PROBE measure paint sentinel" not in paint
    assert "PROBE measure paint sentinel" in log[log.index("PROBE edit"):]
    for marker in ["view", "factory A", "factory B", "factory C", "read B"]:
        assert log.count("PROBE " + marker) == 1, (marker, log)
    print(f"Paint framebuffer hashes A/B/A = {'/'.join(hashes)}")
    print(f"Moved textbox path={row['path']} focused={row['focused']} value={row['value']!r}")
    print("Factory calls A/B/C = 1/1/1. Removed B binding evaluations after unmount = 0.")
    print("[PASS] Paint binding toggled framebuffer, conditional child inserted/removed, "
          "keyed rows retained focus/caret and disposed removed observers; one root evaluation.")
