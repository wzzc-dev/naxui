#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BIN="${NAXUI_SMOKE_BIN:-$ROOT/build-linux/scroll-interaction}"
OUTDIR="${NAXUI_SMOKE_OUTDIR:-$ROOT/build-linux/smoke/scroll-interaction}"
TITLE="NaxUI Scroll Interaction"
QUERY="$ROOT/tests/smoke/linux_a11y_query.py"

for tool in xvfb-run xdotool xprop python3 gcc; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "error: $tool is required for the Linux scroll interaction smoke" >&2
        exit 2
    fi
done
if ! pkg-config --exists x11 libpng 2>/dev/null; then
    echo "error: libX11/libpng development headers are required" >&2
    exit 2
fi

if [[ -z "${DISPLAY:-}" ]]; then
    exec xvfb-run -a -s "-screen 0 900x700x24" "$0" "$@"
fi

mkdir -p "$OUTDIR"
CAPTURE="$OUTDIR/x11_capture"
gcc -O2 -Wall -Wextra -o "$CAPTURE" \
    "$ROOT/tests/smoke/x11_capture.c" -lX11 -lpng

if [[ ! -x "$BIN" ]]; then
    NAXUI_BUILD_SUPPORT_BINARIES=0 "$ROOT/scripts/build-native.sh" \
        "$ROOT/examples/scroll_interaction/scroll_interaction.n" "$BIN"
fi

APP_PID=""
OPENBOX_PID=""
cleanup() {
    if [[ -n "$APP_PID" ]]; then
        kill "$APP_PID" 2>/dev/null || true
        wait "$APP_PID" 2>/dev/null || true
    fi
    if [[ -n "$OPENBOX_PID" ]]; then
        kill "$OPENBOX_PID" 2>/dev/null || true
    fi
}
trap cleanup EXIT

if command -v openbox >/dev/null 2>&1; then
    openbox >"$OUTDIR/openbox.log" 2>&1 &
    OPENBOX_PID=$!
    sleep 0.4
fi

"$BIN" >"$OUTDIR/app.log" 2>&1 &
APP_PID=$!

W=""
for _ in $(seq 1 300); do
    W="$(xdotool search --onlyvisible --name "$TITLE" 2>/dev/null | tail -n 1 || true)"
    if [[ -n "$W" ]]; then
        break
    fi
    if ! kill -0 "$APP_PID" 2>/dev/null; then
        cat "$OUTDIR/app.log" >&2
        echo "error: scroll interaction app exited before creating a window" >&2
        exit 1
    fi
    sleep 0.1
done
if [[ -z "$W" ]]; then
    cat "$OUTDIR/app.log" >&2
    echo "error: scroll interaction window did not appear" >&2
    exit 1
fi
xdotool windowactivate "$W" 2>/dev/null || true
xdotool windowfocus --sync "$W" 2>/dev/null || true
sleep 0.5
WINHEX="$(printf '0x%x' "$W")"

fail() {
    echo "FAIL $*" >&2
    echo "---- app.log ----" >&2
    cat "$OUTDIR/app.log" >&2
    exit 1
}

query() {
    python3 "$QUERY" "$W" "$@"
}

read_status() {
    local line=""
    for _ in $(seq 1 30); do
        line="$(query status 2>/dev/null || true)"
        if [[ -n "$line" ]]; then
            printf '%s\n' "$line"
            return 0
        fi
        sleep 0.1
    done
    return 1
}

state_values() {
    local line="$1"
    local inner outer tree
    read -r inner outer tree <<<"$(sed -n \
        's/^state inner=\([-0-9]*\) outer=\([-0-9]*\) tree=\([-0-9]*\)$/\1 \2 \3/p' \
        <<<"$line")" || true
    printf '%s %s %s\n' "$inner" "$outer" "$tree"
}

wait_state() {
    local want_inner="$1" want_outer="$2" want_tree="$3"
    local line inner outer tree
    for _ in $(seq 1 50); do
        line="$(read_status || true)"
        read -r inner outer tree <<<"$(state_values "$line")" || true
        if [[ "$inner" == "$want_inner" && "$outer" == "$want_outer" &&
              "$tree" == "$want_tree" ]]; then
            printf 'PASS state inner=%s outer=%s tree=%s\n' \
                "$inner" "$outer" "$tree"
            return 0
        fi
        sleep 0.1
    done
    fail "state ${inner:-?}/${outer:-?}/${tree:-?}, expected " \
        "${want_inner}/${want_outer}/${want_tree}"
}

wait_focus() {
    local expected="$1"
    local got
    for _ in $(seq 1 50); do
        got="$(query focused 2>/dev/null | head -n 1 || true)"
        if [[ "$got" == "$expected" ]]; then
            printf 'PASS focus %s\n' "$expected"
            return 0
        fi
        sleep 0.1
    done
    fail "focus '${got:-}', expected '$expected'"
}

move_to() {
    xdotool mousemove --window "$W" "$1" "$2"
}

click_at() {
    move_to "$1" "$2"
    xdotool click 1
}

press_key() {
    xdotool key "$1"
}

sample() {
    "$CAPTURE" --sample "$WINHEX" "$1,$2" |
        sed -n 's/.*rgb=#\([0-9a-fA-F]*\).*/\1/p'
}

shot() {
    "$CAPTURE" "$WINHEX" "$OUTDIR/$1.png"
}

png_hash() {
    sha256sum "$OUTDIR/$1.png" | awk '{print $1}'
}

echo "== launch real GTK3/GtkGLArea scroll-interaction window =="
echo "PASS window id=$W title=$TITLE"
shot initial >/dev/null
INITIAL_HASH="$(png_hash initial)"
echo "PASS initial screenshot $OUTDIR/initial.png hash=$INITIAL_HASH"

wait_state 0 0 0
INITIAL_ROOT_Y="$(query rooty)"
if [[ "$INITIAL_ROOT_Y" != "538" ]]; then
    fail "initial root scroll position $INITIAL_ROOT_Y, expected 538"
fi

read -r OUTER_X OUTER_Y OUTER_W OUTER_H <<<"$(query bounds 0.3)"
read -r BUTTON_X BUTTON_Y BUTTON_W BUTTON_H <<<"$(query bounds 0.3.0.0)"
if [[ "$OUTER_W" -lt 100 || "$OUTER_H" -lt 100 ||
      "$BUTTON_W" -le 0 || "$BUTTON_H" -le 0 ]]; then
    fail "scroll container or focus button has empty bounds"
fi
TRACK_X=$((OUTER_X + OUTER_W - 10))
TRACK_Y=$((OUTER_Y + 2))
TRACK_H=$((OUTER_H - 4))

move_to $((OUTER_X + 100)) $((OUTER_Y + 120))
xdotool click 5
wait_state 0 40 0
xdotool click 5
wait_state 0 80 0
xdotool click 4
wait_state 0 40 0
xdotool click 4
wait_state 0 0 0
echo "PASS wheel scroll drives the outer container and returns to top"

move_to $((OUTER_X + 100)) $((OUTER_Y + 120))
sleep 0.4
IDLE_TOP="$(sample $((TRACK_X + 5)) $((TRACK_Y + 10)))"
IDLE_TRACK="$(sample $((TRACK_X + 5)) $((TRACK_Y + TRACK_H - 10)))"
IDLE_LEFT="$(sample $((TRACK_X - 5)) $((TRACK_Y + 30)))"
if [[ -z "$IDLE_TOP" || -z "$IDLE_TRACK" || -z "$IDLE_LEFT" ]]; then
    fail "could not sample the idle scrollbar"
fi
if [[ "$IDLE_TOP" == "$IDLE_TRACK" ]]; then
    fail "scrollbar thumb and track share one color: $IDLE_TOP"
fi

move_to $((TRACK_X + 5)) $((TRACK_Y + 30))
sleep 0.5
HOVER_TOP="$(sample $((TRACK_X + 5)) $((TRACK_Y + 10)))"
HOVER_TRACK="$(sample $((TRACK_X + 5)) $((TRACK_Y + TRACK_H - 10)))"
HOVER_LEFT="$(sample $((TRACK_X - 5)) $((TRACK_Y + 30)))"
shot hover >/dev/null
if [[ "$HOVER_TOP" == "$IDLE_TOP" && "$HOVER_TRACK" == "$IDLE_TRACK" ]]; then
    fail "scrollbar hover did not change the strip colors"
fi
if [[ "$HOVER_LEFT" != "$IDLE_LEFT" ]]; then
    fail "scrollbar hover leaked outside the strip"
fi
echo "PASS scrollbar hover idle=$IDLE_TOP/$IDLE_TRACK hover=$HOVER_TOP/$HOVER_TRACK"

move_to $((TRACK_X + 5)) $((TRACK_Y + 20))
xdotool mousedown 1
sleep 0.1
for offset in 40 80 140 200 260 $((TRACK_H - 10)); do
    move_to $((TRACK_X + 5)) $((TRACK_Y + offset))
    sleep 0.1
done
xdotool mouseup 1
wait_state 0 168 0
shot after-drag >/dev/null
echo "PASS thumb drag scrolls to the outer limit and releases"

move_to $((OUTER_X + 100)) $((OUTER_Y + 120))
sleep 0.5
DRAG_TOP="$(sample $((TRACK_X + 5)) $((TRACK_Y + 10)))"
DRAG_BOTTOM="$(sample $((TRACK_X + 5)) $((TRACK_Y + TRACK_H - 10)))"
if [[ "$DRAG_TOP" != "$IDLE_TRACK" ]]; then
    fail "thumb did not leave the top of the track: $DRAG_TOP != $IDLE_TRACK"
fi
if [[ "$DRAG_BOTTOM" != "$IDLE_TOP" ]]; then
    fail "thumb did not arrive at the bottom of the track: " \
        "$DRAG_BOTTOM != $IDLE_TOP"
fi
echo "PASS thumb pixels moved top=$DRAG_TOP bottom=$DRAG_BOTTOM"

read -r TREE_X TREE_Y TREE_W TREE_H <<<"$(query bounds 0.3.3.0)"
click_at $((TRACK_X + 5)) $((TREE_Y + 10))
wait_state 0 0 0
if [[ -n "$(query focused)" ]]; then
    fail "scrollbar click over tree content leaked focus: $(query focused)"
fi
echo "PASS scrollbar consumes clicks that overlap tree content"

click_at $((BUTTON_X + BUTTON_W / 2)) $((BUTTON_Y + BUTTON_H / 2))
wait_focus "focus target"
press_key Down
wait_state 40 0 0
press_key Down
wait_state 80 0 0
press_key Down
wait_state 90 30 0
echo "PASS nested keyboard Down consumes inner then parent actual deltas"

press_key Prior
wait_state 30 30 0
press_key Prior
wait_state 0 0 0
press_key Prior
wait_state 0 0 0
echo "PASS PageUp consumes inner then parent without duplicate delta"

press_key End
wait_state 90 0 0
press_key End
wait_state 90 168 0
ROOT_Y_BEFORE="$(query rooty)"
press_key End
wait_state 90 168 0
ROOT_Y_AFTER="$(query rooty)"
if [[ "$ROOT_Y_AFTER" -ge "$ROOT_Y_BEFORE" ]]; then
    fail "End did not fall back to the root: y $ROOT_Y_BEFORE -> $ROOT_Y_AFTER"
fi
echo "PASS End reaches nested bounds and falls back to root"

press_key Home
wait_state 0 168 0
press_key Home
wait_state 0 0 0
press_key Home
wait_state 0 0 0
if [[ "$(query rooty)" != "538" ]]; then
    fail "Home did not restore the root: $(query rooty), expected 538"
fi
echo "PASS Home unwinds inner, parent, then root"

press_key Next
wait_state 60 0 0
press_key Next
wait_state 90 30 0
echo "PASS PageDown consumes inner then parent actual deltas"

read -r INPUT_X INPUT_Y INPUT_W INPUT_H <<<"$(query bounds 0.3.1)"
click_at $((INPUT_X + INPUT_W / 2)) $((INPUT_Y + INPUT_H / 2))
wait_focus "text target"
press_key Down
wait_state 90 30 0
echo "PASS text input keeps its keyboard handling"

read -r NODE_X NODE_Y NODE_W NODE_H <<<"$(query bounds 0.3.3.0)"
click_at $((NODE_X + NODE_W / 2)) $((NODE_Y + NODE_H / 2))
wait_focus "Root"
press_key Down
wait_focus "Leaf A"
wait_state 90 30 0
echo "PASS tree keeps its keyboard handling"

read -r SELECT_X SELECT_Y SELECT_W SELECT_H <<<"$(query bounds 0.3.2)"
click_at $((SELECT_X + SELECT_W / 2)) $((SELECT_Y + SELECT_H / 2))
wait_focus "one"
press_key Down
wait_focus "two"
press_key Escape
wait_focus "Nested select"
wait_state 90 30 0
echo "PASS select popup keeps its keyboard handling and does not scroll"

shot final >/dev/null
FINAL_HASH="$(png_hash final)"
if [[ "$FINAL_HASH" == "$INITIAL_HASH" ]]; then
    fail "final framebuffer did not change from the initial state"
fi
echo "PASS screenshots initial hover after-drag final"
echo "PASS logs $OUTDIR/app.log screenshots $OUTDIR"
