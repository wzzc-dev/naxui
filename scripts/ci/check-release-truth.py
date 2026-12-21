#!/usr/bin/env python3
"""Fail-closed checks for NaxUI release truth across docs and CI."""

from __future__ import annotations

import datetime
import pathlib
import re
import shlex
import sys


ROOT = pathlib.Path(__file__).resolve().parents[2]
EXPECTED_SUITE_COUNT = 30
EXPECTED_SHARD_COUNT = 3
EXPECTED_PER_SHARD = 10
EXPECTED_MACOS_SHARD_COUNT = 2
EXPECTED_MACOS_PER_SHARD = EXPECTED_SUITE_COUNT // EXPECTED_MACOS_SHARD_COUNT
LEGACY_ROSTER_PATH = "tests/tests.n"
EXPECTED_BOOTSTRAP_TAG = "weekly.2026.50"
EXPECTED_BOOTSTRAP_COMMIT = "f19737caacc3a7aa270a74ae79ff0cd67fe79bce"
EXPECTED_BOOTSTRAP_SHA256 = (
    "ace4a973c21c4da4aa7fb7936f172cc9c17a7dd61217d46ba24436683aa01568"
)
EXPECTED_BOOTSTRAP_PATCHES = [
    "scripts/patches/nax-float-constant-key.patch",
    "scripts/patches/nax-windows-int64-fold.patch",
    "scripts/patches/nax-windows-rename-replace.patch",
    "scripts/patches/nax-windows-arena-cross-region.patch",
    "scripts/patches/nax-compiler-liveness.patch",
]
EXPECTED_BENCHMARK_TAG = "weekly.2026.51"
EXPECTED_BENCHMARK_SHA256 = (
    "7f75d43377fe0b65096b4ef7b6ffd7aa7dd2918f01e15d8fb12de43f33356edb"
)

EN_NUMBERS = {
    1: "one",
    2: "two",
    3: "three",
    4: "four",
    5: "five",
    6: "six",
    7: "seven",
    8: "eight",
    9: "nine",
    10: "ten",
    11: "eleven",
    12: "twelve",
}
CN_NUMBERS = {
    1: "一",
    2: "二",
    3: "三",
    4: "四",
    5: "五",
    6: "六",
    7: "七",
    8: "八",
    9: "九",
    10: "十",
}

ROSTER_RE = re.compile(
    r"(?P<path>`?tests/[^\s`|]+\.n`?)\s*\*\*(\d+)/(\d+)\*\*"
)
TOP_LEVEL_TEST_RE = re.compile(r"(?m)^test '")
BASELINE_SHA_RE = re.compile(
    r"`main`(?P<gap>[^\n]{0,32}?)`(?P<sha>[0-9a-f]{7,40})`"
)
BACKTICKED_SHA_RE = re.compile(r"`([0-9a-f]{7,40})`(?![0-9a-f])")
SHA_CANDIDATE_RE = re.compile(
    r"(?<![0-9A-Za-z_./#-])[0-9a-f]{7,40}(?![0-9A-Za-z_./-])"
)
BASELINE_DATE_RE = re.compile(r"\b20\d{2}-\d{2}-\d{2}\b")
BASELINE_DATE_WINDOW = 64


class Checker:
    def __init__(self) -> None:
        self.errors: list[str] = []
        self._cache: dict[str, str] = {}

    def text(self, rel: str) -> str:
        if rel not in self._cache:
            try:
                self._cache[rel] = (ROOT / rel).read_text(encoding="utf-8")
            except (OSError, UnicodeDecodeError) as exc:
                self.errors.append(f"{rel}: cannot read file ({exc})")
                self._cache[rel] = ""
        return self._cache[rel]

    def add(self, rel: str, message: str) -> None:
        self.errors.append(f"{rel}: {message}")

    def require(self, rel: str, needle: str, context: str = "") -> None:
        if needle not in self.text(rel):
            suffix = f" ({context})" if context else ""
            self.add(rel, f"missing required text {needle!r}{suffix}")

    def require_content(
        self, rel: str, content: str, needle: str, context: str = ""
    ) -> None:
        if needle not in content:
            suffix = f" ({context})" if context else ""
            self.add(rel, f"missing required text {needle!r}{suffix}")

    def forbid(self, rel: str, content: str, needles: list[str], context: str) -> None:
        for needle in needles:
            if needle in content:
                self.add(rel, f"contains stale text {needle!r} in {context}")

    def line_with(self, rel: str, needle: str, context: str) -> str:
        lines = [line for line in self.text(rel).splitlines() if needle in line]
        if not lines:
            self.add(rel, f"missing line containing {needle!r} ({context})")
            return ""
        if len(lines) > 1:
            self.add(rel, f"multiple lines contain {needle!r} ({context})")
        return lines[0]

    def line_starting(self, rel: str, prefix: str, context: str) -> str:
        lines = [
            line for line in self.text(rel).splitlines() if line.startswith(prefix)
        ]
        if not lines:
            self.add(rel, f"missing row starting {prefix!r} ({context})")
            return ""
        if len(lines) > 1:
            self.add(rel, f"multiple rows start {prefix!r} ({context})")
        return lines[0]

    def paragraph_at(self, rel: str, needle: str, context: str) -> str:
        lines = self.text(rel).splitlines()
        start = next((i for i, line in enumerate(lines) if needle in line), None)
        if start is None:
            self.add(rel, f"missing paragraph containing {needle!r} ({context})")
            return ""
        end = start + 1
        while end < len(lines) and lines[end].strip():
            end += 1
        return "\n".join(lines[start:end])

    def nearby(
        self, rel: str, anchor: str, needle: str, context: str, span: int = 240
    ) -> str:
        content = self.text(rel)
        index = content.find(anchor)
        if index < 0:
            self.add(rel, f"missing anchor {anchor!r} ({context})")
            return ""
        excerpt = content[index : index + span]
        if needle not in excerpt:
            self.add(
                rel,
                f"missing {needle!r} near {anchor!r} ({context})",
            )
        return excerpt

    def require_pattern(
        self, rel: str, pattern: str, description: str
    ) -> None:
        if not re.search(pattern, self.text(rel), re.M | re.S):
            self.add(rel, f"missing fail-closed check: {description}")


def parse_bash_array(text: str, name: str) -> list[str]:
    entries: list[str] = []
    inside = False
    for line in text.splitlines():
        if not inside:
            if re.match(rf"^\s*{re.escape(name)}=\($", line):
                inside = True
                continue
            inline = re.match(rf"^\s*{re.escape(name)}=\((.*)\)\s*$", line)
            if inline:
                body = re.sub(r"#.*$", "", inline.group(1))
                return [
                    token.strip("'\"")
                    for token in re.findall(r"'[^']+'|\"[^\"]+\"|\S+", body)
                ]
            continue
        if re.match(r"^\s*\)\s*$", line):
            return entries
        item = re.sub(r"\s+#.*$", "", line).strip().strip("'\"")
        if item:
            entries.append(item)
    return entries


def parse_ps1_suites(text: str) -> list[str]:
    match = re.search(r"(?ms)^\$suites\s*=\s*@\((.*?)\)\s*$", text)
    if not match:
        return []
    return re.findall(r"'([^']+)'", match.group(1))


def script_path_pattern(script_path: str) -> re.Pattern[str]:
    normalized_path = script_path.replace("\\", "/")
    path_fragment = re.escape(normalized_path).replace("/", r"[\\/]")
    return re.compile(
        rf"(?<![A-Za-z0-9_.-])(?:\.(?:/|\\))?{path_fragment}"
        r"(?![A-Za-z0-9_.-])"
    )


def workflow_invocations(text: str, script_path: str) -> list[str]:
    script_pattern = script_path_pattern(script_path)
    lines = text.splitlines()
    commands: list[str] = []
    index = 0
    while index < len(lines):
        stripped = lines[index].strip()
        stripped = re.sub(
            r"^(?:-\s*)?run\s*:\s*", "", stripped, count=1, flags=re.I
        )
        if stripped.startswith("#") or not script_pattern.search(stripped):
            index += 1
            continue
        parts: list[str] = []
        current = stripped
        while True:
            continuation = current.rstrip().endswith("\\")
            if continuation:
                current = current.rstrip()[:-1]
            parts.append(current.strip())
            if not continuation:
                break
            index += 1
            if index >= len(lines):
                break
            current = lines[index].strip()
        commands.append(" ".join(part for part in parts if part))
        index += 1
    return commands


def normalize_script_token(token: str) -> str:
    normalized = token.replace("\\", "/")
    while normalized.startswith("./"):
        normalized = normalized[2:]
    return normalized


def parse_workflow_tokens(command: str) -> list[str]:
    return shlex.split(command.replace("\\", "/"), comments=True)


def script_token_indices(tokens: list[str], script_path: str) -> list[int]:
    target = normalize_script_token(script_path)
    return [
        index
        for index, token in enumerate(tokens)
        if normalize_script_token(token) == target
    ]


SHELL_FLAG_OPTIONS = frozenset("euxvlBH")
SHELL_OPTION_MODES = frozenset(
    {
        "braceexpand",
        "errexit",
        "history",
        "monitor",
        "noglob",
        "nounset",
        "pipefail",
        "posix",
        "verbose",
        "xtrace",
    }
)
ENV_ASSIGNMENT_PATTERN = re.compile(r"[A-Za-z_][A-Za-z0-9_]*=.*")


def executable_name(token: str) -> str:
    return normalize_script_token(token).rsplit("/", 1)[-1].lower()


def shell_executable_index(tokens: list[str]) -> int | None:
    candidate = 0
    if not tokens:
        return None
    if executable_name(tokens[0]) == "env":
        candidate = 1
        while candidate < len(tokens):
            token = tokens[candidate]
            if token == "--":
                candidate += 1
                break
            if token in {"-i", "-0"} or ENV_ASSIGNMENT_PATTERN.fullmatch(token):
                candidate += 1
                continue
            break
    if candidate >= len(tokens):
        return None
    if executable_name(tokens[candidate]) not in {"bash", "sh"}:
        return None
    return candidate


def shell_options_valid(options: list[str]) -> bool:
    if options and options[-1] == "--":
        options = options[:-1]
    option_index = 0
    while option_index < len(options):
        option = options[option_index]
        if (
            not option.startswith("-")
            or option == "-"
            or option.startswith("--")
        ):
            return False
        flags = option[1:]
        if not flags:
            return False
        for position, flag in enumerate(flags):
            if flag == "o":
                if position != len(flags) - 1:
                    return False
                if option_index + 1 >= len(options):
                    return False
                mode = options[option_index + 1].lower()
                if mode not in SHELL_OPTION_MODES:
                    return False
                option_index += 2
                break
            if flag not in SHELL_FLAG_OPTIONS:
                return False
        else:
            option_index += 1
    return True


def is_shell_execution(tokens: list[str], script_index: int) -> bool:
    if script_index == 0:
        return True
    shell_index = shell_executable_index(tokens)
    if shell_index is None or shell_index >= script_index:
        return False
    return shell_options_valid(tokens[shell_index + 1 : script_index])


def is_windows_execution(tokens: list[str], script_index: int) -> bool:
    if script_index == 0:
        return True
    if script_index == 1 and tokens[0] == "&":
        return True
    if script_index < 2:
        return False
    name = executable_name(tokens[0])
    if name not in {"pwsh", "pwsh.exe", "powershell", "powershell.exe"}:
        return False
    options = [token.lower() for token in tokens[1:script_index]]
    if not options or options[-1] != "-file":
        return False
    option_prefixes = options[:-1]
    allowed_switches = {
        "-noprofile",
        "-noninteractive",
        "-nologo",
    }
    allowed_policies = {"bypass", "remotesigned", "unrestricted"}
    option_index = 0
    while option_index < len(option_prefixes):
        option = option_prefixes[option_index]
        if option in allowed_switches:
            option_index += 1
            continue
        if option == "-executionpolicy":
            if option_index + 1 >= len(option_prefixes):
                return False
            policy = option_prefixes[option_index + 1]
            if policy not in allowed_policies:
                return False
            option_index += 2
            continue
        return False
    return True


def workflow_continuation_issues(
    workflow_text: str, script_path: str
) -> list[str]:
    script_pattern = script_path_pattern(script_path)
    lines = workflow_text.splitlines()
    issues: list[str] = []
    for index, line in enumerate(lines):
        stripped = line.strip()
        if script_pattern.search(stripped) and stripped.endswith("`"):
            issues.append(
                f"line {index + 1}: PowerShell backtick continuation "
                "cannot be validated safely"
            )
        run_match = re.match(
            r"^(?:-\s*)?run\s*:\s*(?!\||>)(.*)$", stripped
        )
        if run_match and script_pattern.search(run_match.group(1)):
            header_indent = len(line) - len(line.lstrip(" "))
            for following in lines[index + 1 :]:
                if not following.strip():
                    continue
                if following.lstrip().startswith("#"):
                    continue
                following_indent = len(following) - len(following.lstrip(" "))
                if following_indent > header_indent:
                    issues.append(
                        f"line {index + 1}: multi-line plain run scalar "
                        "cannot be validated safely"
                    )
                break
    for index, line in enumerate(lines):
        stripped = line.strip()
        if not re.match(
            r"^(?:-\s*)?run\s*:\s*>[1-9+-]*(?:\s+#.*)?\s*$", stripped
        ):
            continue
        header_indent = len(line) - len(line.lstrip(" "))
        block_lines: list[str] = []
        for following in lines[index + 1 :]:
            if not following.strip():
                block_lines.append(following)
                continue
            following_indent = len(following) - len(following.lstrip(" "))
            if following_indent <= header_indent:
                break
            block_lines.append(following)
        if script_pattern.search("\n".join(block_lines)):
            issues.append(
                f"line {index + 1}: folded run block cannot be "
                "validated safely"
            )
    return issues


def parse_shell_assignment(text: str, name: str) -> str:
    match = re.search(rf'^({re.escape(name)})="([^"]*)"\s*$', text, re.M)
    return match.group(2) if match else ""


def parse_powershell_assignment(text: str, name: str) -> str:
    match = re.search(
        rf"^\${re.escape(name)}\s*=\s*'([^']*)'\s*$", text, re.M
    )
    return match.group(1) if match else ""


def parse_shell_assignments(text: str) -> dict[str, str]:
    return {
        name: value
        for name, value in re.findall(
            r'^([A-Z][A-Z0-9_]+)="([^"]*)"\s*$', text, re.M
        )
    }


def parse_patch_paths(text: str) -> tuple[list[str], list[str]]:
    assignments = parse_shell_assignments(text)
    match = re.search(r"^PATCHES=\((.*)\)\s*$", text, re.M)
    if not match:
        return [], []
    patch_vars: list[str] = []
    patch_paths: list[str] = []
    for quoted, braced in re.findall(
        r'"([^"]+)"|(\$\{[^}]+)', match.group(1)
    ):
        token = braced or quoted
        if token.startswith("${"):
            variable = token[2:-1]
            patch_vars.append(variable)
            patch_paths.append(assignments.get(variable, ""))
        else:
            patch_paths.append(token)
    return patch_vars, patch_paths


def expand_plus_expression(
    expr: str, assignments: dict[str, str]
) -> tuple[list[str], list[str]]:
    expanded: list[str] = []
    unresolved: list[str] = []
    for raw in expr.split("+"):
        token = raw.strip()
        if token.startswith("${") and token.endswith("}"):
            variable = token[2:-1]
            if variable in assignments and assignments[variable]:
                expanded.append(assignments[variable])
            else:
                unresolved.append(variable or "<empty>")
        elif token.startswith("$"):
            unresolved.append(token)
        elif token:
            expanded.append(token)
        else:
            unresolved.append("<empty>")
    return expanded, unresolved


def powershell_repair_name(patch_path: str) -> str:
    repair_overrides = {
        "scripts/patches/nax-windows-int64-fold.patch":
            "Repair-NaxInt64ConstantFold",
    }
    if patch_path in repair_overrides:
        return repair_overrides[patch_path]
    stem = pathlib.Path(patch_path).name
    if stem.endswith(".patch"):
        stem = stem[: -len(".patch")]
    if stem.startswith("nax-"):
        stem = stem[len("nax-") :]
    camel = "".join(
        part[:1].upper() + part[1:] for part in stem.split("-")
    )
    return f"Repair-Nax{camel}"


def roster_entries(content: str) -> list[tuple[str, int, int]]:
    entries: list[tuple[str, int, int]] = []
    for match in ROSTER_RE.finditer(content):
        path = match.group("path").strip("`")
        first = int(match.group(2))
        second = int(match.group(3))
        entries.append((path, first, second))
    return entries


def validate_roster(
    checker: Checker,
    rel: str,
    content: str,
    expected: dict[str, int],
    context: str,
    legacy: bool = False,
) -> None:
    seen: set[str] = set()
    for path, first, second in roster_entries(content):
        if legacy and path == LEGACY_ROSTER_PATH:
            seen.add(path)
            continue
        if path in seen:
            checker.add(rel, f"{context}: duplicate roster entry for {path}")
        seen.add(path)
        if path not in expected:
            checker.add(rel, f"{context}: unexpected suite entry {path}")
            continue
        expected_count = expected[path]
        if first != second or first != expected_count:
            checker.add(
                rel,
                f"{context}: {path} documents {first}/{second}; "
                f"expected {expected_count}/{expected_count}",
            )
    missing = sorted(set(expected) - seen)
    for path in missing:
        checker.add(rel, f"{context}: missing suite entry for {path}")


def validate_baseline(
    checker: Checker,
    rel: str,
    content: str,
    context: str,
    *,
    reference: tuple[str, str] | None = None,
) -> tuple[str, str] | None:
    matches = list(BASELINE_SHA_RE.finditer(content))
    raw_candidates = (
        BACKTICKED_SHA_RE.findall(content)
        + SHA_CANDIDATE_RE.findall(content)
    )
    candidates = sorted(
        {
            candidate
            for candidate in raw_candidates
            if re.search(r"[a-f]", candidate)
        }
    )
    if len(matches) == 1:
        candidates = sorted(set(candidates) | {matches[0].group("sha")})
    if len(matches) != 1:
        if matches:
            checker.add(
                rel,
                f"{context}: multiple `main` baseline SHA pairs "
                f"({len(matches)} found)",
            )
        else:
            checker.add(
                rel,
                f"{context}: baseline omits a `main` commit SHA pair",
            )
    if not candidates:
        checker.add(rel, f"{context}: baseline omits a commit SHA")
    elif len(candidates) > 1:
        checker.add(
            rel,
            f"{context}: multiple candidate baseline SHAs "
            f"{', '.join(candidates)}",
        )
    if len(matches) == 1 and len(candidates) == 1:
        match_sha = matches[0].group("sha")
        if match_sha != candidates[0]:
            checker.add(
                rel,
                f"{context}: `main` baseline SHA {match_sha} conflicts with "
                f"candidate {candidates[0]}",
            )
    if len(matches) != 1 or len(candidates) != 1:
        return None

    match = matches[0]
    sha = match.group("sha")
    sha_start = match.start("sha")
    sha_end = match.end("sha")
    nearby_dates: list[tuple[int, int, str]] = []
    for date_match in BASELINE_DATE_RE.finditer(content):
        if date_match.end() <= sha_start:
            distance = sha_start - date_match.end()
        elif date_match.start() >= sha_end:
            distance = date_match.start() - sha_end
        else:
            distance = 0
        if distance <= BASELINE_DATE_WINDOW:
            nearby_dates.append(
                (distance, date_match.start(), date_match.group(0))
            )
    if not nearby_dates:
        checker.add(
            rel,
            f"{context}: baseline omits an ISO date within "
            f"{BASELINE_DATE_WINDOW} characters of SHA {sha}",
        )
        return None

    closest_distance = min(entry[0] for entry in nearby_dates)
    closest = [
        entry for entry in nearby_dates if entry[0] == closest_distance
    ]
    if len(closest) != 1:
        date_candidates = sorted({entry[2] for entry in closest})
        checker.add(
            rel,
            f"{context}: ambiguous baseline dates near SHA {sha}: "
            f"{', '.join(date_candidates)}",
        )
        return None
    date = closest[0][2]
    try:
        datetime.date.fromisoformat(date)
    except ValueError as exc:
        checker.add(
            rel,
            f"{context}: invalid baseline date {date} ({exc})",
        )
        return None

    if reference is not None:
        reference_sha, reference_date = reference
        if sha != reference_sha:
            checker.add(
                rel,
                f"{context}: baseline SHA {sha} does not match "
                f"release readiness baseline {reference_sha}",
            )
        if date != reference_date:
            checker.add(
                rel,
                f"{context}: baseline date {date} does not match "
                f"release readiness baseline {reference_date}",
            )
    return sha, date


def validate_suite_lists(
    checker: Checker,
    default_suites: list[str],
    rel: str,
    suites: list[str],
    context: str,
    require_full_count: bool = True,
) -> None:
    if len(suites) != len(set(suites)):
        duplicates = sorted(
            {entry for entry in suites if suites.count(entry) > 1}
        )
        checker.add(rel, f"{context}: duplicate suites {', '.join(duplicates)}")
    if require_full_count and len(suites) != EXPECTED_SUITE_COUNT:
        checker.add(
            rel,
            f"{context}: found {len(suites)} suites; "
            f"expected {EXPECTED_SUITE_COUNT}",
        )
    extra = sorted(set(suites) - set(default_suites))
    if extra:
        checker.add(rel, f"{context}: unexpected suites {', '.join(extra)}")
    if require_full_count:
        missing = sorted(set(default_suites) - set(suites))
        if missing:
            checker.add(rel, f"{context}: missing suites {', '.join(missing)}")


def validate_macos_workflow_suites(
    checker: Checker,
    default_suites: list[str],
    rel: str,
    workflow_text: str,
) -> None:
    for issue in workflow_continuation_issues(
        workflow_text, "scripts/test-nax-macos.sh"
    ):
        checker.add(rel, f"macOS workflow {issue}")
    commands = workflow_invocations(
        workflow_text, "scripts/test-nax-macos.sh"
    )
    if len(commands) != EXPECTED_MACOS_SHARD_COUNT:
        checker.add(
            rel,
            f"macOS workflow has {len(commands)} Nax test invocation(s); "
            f"expected {EXPECTED_MACOS_SHARD_COUNT}",
        )
    if not commands:
        return

    combined: list[str] = []
    for number, command in enumerate(commands, start=1):
        context = f"macOS workflow invocation {number}"
        try:
            tokens = parse_workflow_tokens(command)
        except ValueError as exc:
            checker.add(rel, f"{context}: cannot parse shell command ({exc})")
            continue
        indices = script_token_indices(tokens, "scripts/test-nax-macos.sh")
        if len(indices) != 1:
            checker.add(
                rel,
                f"{context}: expected exactly one test-nax-macos.sh "
                f"invocation; found {len(indices)}",
            )
            continue
        script_index = indices[0]
        if not is_shell_execution(tokens, script_index):
            checker.add(
                rel,
                f"{context}: command does not execute test-nax-macos.sh "
                f"(found {tokens[0]!r} at token {script_index})",
            )
            continue
        suites = tokens[script_index + 1 :]
        if len(suites) != EXPECTED_MACOS_PER_SHARD:
            checker.add(
                rel,
                f"{context}: found {len(suites)} suites; "
                f"expected {EXPECTED_MACOS_PER_SHARD}",
            )
        validate_suite_lists(
            checker,
            default_suites,
            rel,
            suites,
            context,
            require_full_count=False,
        )
        combined.extend(suites)

    duplicates = sorted(
        {entry for entry in combined if combined.count(entry) > 1}
    )
    if duplicates:
        checker.add(
            rel,
            f"macOS workflow executes suites in multiple invocations: "
            f"{', '.join(duplicates)}",
        )
    missing = sorted(set(default_suites) - set(combined))
    if missing:
        checker.add(
            rel,
            f"macOS workflow omits suites from NAX_TESTS: "
            f"{', '.join(missing)}",
        )


def parse_windows_suite_args(
    args: list[str],
) -> tuple[list[str] | None, str | None]:
    if not args:
        return [], None
    match = re.fullmatch(r"(?i)-suite[=:](.*)", args[0])
    if match and len(args) == 1:
        value = match.group(1)
    elif args[0].lower() == "-suite" and len(args) == 2:
        value = args[1]
    elif args[0].lower() == "-suite" and len(args) == 1:
        return None, "-Suite must provide at least one suite path"
    elif args[0].lower() == "-suite":
        return None, (
            "-Suite requires one comma-separated value; "
            f"found {len(args) - 1} tokens"
        )
    else:
        return None, f"unsupported argument {args[0]!r}"
    if value.startswith("-"):
        return None, f"unsupported argument {value!r}"
    parts = value.split(",")
    if not value or any(part == "" for part in parts):
        return None, "empty suite path in -Suite value"
    return parts, None


def validate_windows_workflow_suites(
    checker: Checker,
    default_suites: list[str],
    rel: str,
    workflow_text: str,
) -> None:
    for issue in workflow_continuation_issues(
        workflow_text, "scripts/test-nax.ps1"
    ):
        checker.add(rel, f"Windows workflow {issue}")
    commands = workflow_invocations(workflow_text, "scripts/test-nax.ps1")
    if len(commands) != 1:
        checker.add(
            rel,
            f"Windows workflow has {len(commands)} Nax test invocation(s); "
            "expected exactly 1",
        )
    for number, command in enumerate(commands, start=1):
        context = f"Windows workflow invocation {number}"
        try:
            tokens = parse_workflow_tokens(command)
        except ValueError as exc:
            checker.add(rel, f"{context}: cannot parse shell command ({exc})")
            continue
        indices = script_token_indices(tokens, "scripts/test-nax.ps1")
        if len(indices) != 1:
            checker.add(
                rel,
                f"{context}: expected exactly one test-nax.ps1 invocation; "
                f"found {len(indices)}",
            )
            continue
        script_index = indices[0]
        if not is_windows_execution(tokens, script_index):
            checker.add(
                rel,
                f"{context}: command does not execute test-nax.ps1 "
                f"(found {tokens[0]!r} at token {script_index})",
            )
            continue
        args = tokens[script_index + 1 :]
        if not args:
            continue
        suites, error = parse_windows_suite_args(args)
        if error:
            checker.add(rel, f"{context}: {error}")
            continue
        validate_suite_lists(
            checker,
            default_suites,
            rel,
            suites,
            context,
            require_full_count=True,
        )


def main() -> int:
    checker = Checker()
    test_nax_sh = "scripts/test-nax.sh"
    test_nax_macos = "scripts/test-nax-macos.sh"
    test_nax_ps1 = "scripts/test-nax.ps1"
    test_shard = "scripts/ci/linux-test-shard.sh"
    readme_zh = "README.md"
    readme_en = "README.en.md"
    capabilities = "docs/capabilities.md"
    readiness = "docs/production-readiness.md"
    packaging = "docs/packaging.md"

    readiness_baseline = checker.line_with(
        readiness, "审计与推进基线", "release readiness baseline"
    )
    baseline_reference = validate_baseline(
        checker, readiness, readiness_baseline, "release readiness baseline"
    )

    default_suites = parse_bash_array(checker.text(test_nax_sh), "NAX_TESTS")
    macos_suites = parse_bash_array(checker.text(test_nax_macos), "NAX_TESTS")
    ps1_suites = parse_ps1_suites(checker.text(test_nax_ps1))
    shard_names = ["SHARD_A", "SHARD_B", "SHARD_C"]
    shard_text = checker.text(test_shard)
    shards = [
        parse_bash_array(shard_text, name) for name in shard_names
    ]

    if len(default_suites) != len(set(default_suites)):
        checker.add(test_nax_sh, "duplicate suites in NAX_TESTS")
    if len(default_suites) != EXPECTED_SUITE_COUNT:
        checker.add(
            test_nax_sh,
            f"NAX_TESTS has {len(default_suites)} suites; "
            f"expected {EXPECTED_SUITE_COUNT}",
        )

    validate_suite_lists(
        checker, default_suites, test_nax_macos, macos_suites, "macOS NAX_TESTS"
    )
    validate_suite_lists(
        checker, default_suites, test_nax_ps1, ps1_suites, "PowerShell $suites"
    )

    if len(shards) != EXPECTED_SHARD_COUNT:
        checker.add(
            test_shard,
            f"found {len(shards)} shard arrays; expected {EXPECTED_SHARD_COUNT}",
        )
    shard_union: list[str] = []
    for name, suites in zip(shard_names, shards):
        if len(suites) != len(set(suites)):
            checker.add(test_shard, f"{name} contains duplicate suites")
        if len(suites) != EXPECTED_PER_SHARD:
            checker.add(
                test_shard,
                f"{name} has {len(suites)} suites; "
                f"expected {EXPECTED_PER_SHARD}",
            )
        validate_suite_lists(
            checker,
            default_suites,
            test_shard,
            suites,
            f"{name} subset",
            require_full_count=False,
        )
        shard_union.extend(suites)
    duplicates = sorted(
        {entry for entry in shard_union if shard_union.count(entry) > 1}
    )
    if duplicates:
        checker.add(
            test_shard,
            f"suites assigned to multiple shards: {', '.join(duplicates)}",
        )
    if set(shard_union) != set(default_suites):
        checker.add(test_shard, "shard union does not match NAX_TESTS")

    counts: dict[str, int] = {}
    for path in default_suites:
        full_path = ROOT / path
        if not full_path.is_file():
            checker.add(path, "suite file does not exist")
            continue
        try:
            content = full_path.read_text(encoding="utf-8")
        except (OSError, UnicodeDecodeError) as exc:
            checker.add(path, f"cannot read suite file ({exc})")
            continue
        count = len(TOP_LEVEL_TEST_RE.findall(content))
        if count == 0:
            checker.add(path, "contains no top-level `test '` declarations")
        counts[path] = count

    total_tests = sum(counts.values())
    suite_star_paths = [
        path for path in default_suites if pathlib.Path(path).name.startswith("suite_")
    ]
    suite_star_count = len(suite_star_paths)
    suite_star_tests = sum(counts.get(path, 0) for path in suite_star_paths)
    if suite_star_count not in EN_NUMBERS:
        checker.add(
            test_nax_sh,
            f"cannot format suite_* count {suite_star_count} in docs phrases",
        )

    def count(path: str) -> int:
        return counts.get(path, 0)

    p_core = "tests/suite_core/suite_core.n"
    p_ui = "tests/suite_ui/suite_ui.n"
    p_layout = "tests/suite_layout/suite_layout.n"
    p_paint = "tests/suite_paint/suite_paint.n"
    p_paint2 = "tests/suite_paint2/suite_paint2.n"
    p_frame = "tests/suite_frame/suite_frame.n"
    p_events = "tests/events/events.n"
    p_rich_text = "tests/rich_text/rich_text.n"
    p_markdown = "tests/markdown/markdown.n"
    p_rich_editor = "tests/rich_editor/rich_editor.n"
    p_serializer = "tests/web_layout_primitives/serializer/serializer.n"
    p_rtl = "tests/rtl_transform/rtl_transform.n"
    p_float = "tests/float_constants/float_constants.n"
    p_overlays = "tests/overlays/overlays.n"
    p_visuals = "tests/visuals/visuals.n"
    p_svg = "tests/svg/svg.n"
    p_fuzz = "tests/fuzz/fuzz.n"

    if suite_star_count in EN_NUMBERS:
        expected_comment = (
            f"{EN_NUMBERS[suite_star_count]} suite_* suites "
            f"({suite_star_tests} tests)"
        )
        checker.require(
            test_nax_sh, expected_comment, "former monolithic suite note"
        )
        checker.require(
            test_nax_macos, expected_comment, "former monolithic suite note"
        )
        checker.require(
            test_nax_ps1, expected_comment, "former monolithic suite note"
        )

    checker.require(test_shard, f"{EXPECTED_SUITE_COUNT}-suite partition")
    checker.require(
        test_shard, f"{EXPECTED_PER_SHARD} suites per shard"
    )

    workflow_linux = ".github/workflows/linux.yml"
    workflow_macos = ".github/workflows/macos.yml"
    workflow_windows = ".github/workflows/windows.yml"
    workflow_release = ".github/workflows/release.yml"

    checker.require(
        workflow_linux,
        f"{EXPECTED_SUITE_COUNT}-suite serial run",
        "shard comment",
    )
    checker.require(
        workflow_linux,
        f"{EXPECTED_PER_SHARD} suites each",
        "shard comment",
    )
    checker.require(
        workflow_linux, "-ne 10", "shard count enforcement"
    )
    checker.require(
        workflow_linux, "expected 10", "shard count enforcement"
    )
    checker.require(
        workflow_linux, "./scripts/ci/linux-test-shard.sh --check"
    )
    checker.require(
        workflow_linux,
        'mapfile -t suites < <(./scripts/ci/linux-test-shard.sh "${{ matrix.shard }}")',
    )
    checker.require(workflow_linux, './scripts/test-nax.sh "${suites[@]}"')
    checker.require(
        workflow_linux, "python3 scripts/ci/check-release-truth.py"
    )
    validate_macos_workflow_suites(
        checker,
        default_suites,
        workflow_macos,
        checker.text(workflow_macos),
    )
    validate_windows_workflow_suites(
        checker,
        default_suites,
        workflow_windows,
        checker.text(workflow_windows),
    )
    checker.forbid(
        workflow_linux, checker.text(workflow_linux), ["9-10"], "Linux CI shard docs"
    )

    bootstrap_sh = "scripts/bootstrap-nax.sh"
    bootstrap_ps1 = "scripts/bootstrap-nax.ps1"
    bootstrap_text = checker.text(bootstrap_sh)
    bootstrap_tag = parse_shell_assignment(bootstrap_text, "NAX_TAG")
    bootstrap_commit = parse_shell_assignment(bootstrap_text, "NAX_COMMIT")
    bootstrap_sha256 = parse_shell_assignment(
        bootstrap_text, "NAX_TARBALL_SHA256"
    )
    ps1_tag = parse_powershell_assignment(
        checker.text(bootstrap_ps1), "NaxTag"
    )
    ps1_commit = parse_powershell_assignment(
        checker.text(bootstrap_ps1), "NaxCommit"
    )
    ps1_sha256 = parse_powershell_assignment(
        checker.text(bootstrap_ps1), "NaxTarballSha256"
    )
    if not bootstrap_tag:
        checker.add(bootstrap_sh, "missing NAX_TAG assignment")
    elif bootstrap_tag != EXPECTED_BOOTSTRAP_TAG:
        checker.add(
            bootstrap_sh,
            f"NAX_TAG {bootstrap_tag!r} does not match contract pin "
            f"{EXPECTED_BOOTSTRAP_TAG!r}",
        )
    if len(bootstrap_commit) != 40 or not re.fullmatch(r"[0-9a-f]{40}", bootstrap_commit):
        checker.add(bootstrap_sh, "NAX_COMMIT must be a 40-character hex SHA")
    elif bootstrap_commit != EXPECTED_BOOTSTRAP_COMMIT:
        checker.add(
            bootstrap_sh,
            f"NAX_COMMIT {bootstrap_commit!r} does not match contract pin "
            f"{EXPECTED_BOOTSTRAP_COMMIT!r}",
        )
    if len(bootstrap_sha256) != 64 or not re.fullmatch(
        r"[0-9a-f]{64}", bootstrap_sha256
    ):
        checker.add(
            bootstrap_sh,
            "NAX_TARBALL_SHA256 must be a 64-character hex SHA-256",
        )
    elif bootstrap_sha256 != EXPECTED_BOOTSTRAP_SHA256:
        checker.add(
            bootstrap_sh,
            f"NAX_TARBALL_SHA256 {bootstrap_sha256!r} does not match "
            f"contract pin {EXPECTED_BOOTSTRAP_SHA256!r}",
        )
    if ps1_tag != bootstrap_tag:
        checker.add(
            bootstrap_ps1,
            f"NaxTag {ps1_tag!r} does not match bootstrap-nax.sh "
            f"{bootstrap_tag!r}",
        )
    if ps1_commit != bootstrap_commit:
        checker.add(
            bootstrap_ps1,
            f"NaxCommit {ps1_commit!r} does not match bootstrap-nax.sh "
            f"{bootstrap_commit!r}",
        )
    if ps1_sha256 != bootstrap_sha256:
        checker.add(
            bootstrap_ps1,
            f"NaxTarballSha256 {ps1_sha256!r} does not match "
            f"bootstrap-nax.sh {bootstrap_sha256!r}",
        )

    patch_vars, patch_paths = parse_patch_paths(bootstrap_text)
    patch_assignments = parse_shell_assignments(bootstrap_text)
    if not patch_paths:
        checker.add(bootstrap_sh, "missing PATCHES array")
    elif patch_paths != EXPECTED_BOOTSTRAP_PATCHES:
        checker.add(
            bootstrap_sh,
            f"PATCHES {patch_paths!r} does not match contract patches "
            f"{EXPECTED_BOOTSTRAP_PATCHES!r}",
        )
    for variable in patch_vars:
        if not patch_assignments.get(variable):
            checker.add(
                bootstrap_sh,
                f"PATCHES variable {variable} has no path assignment",
            )
    if len(patch_paths) != len(set(patch_paths)):
        checker.add(bootstrap_sh, "PATCHES contains duplicate paths")
    signature_match = re.search(
        r'^PATCH_SIGNATURE="([^"]*)"\s*$', bootstrap_text, re.M
    )
    signature = signature_match.group(1) if signature_match else ""
    if not signature:
        checker.add(bootstrap_sh, "missing PATCH_SIGNATURE")
    signature_paths, unresolved = expand_plus_expression(
        signature, patch_assignments
    )
    if unresolved:
        checker.add(
            bootstrap_sh,
            f"PATCH_SIGNATURE has unresolved terms: {unresolved!r}",
        )
    if signature_paths != patch_paths:
        checker.add(
            bootstrap_sh,
            f"PATCH_SIGNATURE expands to {signature_paths!r}; "
            f"PATCHES order/content is {patch_paths!r}",
        )
    for patch_path in patch_paths:
        if not (ROOT / patch_path).is_file():
            checker.add(patch_path, "bootstrap patch file does not exist")
    ps1_text = checker.text(bootstrap_ps1)
    for patch_path in patch_paths:
        repair = powershell_repair_name(patch_path)
        if not re.search(
            rf"^function {re.escape(repair)}\s*\{{", ps1_text, re.M
        ):
            checker.add(
                bootstrap_ps1,
                f"missing function definition for {repair}",
            )
        if not re.search(rf"^{re.escape(repair)}\s*$", ps1_text, re.M):
            checker.add(
                bootstrap_ps1,
                f"missing call to {repair}",
            )

    for workflow in (workflow_linux, workflow_macos, workflow_windows):
        for line in checker.text(workflow).splitlines():
            if "nax-toolchain" in line and "hashFiles(" in line:
                for patch_path in patch_paths:
                    if patch_path not in line:
                        checker.add(
                            workflow,
                            f"toolchain cache key omits {patch_path}",
                        )

    if len(patch_paths) in CN_NUMBERS and len(patch_paths) in EN_NUMBERS:
        zh_bootstrap = checker.line_with(
            readme_zh, "脚本固定 Nax 为", "bootstrap pin paragraph"
        )
        en_bootstrap = checker.line_with(
            readme_en, "The script pins Nax to", "bootstrap pin paragraph"
        )
        checker.require_content(
            readme_zh,
            zh_bootstrap,
            bootstrap_tag,
            "bootstrap pin paragraph",
        )
        checker.require_content(
            readme_zh,
            zh_bootstrap,
            bootstrap_commit,
            "bootstrap pin paragraph",
        )
        checker.require_content(
            readme_zh,
            zh_bootstrap,
            f"{CN_NUMBERS[len(patch_paths)]}个 downstream patch",
            "bootstrap patch count",
        )
        checker.require_content(
            readme_en,
            en_bootstrap,
            bootstrap_tag,
            "bootstrap pin paragraph",
        )
        checker.require_content(
            readme_en,
            en_bootstrap,
            bootstrap_commit,
            "bootstrap pin paragraph",
        )
        checker.require_content(
            readme_en,
            en_bootstrap,
            f"{EN_NUMBERS[len(patch_paths)]} downstream patches",
            "bootstrap patch count",
        )
        for rel, line in ((readme_zh, zh_bootstrap), (readme_en, en_bootstrap)):
            for patch_path in patch_paths:
                checker.require_content(
                    rel,
                    line,
                    patch_path,
                    "bootstrap patch list",
                )

    bench_bootstrap = "benchmarks/ui/bootstrap-nax-macos.sh"
    bench_run = "benchmarks/ui/run.sh"
    bench_experiments = "benchmarks/ui/experiments/run.sh"
    bench_tag_match = re.search(
        r'^TAG="(weekly\.[0-9]+\.[0-9]+)"\s*$',
        checker.text(bench_bootstrap),
        re.M,
    )
    bench_tag = bench_tag_match.group(1) if bench_tag_match else ""
    bench_sha256 = parse_shell_assignment(
        checker.text(bench_bootstrap), "SHA256"
    )
    if not bench_tag:
        checker.add(
            bench_bootstrap,
            "missing TAG pin",
        )
    elif bench_tag != EXPECTED_BENCHMARK_TAG:
        checker.add(
            bench_bootstrap,
            f"TAG {bench_tag!r} does not match contract pin "
            f"{EXPECTED_BENCHMARK_TAG!r}",
        )
    if len(bench_sha256) != 64 or not re.fullmatch(
        r"[0-9a-f]{64}", bench_sha256
    ):
        checker.add(
            bench_bootstrap,
            "SHA256 must be a 64-character hex SHA-256",
        )
    elif bench_sha256 != EXPECTED_BENCHMARK_SHA256:
        checker.add(
            bench_bootstrap,
            f"SHA256 {bench_sha256!r} does not match contract pin "
            f"{EXPECTED_BENCHMARK_SHA256!r}",
        )
    for rel, expected_occurrences in (
        (bench_run, 1),
        (bench_experiments, 2),
    ):
        tags = re.findall(
            r"weekly\.[0-9]+\.[0-9]+", checker.text(rel)
        )
        expected_tags = [EXPECTED_BENCHMARK_TAG] * expected_occurrences
        if tags != expected_tags:
            checker.add(
                rel,
                f"benchmark pin tags {tags!r} do not match contract "
                f"{expected_tags!r}",
            )
    if EXPECTED_BENCHMARK_TAG:
        checker.require(
            "benchmarks/ui/README.md",
            "MyGo, NaxUI, GPUI and CPUI",
            "benchmark framework roster",
        )
        checker.require(
            "benchmarks/ui/README.md",
            EXPECTED_BENCHMARK_TAG,
            "benchmark pin documentation",
        )
        checker.require(
            readme_zh,
            "MyGo、NaxUI、GPUI 和 CPUI 四框架 UI 性能基准",
            "benchmark framework roster",
        )
        checker.require(
            readme_en,
            "The four-framework UI performance benchmarks",
            "benchmark framework roster",
        )
        checker.forbid(
            readme_en,
            checker.text(readme_en),
            ["three-framework"],
            "benchmark framework roster",
        )
        checker.nearby(
            readme_zh,
            "基准默认使用 Nax",
            EXPECTED_BENCHMARK_TAG,
            "benchmark pin documentation",
            span=160,
        )
        checker.nearby(
            readme_en,
            "Benchmarks pin Nax",
            EXPECTED_BENCHMARK_TAG,
            "benchmark pin documentation",
            span=160,
        )

    def validate_readme_core(
        rel: str, prefix: str, english: bool
    ) -> None:
        row = checker.line_starting(rel, prefix, "Nax core suite row")
        validate_roster(
            checker,
            rel,
            row,
            counts,
            "Nax core suite row",
            legacy=True,
        )
        validate_baseline(
            checker,
            rel,
            row,
            "Nax core suite row",
            reference=baseline_reference,
        )
        checker.forbid(
            rel,
            row,
            [
                "29 suites",
                "29 套件",
                "428/428",
                "five suites",
                "5 个 `suite_*`",
                "SVG 17/17",
                "rich text 15/15",
                "rich editor 18/18",
                "511/512",
                "Linux CI was still running at that commit",
                "Linux CI 在该提交尚未完成",
            ],
            "Nax core suite row",
        )
        if english:
            checker.require(
                rel,
                f"{EXPECTED_SUITE_COUNT}-suite **{total_tests}/{total_tests}** set",
                "Nax core suite row",
            )
            checker.require(
                rel,
                f"{EXPECTED_SUITE_COUNT} suites, "
                f"**{total_tests}/{total_tests}** total",
                "Nax core suite row",
            )
            style_match = re.search(
                r"(?P<word>[a-z]+) `suite_\*` suites with "
                r"(?P<tests>\d+) tests",
                row,
            )
            if not style_match:
                checker.add(
                    rel,
                    "Nax core suite row omits split suite_* test totals",
                )
            else:
                word = style_match.group("word")
                reverse_numbers = {
                    value: key for key, value in EN_NUMBERS.items()
                }
                documented_suites = reverse_numbers.get(word)
                documented_tests = int(style_match.group("tests"))
                if documented_suites != suite_star_count:
                    checker.add(
                        rel,
                        f"Nax core suite row says {word} suite_* suites; "
                        f"expected {suite_star_count}",
                    )
                if documented_tests != suite_star_tests:
                    checker.add(
                        rel,
                        f"Nax core suite row says {documented_tests} suite_* tests; "
                        f"expected {suite_star_tests}",
                    )
        else:
            checker.require(
                rel,
                f"{EXPECTED_SUITE_COUNT} 套件共 "
                f"**{total_tests}/{total_tests}**",
                "Nax core suite row",
            )
            style_match = re.search(
                r"(?P<files>\d+) 个 `suite_\*` 套件、共 "
                r"(?P<tests>\d+) 项",
                row,
            )
            if not style_match:
                checker.add(
                    rel,
                    "Nax core suite row omits split suite_* test totals",
                )
            else:
                documented_suites = int(style_match.group("files"))
                documented_tests = int(style_match.group("tests"))
                if documented_suites != suite_star_count:
                    checker.add(
                        rel,
                        f"Nax core suite row says {documented_suites} suite_* suites; "
                        f"expected {suite_star_count}",
                    )
                if documented_tests != suite_star_tests:
                    checker.add(
                        rel,
                        f"Nax core suite row says {documented_tests} suite_* tests; "
                        f"expected {suite_star_tests}",
                    )

    validate_readme_core(readme_zh, "| Nax 核心测试 |", english=False)
    validate_readme_core(readme_en, "| Nax core tests |", english=True)

    zh_state = checker.line_with(
        readme_zh, "**当前状态：**", "README current state"
    )
    en_state = checker.line_with(
        readme_en, "**Current state:**", "README current state"
    )
    validate_baseline(
        checker,
        readme_zh,
        zh_state,
        "README current state",
        reference=baseline_reference,
    )
    validate_baseline(
        checker,
        readme_en,
        en_state,
        "README current state",
        reference=baseline_reference,
    )

    def workflow_rows(rel: str, linux_prefix: str, macos_prefix: str, windows_prefix: str, english: bool) -> None:
        linux_row = checker.line_starting(rel, linux_prefix, "CI workflow coverage row")
        macos_row = checker.line_starting(rel, macos_prefix, "CI workflow coverage row")
        windows_row = checker.line_starting(rel, windows_prefix, "CI workflow coverage row")
        shard_word = (
            EN_NUMBERS.get(len(shards), str(len(shards)))
            if english
            else str(len(shards))
        )
        if english:
            checker.require_content(
                rel,
                linux_row,
                f"{EXPECTED_SUITE_COUNT} suites split into "
                f"{shard_word} {EXPECTED_PER_SHARD}-suite shards",
                "Linux CI coverage row",
            )
            checker.require_content(
                rel,
                linux_row,
                f"Release truth docs check "
                f"(`scripts/ci/check-release-truth.py`)",
                "Linux CI coverage row",
            )
            for row_name, row in (
                ("macOS CI coverage row", macos_row),
                ("Windows CI coverage row", windows_row),
            ):
                checker.require_content(
                    rel,
                    row,
                    f"Nax tests ({EXPECTED_SUITE_COUNT} suites, including",
                    row_name,
                )
        else:
            checker.require_content(
                rel,
                linux_row,
                f"{EXPECTED_SUITE_COUNT} 套件按 {len(shards)} 个每 shard "
                f"{EXPECTED_PER_SHARD} 套件分片",
                "Linux CI coverage row",
            )
            checker.require_content(
                rel,
                linux_row,
                "release truth 文档校验",
                "Linux CI coverage row",
            )
            for row_name, row in (
                ("macOS CI coverage row", macos_row),
                ("Windows CI coverage row", windows_row),
            ):
                checker.require_content(
                    rel,
                    row,
                    f"Nax 测试（{EXPECTED_SUITE_COUNT} 套件，含",
                    row_name,
                )
        for rel_row_name, row in (
            ("Linux workflow row", linux_row),
            ("macOS workflow row", macos_row),
            ("Windows workflow row", windows_row),
        ):
            checker.require_content(
                rel,
                row,
                f"{EXPECTED_SUITE_COUNT}"
                + (" suites" if english else " 套件"),
                rel_row_name,
            )
        checker.require_content(
            rel,
            linux_row,
            "scripts/ci/check-release-truth.py",
            "Linux workflow row",
        )
        for row_name, row in (
            ("Linux workflow row", linux_row),
            ("macOS workflow row", macos_row),
            ("Windows workflow row", windows_row),
        ):
            for label, path in (
                ("SVG", p_svg),
                ("rich text", p_rich_text),
                ("markdown", p_markdown),
                ("rich editor", p_rich_editor),
            ):
                expected = f"{label} {count(path)}/{count(path)}"
                if expected not in row:
                    checker.add(
                        rel,
                        f"{row_name}: missing {expected!r}",
                    )
            checker.forbid(
                rel,
                row,
                [
                    "29 suites",
                    "29 套件",
                    "9-10",
                    "SVG 17/17",
                    "rich text 15/15",
                    "rich editor 18/18",
                ],
                row_name,
            )

    workflow_rows(
        readme_zh,
        "| [`linux.yml`]",
        "| [`macos.yml`]",
        "| [`windows.yml`]",
        english=False,
    )
    workflow_rows(
        readme_en,
        "| [`linux.yml`]",
        "| [`macos.yml`]",
        "| [`windows.yml`]",
        english=True,
    )

    readiness_rows = {
        "serializer": checker.line_starting(
            readiness,
            "| P1 | 已完成：Widget 描述符已收敛 serialize 与 HTML render 路由 |",
            "P1 serializer row",
        ),
        "overlays": checker.line_starting(
            readiness, "| 普通根 viewport 泄漏 |", "overlays row"
        ),
        "soft": checker.line_starting(
            readiness, "| Linux opt-in soft-CPU runtime transport |", "soft runtime row"
        ),
        "cache": checker.line_starting(
            readiness, "| 布局/绘制增量或缓存 |", "cache mapping row"
        ),
        "widgets": checker.line_starting(
            readiness, "| 统一 Widget 描述符 |", "widget descriptor row"
        ),
        "resources": checker.line_starting(
            readiness, "| 资源管理/异步图片 |", "resource row"
        ),
        "animation": checker.line_starting(
            readiness, "| 动画时间线/取消 |", "animation row"
        ),
        "docs": checker.line_starting(
            readiness, "| 文档/测试数字同步 |", "doc sync row"
        ),
    }

    serializer_row = readiness_rows["serializer"]
    checker.require_content(
        readiness,
        serializer_row,
        f"`serializer` {count(p_serializer)}/{count(p_serializer)}",
        "P1 serializer mapping",
    )
    overlays_row = readiness_rows["overlays"]
    checker.require_content(
        readiness,
        overlays_row,
        f"`tests/overlays/overlays.n` {count(p_overlays)}/{count(p_overlays)}",
        "overlay count mapping",
    )
    soft_row = readiness_rows["soft"]
    for path in (p_paint2, p_paint, p_layout):
        checker.require_content(
            readiness,
            soft_row,
            f"`{pathlib.Path(path).stem}` {count(path)}/{count(path)}",
            "soft runtime count mapping",
        )
    cache_row = readiness_rows["cache"]
    checker.require_content(
        readiness,
        cache_row,
        f"`suite_layout` {count(p_layout)}/{count(p_layout)}",
        "cache mapping row",
    )
    checker.require_content(
        readiness,
        cache_row,
        f"`suite_paint` {count(p_paint)}/{count(p_paint)}",
        "cache mapping row",
    )
    checker.require_content(
        readiness,
        cache_row,
        f"`suite_paint2` {count(p_paint2)}/{count(p_paint2)}",
        "cache mapping row",
    )
    checker.require_content(
        readiness,
        cache_row,
        f"当前 {EXPECTED_SUITE_COUNT} 套件 "
        f"**{total_tests}/{total_tests}**",
        "cache mapping row",
    )
    validate_baseline(
        checker,
        readiness,
        cache_row,
        "cache mapping row",
        reference=baseline_reference,
    )
    widget_row = readiness_rows["widgets"]
    checker.require_content(
        readiness,
        widget_row,
        f"`suite_core` {count(p_core)}/{count(p_core)}",
        "widget descriptor row",
    )
    checker.require_content(
        readiness,
        widget_row,
        f"`{p_serializer}` {count(p_serializer)}/{count(p_serializer)}",
        "widget descriptor row",
    )
    resource_row = readiness_rows["resources"]
    for path, display in (
        (p_fuzz, p_fuzz),
        (p_paint2, pathlib.Path(p_paint2).stem),
        (p_visuals, pathlib.Path(p_visuals).stem),
        (p_rtl, pathlib.Path(p_rtl).stem),
        (p_overlays, pathlib.Path(p_overlays).stem),
    ):
        checker.require_content(
            readiness,
            resource_row,
            f"`{display}` {count(path)}/{count(path)}",
            "resource count mapping",
        )
    animation_row = readiness_rows["animation"]
    checker.require_content(
        readiness,
        animation_row,
        f"`visuals` {count(p_visuals)}/{count(p_visuals)}",
        "animation count mapping",
    )
    checker.require_content(
        readiness,
        animation_row,
        f"`suite_frame` {count(p_frame)}/{count(p_frame)}",
        "animation count mapping",
    )
    checker.require_content(
        readiness,
        animation_row,
        f"当前 {EXPECTED_SUITE_COUNT} 套件 "
        f"**{total_tests}/{total_tests}**",
        "animation row",
    )
    docs_row = readiness_rows["docs"]
    checker.require_content(
        readiness,
        docs_row,
        "`scripts/ci/check-release-truth.py` 从测试文件动态统计套件/用例",
        "doc sync row",
    )
    checker.require_content(
        readiness,
        docs_row,
        "README/README.en、docs、CI shard 分区、工具链 pin/patch、benchmark pin 与发布前清单",
        "doc sync row",
    )
    checker.require_content(
        readiness, docs_row, "`linux-cli` 运行", "doc sync row"
    )
    checker.forbid(
        readiness,
        checker.text(readiness),
        [
            "423/423",
            "428/428",
            "122/122",
            "25 套件",
            "29 套件",
            "511/512",
        ],
        "current production readiness document",
    )

    capabilities_baseline = checker.paragraph_at(
        capabilities, "的 Nax 全量为", "capabilities current baseline"
    )
    capabilities_baseline_flat = re.sub(r"\s+", " ", capabilities_baseline)
    validate_baseline(
        checker,
        capabilities,
        capabilities_baseline_flat,
        "capabilities current baseline",
        reference=baseline_reference,
    )
    checker.require_content(
        capabilities,
        capabilities_baseline_flat,
        f"{EXPECTED_SUITE_COUNT} 套件 **{total_tests}/{total_tests}**",
        "capabilities current baseline",
    )
    checker.require_content(
        capabilities,
        capabilities_baseline_flat,
        "damage 与 soft text cache",
        "capabilities current baseline",
    )
    checker.require_content(
        capabilities,
        capabilities_baseline_flat,
        f"`suite_frame` {count(p_frame)}/{count(p_frame)}",
        "capabilities current baseline",
    )
    checker.require_content(
        capabilities,
        capabilities_baseline_flat,
        f"Web serializer {count(p_serializer)}/{count(p_serializer)}",
        "capabilities current baseline",
    )
    checker.require_content(
        capabilities,
        capabilities_baseline_flat,
        f"float 常量 {count(p_float)}/{count(p_float)}",
        "capabilities current baseline",
    )
    checker.require_content(
        capabilities,
        capabilities_baseline_flat,
        f"fuzz {count(p_fuzz)}/{count(p_fuzz)}",
        "capabilities current baseline",
    )
    checker.require_content(
        capabilities,
        capabilities_baseline_flat,
        f"事件传播 {count(p_events)}/{count(p_events)}",
        "capabilities current baseline",
    )
    checker.require_content(
        capabilities,
        capabilities_baseline_flat,
        "select popup 可访问菜单回归",
        "capabilities current baseline",
    )

    capabilities_roster = checker.line_with(
        capabilities, "运行 README 表中的", "capabilities suite roster"
    )
    checker.require_content(
        capabilities,
        capabilities_roster,
        f"运行 README 表中的 {EXPECTED_SUITE_COUNT} 套件",
        "capabilities suite roster",
    )
    validate_roster(
        checker,
        capabilities,
        capabilities_roster,
        counts,
        "capabilities suite roster",
    )
    validate_baseline(
        checker,
        capabilities,
        capabilities_roster,
        "capabilities suite roster",
        reference=baseline_reference,
    )
    checker.require_content(
        capabilities,
        capabilities_roster,
        f"{EXPECTED_SUITE_COUNT} 套件共 **{total_tests}/{total_tests}**",
        "capabilities suite roster",
    )
    capabilities_checker_line = checker.line_with(
        capabilities,
        "scripts/ci/check-release-truth.py",
        "capabilities tooling checker bullet",
    )
    checker.require_content(
        capabilities,
        capabilities_checker_line,
        "`scripts/ci/check-release-truth.py` 从 `scripts/test-nax.sh` "
        "与测试文件动态统计套件/用例",
        "capabilities tooling checker bullet",
    )
    checker.require_content(
        capabilities,
        capabilities_checker_line,
        "校验 README/README.en、能力文档和生产路线图的计数、CI shard 分区、"
        "工具链 pin/patch、benchmark pin 与发布前清单",
        "capabilities tooling checker bullet",
    )
    checker.require_content(
        capabilities,
        capabilities_checker_line,
        "`linux-cli` 运行该检查",
        "capabilities tooling checker bullet",
    )
    checker.forbid(
        capabilities,
        checker.text(capabilities),
        [
            "tests/tests.n` 122/122",
            "423/423",
            "428/428",
            "25 套件",
            "29 套件",
            "five suite_*",
            "5 个 `suite_*`",
            "511/512",
            "Linux CI 在该提交尚未完成",
        ],
        "current capabilities document",
    )

    package_match = re.search(
        r'^version\s*=\s*"([^"]+)"\s*$', checker.text("package.toml"), re.M
    )
    package_version = package_match.group(1) if package_match else ""
    if not package_version:
        checker.add("package.toml", "missing version assignment")
    packaging_text = checker.text(packaging)
    checklist_start = packaging_text.find("### 发布前检查清单")
    if checklist_start < 0:
        checker.add(packaging, "missing `### 发布前检查清单` section")
        checklist = ""
    else:
        checklist_end = packaging_text.find(
            "\n## ", checklist_start + len("### 发布前检查清单\n\n")
        )
        checklist = packaging_text[
            checklist_start : checklist_end if checklist_end >= 0 else None
        ]
        for command in (
            "git diff --check",
            "./scripts/ci/linux-test-shard.sh --check",
            "python3 scripts/ci/check-release-truth.py",
            "./scripts/test-nax.sh",
            "./scripts/test-nax-macos.sh",
            "pwsh -NoProfile -File scripts/test-nax.ps1",
            "./scripts/test-update-manifest.sh",
            "./scripts/verify-release-artifacts.sh artifacts",
        ):
            if command not in checklist:
                checker.add(
                    packaging,
                    f"release checklist omits command {command!r}",
                )
        for required in (
            "package.toml",
            f"当前 `{package_version}`",
            f"当前 {EXPECTED_SUITE_COUNT} 套件、每 shard {EXPECTED_PER_SHARD} 个",
            "tests/updater/test-naxui-update.sh",
            "./scripts/test-linux-packages.sh",
            "scripts/test-windows-installer.ps1",
            "macOS app/DMG 打包",
            "native smoke",
            "缺少对应平台时以 CI/release job 为准",
            "不在本地宣称已通过",
            "7 个 `*.sha256`",
            "3 个 native 归档",
            "deb/rpm/DMG/`NaxUI.app`/NSIS",
            "7 个更新清单",
            "verify-update-manifest.sh",
            "test-update-manifest.sh",
            "NAXUI_REQUIRE_SIGNING",
            "NAXUI_REQUIRE_UPDATE_SIGNING",
            "Developer ID",
            "公证",
            "Ed25519",
            "Linux 因没有 native code signing 直接失败",
            "fail-closed",
            "不会静默降级",
            "`workflow_dispatch` 只上传 Actions artifacts",
            "`v*` tag 只有在 verify job 通过后才创建或更新 GitHub Release",
        ):
            if required not in checklist:
                checker.add(
                    packaging,
                    f"release checklist omits {required!r}",
                )
    checker.require(
        packaging,
        "`.github/workflows/release.yml`",
        "packaging release workflow reference",
    )
    checker.require(
        packaging,
        "macOS/Windows 平台签名 secrets 只配置一部分会在配置步骤失败",
        "packaging signing secret timing",
    )
    checker.require(
        packaging,
        "更新签名私钥与 key id 只配置一项会在 verify job 的产物校验阶段失败",
        "packaging update signing secret timing",
    )
    checker.forbid(
        packaging,
        checker.text(packaging),
        ["签名 secrets 只配置一部分会在配置阶段失败"],
        "current packaging document",
    )
    for path in (
        "scripts/test-update-manifest.sh",
        "tests/updater/test-naxui-update.sh",
        "scripts/test-linux-packages.sh",
        "scripts/test-windows-installer.ps1",
        "scripts/verify-release-artifacts.sh",
        "scripts/verify-update-manifest.sh",
        "scripts/make-update-manifest.sh",
    ):
        if not (ROOT / path).is_file():
            checker.add(path, "release checklist command target does not exist")

    checker.require(
        workflow_release, "NAXUI_REQUIRE_SIGNING", "release signing gate"
    )
    checker.require(
        workflow_release, "NAXUI_REQUIRE_UPDATE_SIGNING", "release signing gate"
    )
    checker.require(
        workflow_release,
        "./scripts/verify-release-artifacts.sh artifacts",
        "release artifact verification",
    )
    checker.require(
        workflow_release, "startsWith(github.ref, 'refs/tags/v')", "release boundary"
    )
    checker.require(workflow_release, "gh release create", "release publication")
    checker.require(workflow_release, "gh release upload", "release publication")
    checker.require(
        workflow_release, "workflow_dispatch:", "release trigger"
    )
    checker.require(workflow_release, "'v*'", "release tag trigger")
    checker.require(workflow_release, "verify:", "release aggregate job")

    package_native = "scripts/package-native.sh"
    package_linux = "scripts/package-linux-packages.sh"
    package_macos = "scripts/package-macos-app.sh"
    package_windows = "scripts/package-windows-installer.ps1"
    package_windows_native = "scripts/package-native.ps1"
    verify_artifacts = "scripts/verify-release-artifacts.sh"

    checker.require_pattern(
        package_native,
        r'if \[\[ "\$HOST_OS" == "Darwin" \]\]; then\s+'
        r'macos_signing_preflight\s+elif \(\( SIGNING_REQUIRED \)\); then\s+'
        r'echo "error: Linux packaging performs no native code signing '
        r'and cannot satisfy NAXUI_REQUIRE_SIGNING=1\." >&2\s+exit 1',
        "macOS preflight and Linux native packaging fail closed",
    )
    checker.require_pattern(
        package_native,
        r'elif \(\( SIGNING_REQUIRED \)\); then\s+'
        r'echo "error: NAXUI_REQUIRE_SIGNING=1 but '
        r'NAXUI_MACOS_SIGNING_IDENTITY is not set\." >&2\s+exit 1',
        "native macOS signature identity fail-closed",
    )
    checker.require_pattern(
        package_native,
        r'if ! macos_notary_config_ready; then\s+'
        r'echo "error: notarization credentials are incomplete\." >&2\s+'
        r'exit 1',
        "native macOS notarization credential completeness",
    )
    checker.require_pattern(
        package_native,
        r'elif \(\( SIGNING_REQUIRED \)\); then\s+'
        r'echo "error: NAXUI_REQUIRE_SIGNING=1 requires notarization '
        r'credentials\." >&2.*?exit 1',
        "native macOS notarization fail-closed",
    )
    checker.require_pattern(
        package_linux,
        r'if \(\( SIGNING_REQUIRED \)\); then\s+'
        r'echo "error: Linux deb/rpm packaging performs no native code '
        r'signing and cannot satisfy NAXUI_REQUIRE_SIGNING=1\." >&2\s+'
        r'exit 1',
        "Linux deb/rpm packaging fail-closed",
    )
    checker.require_pattern(
        package_macos,
        r'elif \(\( SIGNING_REQUIRED \)\); then\s+'
        r'echo "error: NAXUI_REQUIRE_SIGNING=1 but '
        r'NAXUI_MACOS_SIGNING_IDENTITY is not set\." >&2\s+exit 1',
        "macOS app/DMG signature identity fail-closed",
    )
    checker.require_pattern(
        package_macos,
        r'elif \(\( SIGNING_REQUIRED \)\); then\s+'
        r'echo "error: NAXUI_REQUIRE_SIGNING=1 requires Developer ID '
        r'and notarization credentials for the \.app/DMG pipeline\." >&2'
        r'.*?exit 1',
        "macOS app/DMG Developer ID and notarization fail-closed",
    )
    checker.require_pattern(
        package_macos,
        r'if \(\( SIGNING_REQUIRED \)\); then\s+'
        r'echo "error: NAXUI_REQUIRE_SIGNING=1 but macOS ad-hoc '
        r'signing is disabled\." >&2\s+exit 1',
        "macOS app/DMG disabled ad-hoc signing fail-closed",
    )
    checker.require_pattern(
        package_macos,
        r'if \[\[ -z "\$MACOS_NOTARY_KEY_PATH" \|\| '
        r'-z "\$MACOS_NOTARY_KEY_ID" \]\]; then\s+'
        r'echo "error: API-key notarization requires '
        r'NAXUI_MACOS_NOTARY_KEY_PATH and NAXUI_MACOS_NOTARY_KEY_ID\." '
        r'>&2\s+exit 1',
        "macOS app/DMG API-key notarization completeness",
    )
    checker.require_pattern(
        package_macos,
        r'if \[\[ -z "\$MACOS_NOTARY_APPLE_ID" \|\|\s+'
        r'-z "\$MACOS_NOTARY_TEAM_ID" \|\|\s+'
        r'-z "\$MACOS_NOTARY_PASSWORD" \]\]; then\s+'
        r'echo "error: Apple ID notarization requires '
        r'NAXUI_MACOS_NOTARY_APPLE_ID, NAXUI_MACOS_NOTARY_TEAM_ID, and '
        r'NAXUI_MACOS_NOTARY_PASSWORD\." >&2\s+exit 1',
        "macOS app/DMG Apple ID notarization completeness",
    )
    checker.require_pattern(
        package_macos,
        r'if \[\[ "\$status" != "Accepted" \]\]; then\s+'
        r'echo "error: notarytool did not report Accepted for '
        r'\$\{label\} \(status: \$\{status:-missing\}\)\." >&2\s+exit 1',
        "macOS app/DMG notarization acceptance fail-closed",
    )
    checker.require_pattern(
        package_windows,
        r'if \(-not \$certificate\)\s*\{\s*if \(\$RequireSigning\)\s*\{\s*'
        r'throw \'NAXUI_REQUIRE_SIGNING=1 but '
        r'NAXUI_WINDOWS_SIGNING_CERT is not set for the NSIS installer\.\''
        r'\s*\}',
        "Windows NSIS installer signature fail-closed",
    )
    checker.require_pattern(
        package_windows,
        r'if \(\$env:NAXUI_REQUIRE_SIGNING -in @\(\'1\', \'true\', '
        r'\'yes\'\) -and\s+\$nativeSigningState -notlike \'signed '
        r'\(\*\'\)\s*\{\s*throw "NAXUI_REQUIRE_SIGNING=1 but native '
        r'zip is not signed: \$nativeSigningState"',
        "Windows native zip signing state fail-closed",
    )
    checker.require_pattern(
        package_windows,
        r'if \(\$LASTEXITCODE -ne 0\) \{ throw '
        r'\'signtool verify failed for the NSIS installer\' \}',
        "Windows installer signature verification fail-closed",
    )
    checker.require_pattern(
        package_windows_native,
        r'if \(-not \$certificate\)\s*\{\s*if \(\$RequireSigning\)\s*\{\s*'
        r'throw \'NAXUI_REQUIRE_SIGNING=1 but '
        r'NAXUI_WINDOWS_SIGNING_CERT is not set\.\'\s*\}',
        "Windows native zip signature fail-closed",
    )
    checker.require_pattern(
        package_windows_native,
        r'if \(\$LASTEXITCODE -ne 0\) \{ throw '
        r'\'signtool verify failed\' \}',
        "Windows native zip signature verification fail-closed",
    )
    checker.require_pattern(
        verify_artifacts,
        r'if \[\[ -n "\$KEY_B64" \|\| -n "\$KEY_ID" \]\]; then\s+'
        r'\[\[ -n "\$KEY_B64" && -n "\$KEY_ID" \]\] \|\|\s+'
        r'fail "NAXUI_UPDATE_ED25519_PRIVATE_KEY_BASE64 and '
        r'NAXUI_UPDATE_ED25519_KEY_ID must be set together"',
        "update manifest signing partial secret fail-closed",
    )
    checker.require_pattern(
        verify_artifacts,
        r'elif \[\[ "\$REQUIRE_UPDATE_SIGNATURE" == "1" \]\]; then\s+'
        r'fail "NAXUI_REQUIRE_UPDATE_SIGNING=1 but no Ed25519 '
        r'update-signing secret is configured"',
        "required update manifest signing fail-closed",
    )
    checker.require_pattern(
        verify_artifacts,
        r'grep -q \'ED25519\' \|\|\s+'
        r'fail "configured update manifest key is not Ed25519"',
        "update manifest Ed25519 key validation",
    )
    checker.require(
        verify_artifacts,
        'VERIFY_ARGS=(--public-key "$UPDATE_PUBLIC" --require-signature)',
        "update manifest signature verification",
    )

    checker.require(
        workflow_release,
        "NAXUI_REQUIRE_SIGNING: ${{ vars.NAXUI_REQUIRE_SIGNING || '0' }}",
        "release signing variable gate",
    )
    checker.require(
        workflow_release,
        "NAXUI_REQUIRE_UPDATE_SIGNING: ${{ vars.NAXUI_REQUIRE_UPDATE_SIGNING || '0' }}",
        "release update signing variable gate",
    )
    checker.require(
        workflow_release,
        "NAXUI_UPDATE_ED25519_PRIVATE_KEY_BASE64: "
        "${{ secrets.NAXUI_UPDATE_ED25519_PRIVATE_KEY_BASE64 }}",
        "release update signing secret wiring",
    )
    checker.require(
        workflow_release,
        "NAXUI_UPDATE_ED25519_KEY_ID: "
        "${{ secrets.NAXUI_UPDATE_ED25519_KEY_ID }}",
        "release update signing key id wiring",
    )
    checker.require_pattern(
        workflow_release,
        r'if \[\[ -n "\$cert_b64" \|\| -n "\$cert_password" \|\| '
        r'-n "\$identity" \]\]; then\s+cert_any=1',
        "macOS signing secret detection",
    )
    checker.require_pattern(
        workflow_release,
        r'if \[\[ -n "\$notary_apple_id" \|\| '
        r'-n "\$notary_team_id" \|\| '
        r'-n "\$notary_password" \]\]; then\s+notary_any=1',
        "macOS notarization secret detection",
    )
    checker.require_pattern(
        workflow_release,
        r'if \(\( cert_any == 0 && notary_any == 0 \)\); then\s+'
        r'if \[\[ "\$\{NAXUI_REQUIRE_SIGNING:-0\}" == "1" \]\]; then\s+'
        r'echo "error: NAXUI_REQUIRE_SIGNING=1 but no macOS signing '
        r'secrets are configured\." >&2\s+exit 1',
        "macOS required signing with no secrets fail-closed",
    )
    checker.require_pattern(
        workflow_release,
        r'if \(\( cert_any == 0 \|\| notary_any == 0 \)\); then\s+'
        r'echo "error: macOS signing secrets are incomplete; '
        r'certificate and notarization must both be configured\." >&2\s+'
        r'exit 1',
        "macOS partial signing secret groups fail-closed",
    )
    checker.require_pattern(
        workflow_release,
        r'if \[\[ -z "\$cert_b64" \|\| -z "\$cert_password" \]\]; '
        r'then\s+echo "error: macOS certificate secrets are incomplete\." '
        r'>&2\s+exit 1',
        "macOS certificate secret completeness",
    )
    checker.require_pattern(
        workflow_release,
        r'if \[\[ -z "\$notary_apple_id" \|\| '
        r'-z "\$notary_team_id" \|\| -z "\$notary_password" \]\]; '
        r'then\s+echo "error: macOS notarization secrets are incomplete\." '
        r'>&2\s+exit 1',
        "macOS notarization secret completeness",
    )
    checker.require_pattern(
        workflow_release,
        r'if \(-not \$hasPfx -and -not \$hasPassword\) \{\s+'
        r'if \(\$env:NAXUI_REQUIRE_SIGNING -in @\(\'1\', \'true\', '
        r'\'yes\'\)\) \{\s+throw \'NAXUI_REQUIRE_SIGNING=1 but no '
        r'Windows signing secrets are configured\.\'',
        "Windows required signing with no secrets fail-closed",
    )
    checker.require_pattern(
        workflow_release,
        r'if \(-not \$hasPfx -or -not \$hasPassword\) \{\s+'
        r'throw \'Windows signing secrets are incomplete; '
        r'PFX and password must both be configured\.\'',
        "Windows partial signing secrets fail-closed",
    )
    for command in (
        "./scripts/package-native.sh",
        "./scripts/package-linux-packages.sh",
        "./scripts/package-macos-app.sh",
        "./scripts/package-windows-installer.ps1 -SkipNativePackage",
    ):
        checker.require(
            workflow_release,
            command,
            "release packaging workflow wiring",
        )

    if checker.errors:
        print(
            f"release truth: FAILED ({len(checker.errors)} "
            f"issue{'s' if len(checker.errors) != 1 else ''})",
            file=sys.stderr,
        )
        for error in checker.errors:
            print(f"- {error}", file=sys.stderr)
        return 1

    baseline_summary = (
        f"{baseline_reference[0]} @ {baseline_reference[1]}"
        if baseline_reference is not None
        else "unresolved"
    )
    print(
        f"release truth: OK: {len(default_suites)} suites, "
        f"{total_tests} tests, {len(shards)} shards x "
        f"{EXPECTED_PER_SHARD}; bootstrap {bootstrap_tag}/"
        f"{bootstrap_commit[:7]} with {len(patch_paths)} patches; "
        f"benchmark {bench_tag}; baseline `main` "
        f"{baseline_summary}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
