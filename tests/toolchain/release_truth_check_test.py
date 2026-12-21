#!/usr/bin/env python3
"""Focused regression tests for scripts/ci/check-release-truth.py."""

from __future__ import annotations

import importlib.util
import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
CHECKER_PATH = ROOT / "scripts" / "ci" / "check-release-truth.py"
SPEC = importlib.util.spec_from_file_location(
    "check_release_truth", CHECKER_PATH
)
if SPEC is None or SPEC.loader is None:
    raise RuntimeError(f"cannot load checker module from {CHECKER_PATH}")
CHECKER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(CHECKER)

DEFAULT_SUITES = [
    f"tests/suite_{number:02d}/suite_{number:02d}.n"
    for number in range(1, 31)
]
SHARD_A = DEFAULT_SUITES[:15]
SHARD_B = DEFAULT_SUITES[15:]
BASELINE_REFERENCE = ("cf76be5", "2026-12-21")


def macos_workflow(shards: list[list[str]]) -> str:
    blocks: list[str] = []
    for number, suites in enumerate(shards, start=1):
        invocation = "          ./scripts/test-nax-macos.sh"
        body_lines: list[str] = []
        if suites:
            invocation += " \\"
        for position, suite in enumerate(suites):
            suffix = " \\" if position + 1 < len(suites) else ""
            body_lines.append(f"            {suite}{suffix}")
        blocks.append(
            f"      - name: Nax test suites (shard {number})\n"
            "        run: |\n"
            f"{invocation}\n"
            + "\n".join(body_lines)
        )
    return "\n\n".join(blocks)


def windows_workflow(commands: list[str]) -> str:
    return "\n".join(
        f"      - name: Nax test suites {number}\n        run: {command}"
        for number, command in enumerate(commands, start=1)
    )


class BaselineValidationTests(unittest.TestCase):
    def validate(
        self,
        content: str,
        reference: tuple[str, str] | None = None,
    ) -> tuple[tuple[str, str] | None, list[str]]:
        checker = CHECKER.Checker()
        evidence = CHECKER.validate_baseline(
            checker,
            "docs/production-readiness.md",
            content,
            "test baseline",
            reference=reference,
        )
        return evidence, checker.errors

    def test_extracts_reference_baseline(self) -> None:
        evidence, errors = self.validate(
            "> 审计与推进基线：`main` / `cf76be5`，2026-12-21；"
        )
        self.assertEqual(evidence, BASELINE_REFERENCE)
        self.assertEqual(errors, [])

    def test_accepts_matching_document_baseline(self) -> None:
        evidence, errors = self.validate(
            "2026-12-21 `main` baseline `cf76be5` (#188): current totals",
            BASELINE_REFERENCE,
        )
        self.assertEqual(evidence, BASELINE_REFERENCE)
        self.assertEqual(errors, [])

    def test_rejects_sha_mismatch_against_reference(self) -> None:
        evidence, errors = self.validate(
            "2026-12-21 `main` baseline `deadbeef` (#188)",
            BASELINE_REFERENCE,
        )
        self.assertEqual(evidence, ("deadbeef", "2026-12-21"))
        self.assertTrue(
            any("does not match release readiness baseline" in error for error in errors),
            errors,
        )

    def test_rejects_date_mismatch_against_reference(self) -> None:
        evidence, errors = self.validate(
            "2026-12-20 `main` baseline `cf76be5`",
            BASELINE_REFERENCE,
        )
        self.assertEqual(evidence, ("cf76be5", "2026-12-20"))
        self.assertTrue(
            any("baseline date 2026-12-20" in error for error in errors),
            errors,
        )

    def test_rejects_multiple_candidate_shas(self) -> None:
        evidence, errors = self.validate(
            "2026-12-21 `main` baseline `cf76be5`; history `deadbeef`"
        )
        self.assertIsNone(evidence)
        self.assertTrue(
            any("multiple candidate baseline SHAs" in error for error in errors),
            errors,
        )

    def test_rejects_multiple_main_baseline_pairs(self) -> None:
        evidence, errors = self.validate(
            "2026-12-21 `main` / `cf76be5`; `main` / `deadbeef`"
        )
        self.assertIsNone(evidence)
        self.assertTrue(
            any("multiple `main` baseline SHA pairs" in error for error in errors),
            errors,
        )

    def test_ignores_historical_dates_and_dated_evidence_paths(self) -> None:
        content = (
            "2026-12-13 and 2026-12-14 historical notes; "
            "evidence `docs/evidence/native-tracked-relayout-20261214/`; "
            + "additional context " * 12
            + "baseline `main` / `cf76be5`（2026-12-21）"
        )
        evidence, errors = self.validate(content, BASELINE_REFERENCE)
        self.assertEqual(evidence, BASELINE_REFERENCE)
        self.assertEqual(errors, [])

    def test_rejects_date_outside_nearby_window(self) -> None:
        content = "`main` / `cf76be5` " + "context " * 20 + "2026-12-21"
        evidence, errors = self.validate(content)
        self.assertIsNone(evidence)
        self.assertTrue(
            any("omits an ISO date within" in error for error in errors),
            errors,
        )

    def test_rejects_invalid_calendar_date(self) -> None:
        evidence, errors = self.validate(
            "2026-13-40 `main` baseline `cf76be5`"
        )
        self.assertIsNone(evidence)
        self.assertTrue(
            any("invalid baseline date 2026-13-40" in error for error in errors),
            errors,
        )

    def test_ignores_numeric_metrics_near_baseline(self) -> None:
        evidence, errors = self.validate(
            "2026-12-21 `main` baseline `cf76be5`; size 1048576 bytes; #1234567"
        )
        self.assertEqual(evidence, BASELINE_REFERENCE)
        self.assertEqual(errors, [])


class MacosWorkflowValidationTests(unittest.TestCase):
    def validate(self, shards: list[list[str]]) -> list[str]:
        checker = CHECKER.Checker()
        CHECKER.validate_macos_workflow_suites(
            checker,
            DEFAULT_SUITES,
            ".github/workflows/macos.yml",
            macos_workflow(shards),
        )
        return checker.errors

    def test_accepts_two_full_fifteen_suite_shards(self) -> None:
        self.assertEqual(self.validate([SHARD_A, SHARD_B]), [])

    def test_rejects_single_invocation_subset(self) -> None:
        errors = self.validate([SHARD_A])
        self.assertTrue(
            any("expected 2" in error for error in errors), errors
        )
        self.assertTrue(
            any("macOS workflow omits suites" in error for error in errors),
            errors,
        )

    def test_rejects_omitted_suite(self) -> None:
        errors = self.validate(
            [SHARD_A, DEFAULT_SUITES[16:]]
        )
        self.assertTrue(
            any("found 14 suites; expected 15" in error for error in errors),
            errors,
        )
        self.assertTrue(
            any(DEFAULT_SUITES[15] in error for error in errors), errors
        )

    def test_rejects_duplicate_within_shard(self) -> None:
        first = DEFAULT_SUITES[:14] + [DEFAULT_SUITES[0]]
        errors = self.validate([first, SHARD_B])
        self.assertTrue(
            any("duplicate suites" in error for error in errors), errors
        )
        self.assertTrue(
            any("macOS workflow omits suites" in error for error in errors),
            errors,
        )

    def test_rejects_duplicate_across_shards(self) -> None:
        second = DEFAULT_SUITES[15:29] + [DEFAULT_SUITES[0]]
        errors = self.validate([SHARD_A, second])
        self.assertTrue(
            any(
                "executes suites in multiple invocations" in error
                for error in errors
            ),
            errors,
        )
        self.assertTrue(
            any("macOS workflow omits suites" in error for error in errors),
            errors,
        )

    def test_rejects_unexpected_suite_drift(self) -> None:
        first = DEFAULT_SUITES[:14] + ["tests/extra/extra.n"]
        errors = self.validate([first, SHARD_B])
        self.assertTrue(
            any("unexpected suites tests/extra/extra.n" in error for error in errors),
            errors,
        )
        self.assertTrue(
            any(DEFAULT_SUITES[14] in error for error in errors), errors
        )

    def test_rejects_command_that_only_mentions_script(self) -> None:
        lines = "\n".join(
            f"      - name: echo {index}\n"
            f"        run: echo ./scripts/test-nax-macos.sh {suite}"
            for index, suite in enumerate(DEFAULT_SUITES, start=1)
        )
        checker = CHECKER.Checker()
        CHECKER.validate_macos_workflow_suites(
            checker,
            DEFAULT_SUITES,
            ".github/workflows/macos.yml",
            lines,
        )
        self.assertTrue(
            any("does not execute test-nax-macos.sh" in error for error in checker.errors),
            checker.errors,
        )

    def test_accepts_shell_executed_shards(self) -> None:
        text = macos_workflow([SHARD_A, SHARD_B]).replace(
            "./scripts/test-nax-macos.sh",
            "bash -eu scripts/test-nax-macos.sh",
        )
        checker = CHECKER.Checker()
        CHECKER.validate_macos_workflow_suites(
            checker,
            DEFAULT_SUITES,
            ".github/workflows/macos.yml",
            text,
        )
        self.assertEqual(checker.errors, [])

    def test_accepts_shell_option_modes_and_env_wrapper(self) -> None:
        text = macos_workflow([SHARD_A, SHARD_B])
        text = text.replace(
            "./scripts/test-nax-macos.sh",
            "bash -euo pipefail scripts/test-nax-macos.sh",
            1,
        ).replace(
            "./scripts/test-nax-macos.sh",
            "env -i CI=1 bash -o pipefail scripts/test-nax-macos.sh",
            1,
        )
        checker = CHECKER.Checker()
        CHECKER.validate_macos_workflow_suites(
            checker,
            DEFAULT_SUITES,
            ".github/workflows/macos.yml",
            text,
        )
        self.assertEqual(checker.errors, [])

    def test_rejects_shell_command_string_execution(self) -> None:
        invalid_commands = [
            "bash -c scripts/test-nax-macos.sh " + " ".join(SHARD_A),
            "bash -n scripts/test-nax-macos.sh " + " ".join(SHARD_A),
            "bash -- -e scripts/test-nax-macos.sh " + " ".join(SHARD_A),
            "bash -euo bogus scripts/test-nax-macos.sh " + " ".join(SHARD_A),
            "env -S bash scripts/test-nax-macos.sh " + " ".join(SHARD_A),
        ]
        valid_command = (
            "bash -e scripts/test-nax-macos.sh " + " ".join(SHARD_B)
        )
        checker = CHECKER.Checker()
        CHECKER.validate_macos_workflow_suites(
            checker,
            DEFAULT_SUITES,
            ".github/workflows/macos.yml",
            "      - name: Nax test suites\n"
            "        run: |\n"
            + "".join(f"          {command}\n" for command in invalid_commands)
            + f"          {valid_command}\n",
        )
        self.assertTrue(
            sum(
                "does not execute test-nax-macos.sh" in error
                for error in checker.errors
            ) == len(invalid_commands),
            checker.errors,
        )


class WindowsWorkflowValidationTests(unittest.TestCase):
    def validate(self, commands: list[str]) -> list[str]:
        checker = CHECKER.Checker()
        CHECKER.validate_windows_workflow_suites(
            checker,
            DEFAULT_SUITES,
            ".github/workflows/windows.yml",
            windows_workflow(commands),
        )
        return checker.errors

    def test_accepts_default_full_invocation(self) -> None:
        errors = self.validate(
            ["pwsh -NoProfile -File scripts/test-nax.ps1"]
        )
        self.assertEqual(errors, [])

    def test_accepts_explicit_full_suite_list(self) -> None:
        command = (
            "pwsh -NoProfile -File scripts/test-nax.ps1 -Suite "
            + ",".join(DEFAULT_SUITES)
        )
        errors = self.validate([command])
        self.assertEqual(errors, [])

    def test_rejects_explicit_subset(self) -> None:
        command = (
            "pwsh -NoProfile -File scripts/test-nax.ps1 -Suite "
            + ",".join(SHARD_A)
        )
        errors = self.validate([command])
        self.assertTrue(
            any("found 15 suites; expected 30" in error for error in errors),
            errors,
        )
        self.assertTrue(
            any("missing suites" in error for error in errors), errors
        )

    def test_rejects_explicit_duplicate_suite(self) -> None:
        suites = DEFAULT_SUITES[:-1] + [DEFAULT_SUITES[0]]
        command = (
            "pwsh -NoProfile -File scripts/test-nax.ps1 -Suite "
            + ",".join(suites)
        )
        errors = self.validate([command])
        self.assertTrue(
            any("duplicate suites" in error for error in errors), errors
        )
        self.assertTrue(
            any("missing suites" in error for error in errors), errors
        )

    def test_rejects_explicit_unexpected_suite(self) -> None:
        suites = DEFAULT_SUITES[:-1] + ["tests/extra/extra.n"]
        command = (
            "pwsh -NoProfile -File scripts/test-nax.ps1 -Suite "
            + ",".join(suites)
        )
        errors = self.validate([command])
        self.assertTrue(
            any("unexpected suites tests/extra/extra.n" in error for error in errors),
            errors,
        )
        self.assertTrue(
            any("missing suites" in error for error in errors), errors
        )

    def test_rejects_multiple_workflow_invocations(self) -> None:
        errors = self.validate(
            [
                "pwsh -NoProfile -File scripts/test-nax.ps1",
                "pwsh -NoProfile -File scripts/test-nax.ps1",
            ]
        )
        self.assertTrue(
            any("expected exactly 1" in error for error in errors), errors
        )

    def test_rejects_unsupported_argument(self) -> None:
        errors = self.validate(
            [
                "pwsh -NoProfile -File scripts/test-nax.ps1 "
                "-NaxSrc .toolchain/nax-src"
            ]
        )
        self.assertTrue(
            any("unsupported argument" in error for error in errors), errors
        )

    def test_rejects_empty_suite_argument(self) -> None:
        errors = self.validate(
            ["pwsh -NoProfile -File scripts/test-nax.ps1 -Suite"]
        )
        self.assertTrue(
            any("-Suite must provide at least one suite path" in error for error in errors),
            errors,
        )

    def test_rejects_whitespace_split_suite_values(self) -> None:
        errors = self.validate(
            [
                "pwsh -NoProfile -File scripts/test-nax.ps1 "
                "-Suite tests/suite_01/suite_01.n tests/suite_02/suite_02.n"
            ]
        )
        self.assertTrue(
            any("requires one comma-separated value" in error for error in errors),
            errors,
        )

    def test_rejects_command_that_only_mentions_script(self) -> None:
        errors = self.validate(["Get-Content scripts/test-nax.ps1"])
        self.assertTrue(
            any("does not execute test-nax.ps1" in error for error in errors),
            errors,
        )

    def test_accepts_backslash_windows_script_path(self) -> None:
        errors = self.validate(
            ["pwsh -NoProfile -File scripts\\test-nax.ps1"]
        )
        self.assertEqual(errors, [])

    def test_accepts_direct_windows_script_execution(self) -> None:
        errors = self.validate([".\\scripts\\test-nax.ps1"])
        self.assertEqual(errors, [])

    def test_accepts_execution_policy_wrapper(self) -> None:
        errors = self.validate(
            [
                "powershell.exe -ExecutionPolicy Bypass -NoProfile "
                "-File scripts/test-nax.ps1"
            ]
        )
        self.assertEqual(errors, [])

    def test_accepts_call_operator_windows_script_execution(self) -> None:
        errors = self.validate(["& .\\scripts\\test-nax.ps1"])
        self.assertEqual(errors, [])

    def test_rejects_file_option_not_immediately_before_script(self) -> None:
        for command in [
            "pwsh -NoProfile -File echo scripts/test-nax.ps1",
            "pwsh -File not_the_test.ps1 scripts/test-nax.ps1",
            "pwsh -File -File scripts/test-nax.ps1",
            "pwsh -Command scripts/test-nax.ps1",
            "powershell.exe -ExecutionPolicy Restricted "
            "-File scripts/test-nax.ps1",
            "powershell.exe -ExecutionPolicy Bypass "
            "-File -NoProfile scripts/test-nax.ps1",
        ]:
            errors = self.validate([command])
            self.assertTrue(
                any("does not execute test-nax.ps1" in error for error in errors),
                (command, errors),
            )

    def test_rejects_folded_run_block(self) -> None:
        for header in (">", ">-", "> # folded comment"):
            workflow = (
                "      - name: Nax test suites\n"
                f"        run: {header}\n"
                "          pwsh -NoProfile -File scripts/test-nax.ps1\n"
                "          -Suite tests/suite_01/suite_01.n\n"
            )
            checker = CHECKER.Checker()
            CHECKER.validate_windows_workflow_suites(
                checker,
                DEFAULT_SUITES,
                ".github/workflows/windows.yml",
                workflow,
            )
            self.assertTrue(
                any("folded run block" in error for error in checker.errors),
                (header, checker.errors),
            )

    def test_rejects_backtick_run_continuation(self) -> None:
        workflow = (
            "      - name: Nax test suites\n"
            "        run: pwsh -NoProfile -File scripts/test-nax.ps1 `\n"
            "          -Suite tests/suite_01/suite_01.n\n"
        )
        checker = CHECKER.Checker()
        CHECKER.validate_windows_workflow_suites(
            checker,
            DEFAULT_SUITES,
            ".github/workflows/windows.yml",
            workflow,
        )
        self.assertTrue(
            any("backtick continuation" in error for error in checker.errors),
            checker.errors,
        )

    def test_rejects_multiline_plain_run_scalar(self) -> None:
        workflow = (
            "      - name: Nax test suites\n"
            "        run: pwsh -NoProfile -File scripts/test-nax.ps1\n"
            "          -Suite tests/suite_01/suite_01.n\n"
        )
        checker = CHECKER.Checker()
        CHECKER.validate_windows_workflow_suites(
            checker,
            DEFAULT_SUITES,
            ".github/workflows/windows.yml",
            workflow,
        )
        self.assertTrue(
            any(
                "multi-line plain run scalar" in error
                for error in checker.errors
            ),
            checker.errors,
        )


if __name__ == "__main__":
    unittest.main()
