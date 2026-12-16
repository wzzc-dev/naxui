#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
COMPARATOR="$ROOT/scripts/ci/check-ui-benchmark-regression.py"
TMP="$(mktemp -d "${TMPDIR:-/tmp}/naxui-macos-aqua.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT

fail() {
    echo "FAIL: $*" >&2
    exit 1
}

cat > "$TMP/fixture.py" <<'PY'
import copy
import json
from pathlib import Path
import sys


SCENES = (
    "counter",
    "idlelist",
    "list",
    "grid",
    "document",
    "tree",
    "select",
    "textarea",
    "arabic",
    "cards",
    "hover",
    "typing",
    "repaint",
    "largelist",
    "largefull",
    "largecards",
)
IDLE = {"counter", "idlelist"}


def baseline_document():
    scenes = {}
    for scene in SCENES:
        if scene in IDLE:
            scenes[scene] = {
                "startupPeakMemory": {"median": 100.0 * 1024 * 1024},
                "idleMemory": {"median": 50.0 * 1024 * 1024},
            }
        else:
            scenes[scene] = {
                "cpuMsPerFrame": {"median": 10.0},
                "fps": {"median": 60.0},
            }
    return {
        "date": "2026-12-13T08:01:08Z",
        "commit": "fixture-baseline",
        "runs": 3,
        "warmup": 20,
        "frames": 120,
        "frameworks": {"naxui": {"scenes": scenes}},
    }


def write(path, document):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(document, indent=2) + "\n")


mode = sys.argv[1]
output = Path(sys.argv[2])
if mode == "baseline":
    write(output, baseline_document())
    raise SystemExit(0)

document = json.loads(Path(sys.argv[3]).read_text())
if mode == "scale":
    cpu_factor = float(sys.argv[4])
    fps_factor = float(sys.argv[5])
    for scene in SCENES:
        metrics = document["frameworks"]["naxui"]["scenes"][scene]
        if scene not in IDLE:
            metrics["cpuMsPerFrame"]["median"] *= cpu_factor
            metrics["fps"]["median"] *= fps_factor
elif mode == "missing":
    del document["frameworks"]["naxui"]["scenes"][sys.argv[4]]
elif mode == "framework":
    document["frameworks"][sys.argv[4]] = copy.deepcopy(
        document["frameworks"]["naxui"]
    )
elif mode == "rename":
    scenes = document["frameworks"]["naxui"]["scenes"]
    scenes[sys.argv[5]] = scenes.pop(sys.argv[4])
else:
    raise SystemExit(f"unknown fixture mode: {mode}")
write(output, document)
PY

BASELINE="$TMP/baseline/records/results.json"
python3 "$TMP/fixture.py" baseline "$BASELINE"

run_case() {
    local expected_status="$1"
    local name="$2"
    local expected_text="$3"
    shift 3

    set +e
    output="$("$@" 2>&1)"
    status=$?
    set -e
    if [[ "$status" -ne "$expected_status" ]]; then
        printf '%s\n' "$output" >&2
        fail "$name exited $status; expected $expected_status"
    fi
    if [[ -n "$expected_text" ]] && ! grep -Fq "$expected_text" <<<"$output"; then
        printf '%s\n' "$output" >&2
        fail "$name did not contain expected text: $expected_text"
    fi
}

PYTHONPYCACHEPREFIX="$TMP/pycache" python3 -m py_compile "$COMPARATOR"

CANDIDATE="$TMP/candidate-pass.json"
python3 "$TMP/fixture.py" scale "$CANDIDATE" "$BASELINE" 1.049 0.951
run_case 0 "pass at +4.9% CPU and -4.9% FPS" "Result: **PASS**" \
    python3 "$COMPARATOR" "$CANDIDATE" --baseline "$BASELINE"

CANDIDATE="$TMP/candidate-fail.json"
python3 "$TMP/fixture.py" scale "$CANDIDATE" "$BASELINE" 1.051 0.949
run_case 1 "fail at +5.1% CPU and -5.1% FPS" "Result: **FAIL**" \
    python3 "$COMPARATOR" "$CANDIDATE" --baseline "$BASELINE"

CANDIDATE="$TMP/candidate-missing.json"
python3 "$TMP/fixture.py" missing "$CANDIDATE" "$BASELINE" document
run_case 2 "missing scene" "missing scene(s): document" \
    python3 "$COMPARATOR" "$CANDIDATE" --baseline "$BASELINE"

CANDIDATE="$TMP/candidate-wrong-id.json"
python3 "$TMP/fixture.py" framework "$CANDIDATE" "$BASELINE" mygo
run_case 2 "framework id mismatch" "must contain exactly one NaxUI framework" \
    python3 "$COMPARATOR" "$CANDIDATE" --baseline "$BASELINE"

CANDIDATE="$TMP/candidate-wrong-name.json"
python3 "$TMP/fixture.py" rename "$CANDIDATE" "$BASELINE" document document-renamed
run_case 2 "scene name mismatch" "missing scene(s): document" \
    python3 "$COMPARATOR" "$CANDIDATE" --baseline "$BASELINE"

echo "macos_aqua_regression_test: OK: pass, fail, missing scene, id mismatch, name mismatch"
