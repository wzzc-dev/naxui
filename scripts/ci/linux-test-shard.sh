#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TEST_NAX="$ROOT/scripts/test-nax.sh"

# The 25 suites in scripts/test-nax.sh are split 8/9/8. The suites are
# distributed by approximate CI cost so the slowest shard stays close to a
# third of the serial run.
SHARD_A=(
    tests/tests.n
    tests/keyboard/keyboard.n
    tests/float_constants/float_constants.n
    tests/web_widgets/controls_wave1/controls_wave1.n
    tests/accessibility_labels/accessibility_labels.n
    tests/desktop/desktop.n
    tests/multiwindow/multiwindow.n
    tests/desktop_shell/desktop_shell.n
)
SHARD_B=(
    tests/events/events.n
    tests/rich_text/rich_text.n
    tests/markdown/markdown.n
    tests/layout_primitives/layout_primitives.n
    tests/rtl_transform/rtl_transform.n
    tests/tooltip/tooltip.n
    tests/desktop_lifecycle/desktop_lifecycle.n
    tests/fuzz/fuzz.n
    tests/typography/typography.n
)
SHARD_C=(
    tests/rich_editor/rich_editor.n
    tests/alignment/alignment.n
    tests/web_layout_primitives/serializer/serializer.n
    tests/widgets/widgets.n
    tests/controls_wave1/controls_wave1.n
    tests/overlays/overlays.n
    tests/visuals/visuals.n
    tests/svg/svg.n
)

usage() {
    cat <<'EOF' >&2
usage: linux-test-shard.sh {a|b|c|--check}

Print the Nax suite paths owned by one Linux CI shard, or verify that the three
    shards are a disjoint, complete 8/9/8 partition of scripts/test-nax.sh.
EOF
    exit 2
}

shard_suites() {
    case "$1" in
        a) printf '%s\n' "${SHARD_A[@]}" ;;
        b) printf '%s\n' "${SHARD_B[@]}" ;;
        c) printf '%s\n' "${SHARD_C[@]}" ;;
        *) usage ;;
    esac
}

default_suites() {
    awk '
        /^NAX_TESTS=\(/ { inside = 1; next }
        inside && /^\)/ { exit }
        inside {
            sub(/[[:space:]]*#.*/, "")
            gsub(/^[[:space:]]+|[[:space:]]+$/, "")
            if ($0 != "") print
        }
    ' "$TEST_NAX"
}

check_partition() {
    local shard suite duplicates expected status=0
    local -a defaults suites all_suites

    mapfile -t defaults < <(default_suites)
    if [[ "${#defaults[@]}" -ne 25 ]]; then
        echo "error: expected 25 suites in scripts/test-nax.sh, found ${#defaults[@]}" >&2
        status=1
    fi

    all_suites=()
    for shard in a b c; do
        case "$shard" in
            b) expected=9 ;;
            *) expected=8 ;;
        esac
        mapfile -t suites < <(shard_suites "$shard")
        if [[ "${#suites[@]}" -ne "$expected" ]]; then
            echo "error: shard $shard has ${#suites[@]} suites; expected $expected" >&2
            status=1
        fi
        all_suites+=("${suites[@]}")
        for suite in "${suites[@]}"; do
            if [[ ! -f "$ROOT/$suite" ]]; then
                echo "error: shard $shard references missing suite: $suite" >&2
                status=1
            fi
        done
    done

    duplicates="$(printf '%s\n' "${all_suites[@]}" | sort | uniq -d)"
    if [[ -n "$duplicates" ]]; then
        echo "error: suites assigned to more than one shard:" >&2
        printf '  %s\n' "$duplicates" >&2
        status=1
    fi

    if ! diff -u \
        <(printf '%s\n' "${defaults[@]}" | sort) \
        <(printf '%s\n' "${all_suites[@]}" | sort) >&2; then
        echo "error: shard union does not match scripts/test-nax.sh" >&2
        status=1
    fi

    if [[ "$status" -ne 0 ]]; then
        return 1
    fi
    echo "linux-test-shard: OK: 25 suites, 8/9/8, disjoint and complete"
}

if [[ $# -ne 1 ]]; then
    usage
fi

case "$1" in
    a|b|c) shard_suites "$1" ;;
    --check) check_partition ;;
    -h|--help)
        usage
        ;;
    *) usage ;;
esac
