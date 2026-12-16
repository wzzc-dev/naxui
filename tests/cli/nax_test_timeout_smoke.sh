#!/usr/bin/env bash
set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
source "$ROOT/scripts/lib.sh"

fail() {
    echo "FAIL: $*" >&2
    exit 1
}

tmp="$(mktemp -d "${TMPDIR:-/tmp}/naxui-suite-timeout.XXXXXX")"
trap 'rm -f "$tmp/nax" "$tmp/hang.log" "$tmp/ok.log" "$tmp/bad.log" "$tmp/interrupt.log" "$tmp/slow.log"; rmdir "$tmp" 2>/dev/null || true' EXIT

cat > "$tmp/nax" <<'EOF'
#!/usr/bin/env bash
set -u
case "${2:-}" in
    hang)
        echo "suite started"
        bash -c 'trap "" TERM; exec -a naxui-timeout-canary sleep 600' &
        wait
        ;;
    ok)
        echo "Test [1/1] fixture ... OK"
        echo "All 1 tests passed."
        ;;
    interrupt)
        echo "suite started"
        bash -c 'exec -a naxui-interrupt-canary sleep 600' &
        wait
        ;;
    slow)
        echo "suite started"
        sleep 2
        echo "Test [1/1] fixture ... OK"
        echo "All 1 tests passed."
        ;;
esac
EOF
chmod +x "$tmp/nax"

export ROOT NAX_ROOT="$tmp" NAX_BIN="$tmp/nax"

NAXUI_TEST_SUITE_TIMEOUT_SECONDS=1 NAXUI_TEST_SUITE_KILL_GRACE_SECONDS=1
if naxui_run_nax_test_suite hang > "$tmp/hang.log" 2>&1; then
    fail "a hanging suite was reported as successful"
fi
grep -Fq "nax test exceeded 1s" "$tmp/hang.log" ||
    fail "the timeout did not identify the hanging suite"
grep -Fq "for hang" "$tmp/hang.log" ||
    fail "the timeout did not identify the hanging suite path"
sleep 0.2
if pgrep -f 'naxui-timeout-canary' >/dev/null 2>&1; then
    fail "the suite child process survived the timeout"
fi

NAXUI_TEST_SUITE_TIMEOUT_SECONDS=0 NAXUI_TEST_SUITE_KILL_GRACE_SECONDS=1
(
    naxui_run_nax_test_suite interrupt > "$tmp/interrupt.log" 2>&1
) &
wrapper=$!
for _ in {1..20}; do
    grep -Fq "suite started" "$tmp/interrupt.log" 2>/dev/null && break
    sleep 0.1
done
kill -TERM "$wrapper"
if wait "$wrapper"; then
    fail "an interrupted suite was reported as successful"
fi
grep -Fq "interrupted by a signal for interrupt" "$tmp/interrupt.log" ||
    fail "an interrupted suite did not identify the signal"
sleep 0.2
if pgrep -f 'naxui-interrupt-canary' >/dev/null 2>&1; then
    fail "the interrupted suite child process survived the signal"
fi

NAXUI_TEST_SUITE_TIMEOUT_SECONDS=30 NAXUI_TEST_SUITE_HEARTBEAT_SECONDS=1
if ! naxui_run_nax_test_suite slow > "$tmp/slow.log" 2>&1; then
    fail "a slow but passing suite was reported as failed"
fi
grep -Fq "nax test slow still running after 1s" "$tmp/slow.log" ||
    fail "the heartbeat did not report a running suite"
grep -Fq "All 1 tests passed." "$tmp/slow.log" ||
    fail "the slow suite summary was not captured"

NAXUI_TEST_SUITE_TIMEOUT_SECONDS=30 NAXUI_TEST_SUITE_HEARTBEAT_SECONDS=0
if ! naxui_run_nax_test_suite ok > "$tmp/ok.log" 2>&1; then
    fail "a passing suite was reported as failed"
fi
grep -Fq "All 1 tests passed." "$tmp/ok.log" ||
    fail "the passing suite summary was not captured"

NAXUI_TEST_SUITE_TIMEOUT_SECONDS=abc
if naxui_run_nax_test_suite ok > "$tmp/bad.log" 2>&1; then
    fail "a non-numeric timeout was accepted"
fi
grep -Fq "must be a non-negative integer" "$tmp/bad.log" ||
    fail "the invalid timeout did not explain the contract"

echo "nax suite timeout smoke: 9 checks passed"
