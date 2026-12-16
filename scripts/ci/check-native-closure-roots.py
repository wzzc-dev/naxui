#!/usr/bin/env python3
"""Refuse liveness builds whose native archive can reference pruned Nax symbols.

Nax liveness keeps `main`, every `#linkid` export, and their reachable
closures. There is no runtime closure-name lookup: native code can only enter a
Nax closure through a pinned export or through a function value it received
from Nax. A static native relocation to a closure symbol is therefore the one
way a native archive could silently make fndef/global pruning unsound.

This guard builds an unpruned control archive from the same source with every
liveness switch off, intersects its defined symbols with the native archive's
undefined symbols, and aborts with the offending names. The control archive is
cached by compiler, source tree, target, and source contents so repeated links
do not pay for another full Nax build.

Dynamic lookup boundary: `dlsym`/`dlopen` lookups of Nax closure names are not
visible to this static check and are unsupported. Native code may dynamically
load system/native libraries, but it may not resolve Nax closures by name.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import subprocess
import sys
from pathlib import Path

LIVENESS_SWITCHES = (
    "NAX_ELF_FUNCTION_SECTIONS",
    "NAX_FNDEF_LIVENESS",
    "NAX_RTYPE_LIVENESS",
    "NAX_GLOBAL_LIVENESS",
    "NAX_ELF_GLOBAL_SECTIONS",
    "NAX_SIZE_PEEPHOLE",
)

# GNU/BSD nm type letters that mean "not defined by this object". Lowercase
# weak-undefined references are included because dropping their target would
# still change native behavior.
UNDEFINED_TYPES = {"U", "u", "v", "w", "?"}


def fail(message: str) -> "NoReturn":
    print(f"error: {message}", file=sys.stderr)
    raise SystemExit(2)


def nm_path() -> str:
    explicit = os.environ.get("NAXUI_NM")
    if explicit:
        return explicit
    found = shutil.which("nm")
    if not found:
        fail("nm was not found; set NAXUI_NM or install binutils/Xcode tools")
    return found


def parse_nm_output(text: str) -> tuple[set[str], set[str]]:
    defined: set[str] = set()
    undefined: set[str] = set()
    for raw in text.splitlines():
        line = raw.strip()
        if not line:
            continue
        fields = line.split()
        if len(fields) < 2:
            continue
        # nm -A -P prefixes each line with "file[member]:" or "file:".
        if fields[0].endswith(":"):
            if len(fields) < 3:
                continue
            name, kind = fields[1], fields[2]
        else:
            name, kind = fields[0], fields[1]
        if not name or name.endswith(":"):
            continue
        if kind in UNDEFINED_TYPES:
            undefined.add(name)
        elif kind and kind[0] not in ("U", "u", "v", "w"):
            defined.add(name)
    return defined, undefined


def run_nm(path: Path) -> tuple[set[str], set[str]]:
    result = subprocess.run(
        [nm_path(), "-A", "-P", str(path)],
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode not in (0, 1):
        fail(f"nm failed on {path}: {result.stderr.strip()}")
    if result.returncode == 1 and not result.stdout.strip() and result.stderr.strip():
        fail(f"nm could not read {path}: {result.stderr.strip()}")
    return parse_nm_output(result.stdout)


def hash_file(path: Path, digest: "hashlib._Hash") -> None:
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)


def source_tree_digest(project_root: Path, source: Path) -> str:
    digest = hashlib.sha256()
    digest.update(str(source.resolve()).encode("utf-8"))
    package = project_root / "package.toml"
    if package.is_file():
        hash_file(package, digest)

    skip_dirs = {".git", ".toolchain", ".zig-cache", "build", "build-linux",
                 "build-macos", "build-win", "dist", "native/lib",
                 "test-results", "node_modules"}
    for root, dirs, files in os.walk(project_root):
        root_path = Path(root)
        relative = root_path.relative_to(project_root)
        dirs[:] = sorted(
            name for name in dirs
            if name not in skip_dirs and not name.startswith(".")
        )
        if "native" in relative.parts and relative.parts[-1] == "lib":
            continue
        for name in sorted(files):
            if not name.endswith(".n"):
                continue
            path = root_path / name
            relative_path = path.relative_to(project_root).as_posix()
            digest.update(relative_path.encode("utf-8"))
            digest.update(b"\0")
            hash_file(path, digest)
    return digest.hexdigest()


def control_archive(
    args: argparse.Namespace,
    project_root: Path,
    source: Path,
    cache_dir: Path,
) -> Path:
    digest = hashlib.sha256()
    hash_file(Path(args.nax_bin), digest)
    digest.update(source_tree_digest(project_root, source).encode("utf-8"))
    digest.update((args.target or "default").encode("utf-8"))
    key = digest.hexdigest()[:24]
    cached = cache_dir / f"control-{key}.a"
    if cached.is_file() and cached.stat().st_size > 0:
        print(f"closure guard: reuse {cached}")
        return cached

    cache_dir.mkdir(parents=True, exist_ok=True)
    build_dir = cache_dir / f"control-{key}.build"
    build_dir.mkdir(parents=True, exist_ok=True)
    requested_output = build_dir / "output.a"
    requested_output.unlink(missing_ok=True)
    environment = os.environ.copy()
    environment["NAX_ROOT"] = args.nax_root
    for switch in LIVENESS_SWITCHES:
        environment[switch] = "0"
    environment["NAX_STRTABLE_DEDUP"] = "0"
    command = [
        args.nax_bin,
        "build",
        "--archive",
        "-o",
        str(requested_output),
        str(source),
    ]
    if args.target:
        command.extend(["--target", args.target])
    print("closure guard: build unpruned control archive")
    result = subprocess.run(
        command,
        cwd=project_root,
        env=environment,
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode != 0:
        shutil.rmtree(build_dir, ignore_errors=True)
        detail = (result.stderr or result.stdout).strip()
        fail(f"could not build the unpruned control archive: {detail}")
    temporary = build_dir / "libmain.a"
    if not temporary.is_file() or temporary.stat().st_size == 0:
        shutil.rmtree(build_dir, ignore_errors=True)
        fail("the unpruned control archive was not produced as libmain.a")
    os.replace(temporary, cached)
    shutil.rmtree(build_dir, ignore_errors=True)
    return cached


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--nax-source", required=True)
    parser.add_argument("--native-input", action="append", required=True)
    parser.add_argument("--nax-bin", required=True)
    parser.add_argument("--nax-root", required=True)
    parser.add_argument("--project-root", required=True)
    parser.add_argument("--target")
    parser.add_argument("--cache-dir", required=True)
    parser.add_argument("--control-archive",
                        help="use this prebuilt unpruned archive instead of compiling")
    args = parser.parse_args()

    project_root = Path(args.project_root).resolve()
    source = Path(args.nax_source)
    if not source.is_absolute():
        source = (project_root / source).resolve()
    native_inputs = [Path(item).resolve() for item in args.native_input]
    if not source.is_file():
        fail(f"Nax source not found: {source}")
    for native in native_inputs:
        if not native.is_file():
            fail(f"native archive/object not found: {native}")

    native_defined: set[str] = set()
    native_undefined: set[str] = set()
    for native in native_inputs:
        defined, undefined = run_nm(native)
        native_defined |= defined
        native_undefined |= undefined

    if args.control_archive:
        control = Path(args.control_archive).resolve()
        if not control.is_file():
            fail(f"control archive not found: {control}")
    else:
        control = control_archive(
            args, project_root, source, Path(args.cache_dir).resolve()
        )
    nax_defined, _ = run_nm(control)
    if not nax_defined:
        fail(f"control archive defines no symbols: {control}")

    unresolved_native = native_undefined - native_defined
    overlap = sorted(unresolved_native & nax_defined)
    print(
        "closure guard: "
        f"native_undefined={len(unresolved_native)} "
        f"nax_defined={len(nax_defined)} overlap={len(overlap)}"
    )
    if overlap:
        print(
            "error: native archive references Nax symbols that liveness may prune:",
            file=sys.stderr,
        )
        for name in overlap:
            print(f"  {name}", file=sys.stderr)
        print(
            "       Pin the closure/global root, remove the native reference, or "
            "build with NAXUI_COMPILER_LIVENESS=0.",
            file=sys.stderr,
        )
        return 1
    print("closure guard PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
