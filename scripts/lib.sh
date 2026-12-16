#!/usr/bin/env bash

# naxui_target_fresh <output> [input...]
#
# True when <output> exists and none of the NaxUI sources nor the extra inputs
# are newer than it. The pinned Nax compiler has no incremental mode, so every
# `nax build` recompiles the shared core; callers use this to avoid rebuilding
# a target they already produced for the current tree.
#
# A find failure (missing input, unsupported predicate) is treated as "stale"
# so the caller rebuilds instead of silently reusing an unverified artifact.
#
# native/lib holds the generated C objects and the libnaxui_native.a archive
# (gitignored). It lives inside the scanned native/ tree, so it is pruned:
# otherwise the objects would look like "newer sources" for each other and every
# call would relink everything.
naxui_target_fresh() {
    if [[ "${NAXUI_FORCE_REBUILD:-0}" == "1" ]]; then
        return 1
    fi
    local output="$1"
    shift
    if [[ ! -f "${output}" ]]; then
        return 1
    fi
    local newer
    if ! newer="$(find "${ROOT}/core" "${ROOT}/native" "${ROOT}/package.toml" \
        "$@" -path "${ROOT}/native/lib" -prune -o \
        -type f -newer "${output}" -print -quit 2>/dev/null)"; then
        return 1
    fi
    [[ -z "${newer}" ]]
}

# naxui_kill_tree <pid> <signal>
#
# Terminate a suite and every process it spawned. `nax test` compiles and runs
# the suite as children, so signalling only the shell wrapper can leave the
# compiler or the test binary writing into the captured output forever.
naxui_kill_tree() {
    local pid="$1" signal="$2" child
    if command -v pgrep >/dev/null 2>&1; then
        for child in $(pgrep -P "$pid" 2>/dev/null || true); do
            naxui_kill_tree "$child" "$signal"
        done
    fi
    kill -s "$signal" "$pid" 2>/dev/null || true
}

# naxui_collect_tree <pid>
#
# Snapshot a suite's descendants before the grace period. A child that
# ignores TERM can outlive its parent, and once it is reparented a later
# `pgrep -P` walk can no longer find it. The captured PID list lets the KILL
# phase reach those orphans.
naxui_collect_tree() {
    local pid="$1" child
    if command -v pgrep >/dev/null 2>&1; then
        for child in $(pgrep -P "$pid" 2>/dev/null || true); do
            naxui_collect_tree "$child"
        done
    fi
    printf '%s\n' "$pid"
}

# naxui_report_suite_failure <output> <path> <reason>
#
# CI logs must identify where a suite stopped even when the process never
# returns a useful compiler message. Print the captured tail on every failure
# path so a timed-out or interrupted suite is attributable from the job log.
naxui_report_suite_failure() {
    local output="$1" path="$2" reason="$3"
    echo "error: ${reason} for ${path}" >&2
    echo "       captured output: ${output}" >&2
    if [[ -s "$output" ]]; then
        echo "       last 40 captured output lines:" >&2
        tail -n 40 "$output" >&2 || true
    else
        echo "       captured output is empty" >&2
    fi
}

# naxui_suite_memory_note <pid>
#
# A heartbeat alone cannot distinguish a slow compiler from a runner that is
# about to hit its memory limit. Keep the note deliberately small: cgroup usage
# is available on Linux CI, while the wrapper RSS is a useful fallback on macOS.
naxui_suite_memory_note() {
    local pid="$1" note="" cgroup="" available="" rss=""
    if [[ -r "/sys/fs/cgroup/memory.current" ]]; then
        cgroup="$(cat "/sys/fs/cgroup/memory.current" 2>/dev/null || true)"
    elif [[ -r "/sys/fs/cgroup/memory/memory.usage_in_bytes" ]]; then
        cgroup="$(cat "/sys/fs/cgroup/memory/memory.usage_in_bytes" 2>/dev/null || true)"
    fi
    if [[ -n "$cgroup" ]]; then
        note="cgroup=$(awk -v bytes="$cgroup" \
            'BEGIN { printf "%.2fGiB", bytes / 1073741824 }')"
    fi
    if [[ -r "/proc/meminfo" ]]; then
        available="$(awk '/^MemAvailable:/ { print $2 }' "/proc/meminfo" 2>/dev/null || true)"
        if [[ -n "$available" ]]; then
            [[ -n "$note" ]] && note="${note} "
            note="${note}mem_available=$(awk -v kib="$available" \
                'BEGIN { printf "%.2fGiB", kib / 1048576 }')"
        fi
    fi
    if [[ -r "/proc/${pid}/status" ]]; then
        rss="$(awk '/^VmRSS:/ { print $2 }' "/proc/${pid}/status" 2>/dev/null || true)"
        if [[ -n "$rss" ]]; then
            [[ -n "$note" ]] && note="${note} "
            note="${note}wrapper_rss=${rss}KiB"
        fi
    fi
    [[ -n "$note" ]] && printf ' (%s)' "$note"
}

# naxui_run_nax_test_suite <path>
#
# The pinned compiler exits 0 even when a test assertion fails, so checking the
# process status alone lets a red suite pass CI. Capture the combined output,
# fail on both the process status and Nax's failure markers, and leave the log
# on disk when a suite fails so CI diagnostics still retain the exact lines.
#
# A suite that stops producing output must not consume the whole CI job timeout
# with no attribution. The watchdog defaults to ten minutes per suite
# (NAXUI_TEST_SUITE_TIMEOUT_SECONDS, 0 disables it), reports the suite path and
# kills the complete process tree. It also emits a heartbeat every
# NAXUI_TEST_SUITE_HEARTBEAT_SECONDS (default 30, 0 disables it) so a runner
# that disappears mid-compile still leaves a last-known-progress timestamp.
#
# The suite writes to a capture file instead of a tee pipeline. A pipeline can
# leave the step's log descriptor open when a writer survives a runner signal,
# which strands `wait` even after the test process is gone. Keeping the
# deadline in this foreground shell makes cleanup observable and bounds it.
naxui_run_nax_test_suite() {
    if [[ $# -ne 1 ]]; then
        echo "error: naxui_run_nax_test_suite requires one test path" >&2
        return 2
    fi
    local path="$1"
    local output status marker pid interrupted timed_out tree_pids child_pid
    local timeout_seconds="${NAXUI_TEST_SUITE_TIMEOUT_SECONDS:-600}"
    local heartbeat_seconds="${NAXUI_TEST_SUITE_HEARTBEAT_SECONDS:-30}"
    local kill_grace_seconds="${NAXUI_TEST_SUITE_KILL_GRACE_SECONDS:-15}"
    case "$timeout_seconds" in
        ''|*[!0-9]*)
            echo "error: NAXUI_TEST_SUITE_TIMEOUT_SECONDS must be a non-negative integer" >&2
            return 2
            ;;
    esac
    case "$heartbeat_seconds" in
        ''|*[!0-9]*)
            echo "error: NAXUI_TEST_SUITE_HEARTBEAT_SECONDS must be a non-negative integer" >&2
            return 2
            ;;
    esac
    case "$kill_grace_seconds" in
        ''|*[!0-9]*)
            echo "error: NAXUI_TEST_SUITE_KILL_GRACE_SECONDS must be a non-negative integer" >&2
            return 2
            ;;
    esac
    output="$(mktemp "${TMPDIR:-/tmp}/naxui-nax-test.XXXXXX")"
    marker="$(mktemp "${TMPDIR:-/tmp}/naxui-nax-test-timed-out.XXXXXX")"

    echo "== $path =="
    set +e
    NAX_ROOT="$NAX_ROOT" "$NAX_BIN" test "$path" > "$output" 2>&1 &
    pid=$!
    interrupted=0
    timed_out=0
    # One shot: after the first TERM/INT the cleanup below runs, while a
    # second signal uses the shell default so CI can always terminate a
    # wedged wrapper.
    trap 'interrupted=1; trap - TERM INT' TERM INT

    # Poll in the foreground. This is intentionally a shell loop rather than a
    # helper watchdog: the parent shell remains the owner of both the deadline
    # and the process-tree cleanup even when an unrelated child is reaped.
    local elapsed=0 heartbeat_at=0 remaining interval memory_note last_output
    while kill -0 "$pid" 2>/dev/null; do
        if [[ "$interrupted" -eq 1 ]]; then
            break
        fi
        if [[ "$timeout_seconds" -gt 0 && "$elapsed" -ge "$timeout_seconds" ]]; then
            echo "timeout" > "$marker"
            echo "nax test ${path} exceeded ${timeout_seconds}s; terminating process tree" >&2
            timed_out=1
            break
        fi
        interval=1
        if [[ "$timeout_seconds" -gt 0 ]]; then
            remaining=$((timeout_seconds - elapsed))
            if [[ "$remaining" -lt "$interval" ]]; then
                interval="$remaining"
            fi
        fi
        if [[ "$interval" -le 0 ]]; then
            interval=1
        fi
        sleep "$interval"
        elapsed=$((elapsed + interval))
        if [[ "$heartbeat_seconds" -gt 0 &&
              "$elapsed" -ge $((heartbeat_at + heartbeat_seconds)) ]]; then
            heartbeat_at="$elapsed"
            memory_note="$(naxui_suite_memory_note "$pid")"
            last_output="$(tail -n 1 "$output" 2>/dev/null || true)"
            if [[ -n "$last_output" ]]; then
                echo "nax test ${path} still running after ${elapsed}s${memory_note}; last output: ${last_output}" >&2
            else
                echo "nax test ${path} still running after ${elapsed}s${memory_note}" >&2
            fi
        fi
    done

    if [[ "$timed_out" -eq 1 || "$interrupted" -eq 1 ]]; then
        tree_pids="$(naxui_collect_tree "$pid")"
        naxui_kill_tree "$pid" TERM
        sleep "$kill_grace_seconds"
        for child_pid in $tree_pids; do
            kill -s KILL "$child_pid" 2>/dev/null || true
        done
    fi
    wait "$pid"
    status=$?
    trap - TERM INT
    if [[ -s "$output" ]]; then
        cat "$output" || true
    fi
    local was_interrupted="$interrupted"
    if [[ "$was_interrupted" -eq 1 && "$status" -ge 128 ]]; then
        naxui_report_suite_failure "$output" "$path" \
            "nax test was interrupted by a signal"
        return 1
    fi
    set -e

    if [[ -s "$marker" ]]; then
        rm -f "$marker"
        naxui_report_suite_failure "$output" "$path" \
            "nax test exceeded ${timeout_seconds}s; suite process tree killed"
        return 1
    fi
    rm -f "$marker"

    if [[ "$status" -ne 0 ]]; then
        naxui_report_suite_failure "$output" "$path" "nax test exited ${status}"
        return 1
    fi

    if grep -Eq \
        'FAILED[[:space:]]*$|testing\.ASSERTION_FAILED|[1-9][0-9]* failed\.[[:space:]]*$' \
        "$output"; then
        echo "error: nax test reported assertion failures for ${path}" >&2
        grep -En \
            'FAILED[[:space:]]*$|testing\.ASSERTION_FAILED|[1-9][0-9]* failed\.[[:space:]]*$' \
            "$output" >&2 || true
        echo "       captured output: ${output}" >&2
        return 1
    fi

    local summary_count summary_total test_lines last_index last_total
    summary_count="$(grep -Ec '^All [0-9][0-9]* tests passed\.$' "$output" || true)"
    if [[ "$summary_count" -ne 1 ]]; then
        naxui_report_suite_failure "$output" "$path" \
            "expected exactly one final 'All N tests passed.' summary; found ${summary_count}"
        return 1
    fi
    summary_total="$(sed -n 's/^All \([0-9][0-9]*\) tests passed\.$/\1/p' "$output" | tail -n 1)"
    test_lines="$(grep -Ec '^Test \[[0-9][0-9]*/[0-9][0-9]*\]' "$output" || true)"
    last_index="$(sed -n 's/^Test \[\([0-9][0-9]*\)\/[0-9][0-9]*\].*/\1/p' "$output" | tail -n 1)"
    last_total="$(sed -n 's/^Test \[[0-9][0-9]*\/\([0-9][0-9]*\)\].*/\1/p' "$output" | tail -n 1)"
    if [[ "$test_lines" -ne "$summary_total" ||
          "$last_index" != "$summary_total" ||
          "$last_total" != "$summary_total" ]]; then
        naxui_report_suite_failure "$output" "$path" \
            "nax test summary does not account for every test (summary=${summary_total} test_lines=${test_lines} last=${last_index}/${last_total})"
        return 1
    fi

    rm -f "$output"
}

naxui_require_linux_x86_64() {
    local host_os host_arch
    host_os="$(uname -s)"
    host_arch="$(uname -m)"
    if [[ "${host_os}" != "Linux" || "${host_arch}" != "x86_64" ]]; then
        echo "error: NaxUI build scripts currently link and validate only Linux x86_64." >&2
        echo "       This host reports ${host_os} ${host_arch}; native, GPU, WebView and" >&2
        echo "       packaging targets have not been validated on other platforms." >&2
        exit 2
    fi
}

naxui_require_macos_arm64() {
    local host_os host_arch
    host_os="$(uname -s)"
    host_arch="$(uname -m)"
    if [[ "${host_os}" != "Darwin" ]]; then
        echo "error: the macOS backend requires a Darwin host." >&2
        echo "       This host reports ${host_os} ${host_arch}." >&2
        exit 2
    fi
    if [[ "${host_arch}" == "arm64" ]]; then
        return 0
    fi
    if [[ "${host_arch}" == "x86_64" &&
          "${NAXUI_ALLOW_MACOS_X86_64_CROSS:-0}" == "1" ]]; then
        echo "warning: cross-compiling Darwin arm64 outputs from Darwin x86_64." >&2
        return 0
    fi
    echo "error: the macOS backend currently targets Apple Silicon (Darwin arm64)." >&2
    echo "       This host reports ${host_os} ${host_arch}; the pinned Nax internal" >&2
    echo "       Darwin linker rejects non-arm64 output. Set" >&2
    echo "       NAXUI_ALLOW_MACOS_X86_64_CROSS=1 to opt into cross-compilation." >&2
    exit 2
}

naxui_resolve_library() {
    local name="$1"
    local override_name="$2"
    local override="${!override_name:-}"
    local resolved

    if [[ -n "${override}" ]]; then
        if [[ ! -e "${override}" ]]; then
            echo "error: ${override_name}=${override} does not exist" >&2
            exit 2
        fi
        printf '%s\n' "${override}"
        return 0
    fi

    resolved="$(gcc -print-file-name="${name}")"
    if [[ "${resolved}" == "${name}" || ! -e "${resolved}" ]]; then
        echo "error: runtime library ${name} was not found." >&2
        echo "       Install the matching runtime package or set ${override_name}." >&2
        exit 2
    fi
    printf '%s\n' "${resolved}"
}

# naxui_configure_compiler_liveness
#
# NaxUI release builds turn on the productionized compiler size/liveness stack
# through one shared opt-out. The compiler switches themselves stay default-off
# in the Nax source; only the build environment enables them. Set
# NAXUI_COMPILER_LIVENESS=0 to build with the canonical compiler behavior while
# debugging. Individual switches can still be overridden per invocation.
#
# Dedup is not a liveness switch: the compiler patch makes it default-on
# because it is already production behavior. NAX_STRTABLE_DEDUP=0 remains the
# diagnostic A/B escape hatch. The opt-out forces every liveness switch to 0 so
# an inherited per-switch value cannot silently re-enable pruning.
naxui_configure_compiler_liveness() {
    if [[ "${NAXUI_COMPILER_LIVENESS:-1}" == "0" ]]; then
        NAXUI_COMPILER_LIVENESS_ACTIVE=0
        export NAX_ELF_FUNCTION_SECTIONS=0
        export NAX_FNDEF_LIVENESS=0
        export NAX_RTYPE_LIVENESS=0
        export NAX_GLOBAL_LIVENESS=0
        export NAX_ELF_GLOBAL_SECTIONS=0
        export NAX_SIZE_PEEPHOLE=0
        return 0
    fi

    NAXUI_COMPILER_LIVENESS_ACTIVE=1
    export NAX_ELF_FUNCTION_SECTIONS="${NAX_ELF_FUNCTION_SECTIONS:-1}"
    export NAX_FNDEF_LIVENESS="${NAX_FNDEF_LIVENESS:-1}"
    export NAX_RTYPE_LIVENESS="${NAX_RTYPE_LIVENESS:-1}"
    export NAX_GLOBAL_LIVENESS="${NAX_GLOBAL_LIVENESS:-1}"
    export NAX_ELF_GLOBAL_SECTIONS="${NAX_ELF_GLOBAL_SECTIONS:-1}"
    export NAX_SIZE_PEEPHOLE="${NAX_SIZE_PEEPHOLE:-1}"
}

naxui_init_linux_build() {
    naxui_require_linux_x86_64
    if [[ -z "${NAX_ROOT:-}" ]]; then
        if [[ -x "$ROOT/.toolchain/nax-src/build/nax" ]]; then
            NAX_ROOT="$ROOT/.toolchain/nax-src"
        else
            NAX_ROOT="$ROOT/../nax-src"
        fi
    fi
    NAX_BIN="${NAX_BIN:-$NAX_ROOT/build/nax}"
    NAX_LD="${NAX_LD:-$(command -v ld)}"
    NAX_DYNAMIC_LINKER="${NAX_DYNAMIC_LINKER:-$(gcc -print-file-name=ld-linux-x86-64.so.2)}"

    if [[ ! -x "${NAX_BIN}" ]]; then
        echo "error: nax was not found at ${NAX_BIN}." >&2
        echo "       Run scripts/bootstrap-nax.sh, or set NAX_ROOT/NAX_BIN." >&2
        exit 2
    fi
    if [[ ! -e "${NAX_DYNAMIC_LINKER}" ]]; then
        echo "error: ELF interpreter not found at ${NAX_DYNAMIC_LINKER}" >&2
        echo "       Set NAX_DYNAMIC_LINKER to the host's dynamic linker." >&2
        exit 2
    fi
    naxui_configure_compiler_liveness
}

naxui_init_macos_build() {
    naxui_require_macos_arm64
    if [[ -z "${NAX_ROOT:-}" ]]; then
        if [[ -x "$ROOT/.toolchain/nax-src/build/nax" ]]; then
            NAX_ROOT="$ROOT/.toolchain/nax-src"
        else
            NAX_ROOT="$ROOT/../nax-src"
        fi
    fi
    NAX_BIN="${NAX_BIN:-$NAX_ROOT/build/nax}"
    NAX_RUNTIME="${NAX_RUNTIME:-$NAX_ROOT/lib/darwin_arm64/libruntime.a}"

    if [[ ! -x "${NAX_BIN}" ]]; then
        echo "error: nax was not found at ${NAX_BIN}." >&2
        echo "       Run scripts/bootstrap-nax.sh, or set NAX_ROOT/NAX_BIN." >&2
        exit 2
    fi
    if [[ ! -e "${NAX_RUNTIME}" ]]; then
        echo "error: the Darwin arm64 Nax runtime was not found at ${NAX_RUNTIME}." >&2
        echo "       Run scripts/bootstrap-nax.sh, or set NAX_ROOT/NAX_RUNTIME." >&2
        exit 2
    fi
    for tool in xcrun clang cmake; do
        if ! command -v "${tool}" >/dev/null 2>&1; then
            echo "error: ${tool} is required for the macOS build." >&2
            exit 2
        fi
    done
    naxui_configure_compiler_liveness
}
