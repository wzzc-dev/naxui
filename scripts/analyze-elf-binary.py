#!/usr/bin/env python3
"""Attribute Linux ELF file size to Nax code, runtime metadata, and C shims.

The Nax compiler emits a ``<function>`` / ``<function>.end`` symbol pair for
each generated function. That makes it possible to recover per-function code
extents even though ordinary ELF symbol sizes are zero. Native C shim symbols
are measured from the optional ``--native-archive`` so runtime and CRT symbols
are not mistaken for NaxUI shims.
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile


FEATURE_MATCHERS = [
    ("markdown", lambda name: ".markdown_" in name),
    ("svg", lambda name: "svg_" in name
        or name.endswith(("parse_svg", "empty_svg_doc", "svg_doc_t.fit"))),
    ("node_t (core)", lambda name: ".core.node_t." in name),
    ("node_any", lambda name: "node_t." in name),
    ("rich", lambda name: "rich_" in name),
    ("rich (core)", lambda name: ".core.rich_" in name),
    ("editor/rich-runs", lambda name: "editor" in name or "rich_" in name),
    ("layout (core)", lambda name: ".core.layout_" in name),
    ("layout (broad)", lambda name: "layout" in name),
    ("paint (core)", lambda name: ".core.paint_" in name),
    ("paint (broad)", lambda name: "paint" in name),
    ("web/html", lambda name: "html" in name or "web_" in name
        or "dom_" in name),
]

METADATA_NAMES = (
    "rt_data",
    "rt_strtable_data",
    "rt_fndef_data",
    "rt_rtype_data",
    "rt_caller_data",
    "rt_symdef_data",
)


class InputError(Exception):
    """Raised when an input cannot be inspected as a Linux ELF file."""


def run(command, stdin=None):
    try:
        result = subprocess.run(
            command,
            input=stdin,
            capture_output=True,
            text=True,
            check=False,
        )
    except OSError as error:
        raise InputError(f"cannot run {command[0]}: {error}") from error
    if result.returncode != 0:
        detail = result.stderr.strip() or result.stdout.strip()
        raise InputError(f"{' '.join(command)} failed: {detail}")
    return result.stdout


def file_size(path):
    return os.stat(path).st_size


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def parse_size_sections(text):
    sections = {}
    total = None
    for line in text.splitlines():
        parts = line.split()
        if len(parts) == 2 and parts[0] == "Total":
            total = int(parts[1])
            continue
        if len(parts) < 2 or not parts[0].startswith("."):
            continue
        try:
            sections[parts[0]] = int(parts[1])
        except ValueError:
            continue
    return sections, total


def parse_size_columns(text):
    lines = [line for line in text.splitlines() if line.strip()]
    if len(lines) < 2:
        return None
    values = lines[1].split()
    if len(values) < 3:
        return None
    try:
        return {
            "text": int(values[0]),
            "data": int(values[1]),
            "bss": int(values[2]),
        }
    except ValueError:
        return None


def parse_elf_sections(text):
    sections = []
    pattern = re.compile(
        r"^\s*\[\s*\d+\]\s+(\S+)\s+(\S+)\s+([0-9a-fA-F]+)\s+"
        r"([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+"
        r"([A-Za-z]*)\s+(\d+)\s+(\d+)\s+(\d+)\s*$"
    )
    for line in text.splitlines():
        match = pattern.match(line)
        if not match:
            continue
        name, kind, address, offset, size, entry, flags, link, info, align = (
            match.groups()
        )
        sections.append({
            "name": name,
            "type": kind,
            "address": int(address, 16),
            "offset": int(offset, 16),
            "size": int(size, 16),
            "entry_size": int(entry, 16),
            "flags": flags,
            "link": int(link, 10),
            "info": int(info, 10),
            "align": int(align, 10),
        })
    return sections


def parse_nm_symbols(text):
    symbols = []
    for line in text.splitlines():
        fields = line.split(None, 3)
        if len(fields) < 3:
            continue
        try:
            address = int(fields[0], 16)
        except ValueError:
            continue
        if len(fields) == 3:
            size = 0
            kind = fields[1]
            name = fields[2]
        else:
            try:
                size = int(fields[1], 16)
            except ValueError:
                continue
            kind = fields[2]
            name = fields[3]
        symbols.append({
            "address": address,
            "size": size,
            "type": kind,
            "name": name,
        })
    return symbols


def defined_functions(symbols):
    return [symbol for symbol in symbols if symbol["type"] in ("T", "t")]


def nax_spans(functions):
    by_name = {}
    for symbol in functions:
        by_name.setdefault(symbol["name"], []).append(symbol["address"])

    spans = []
    for symbol in functions:
        name = symbol["name"]
        if name.endswith(".end"):
            continue
        candidate_ends = by_name.get(name + ".end", ())
        ends = [end for end in candidate_ends if end >= symbol["address"]]
        if not ends:
            continue
        end = min(ends)
        spans.append({
            "address": symbol["address"],
            "end": end,
            "size": end - symbol["address"],
            "name": name,
        })
    return spans


def package_group(name):
    if not name.startswith("__pkg_"):
        return "std/non-package"
    parts = name.split(".", 2)
    if len(parts) < 3:
        return "package-unknown"
    return parts[1]


def feature_groups(spans):
    groups = []
    for label, matcher in FEATURE_MATCHERS:
        selected = [span for span in spans if matcher(span["name"])]
        groups.append({
            "label": label,
            "count": len(selected),
            "bytes": sum(span["size"] for span in selected),
        })
    return groups


def strip_delta(path):
    with tempfile.TemporaryDirectory(prefix="naxui-strip-") as temp_dir:
        copy = os.path.join(temp_dir, "binary")
        shutil.copy2(path, copy)
        run(["strip", "--strip-all", copy])
        return {
            "size": file_size(copy),
            "sha256": sha256(copy),
        }


def section_for_symbol(symbol, sections):
    for section in sections:
        if "A" not in section["flags"] or section["size"] == 0:
            continue
        start = section["address"]
        if start <= symbol["address"] < start + section["size"]:
            return section
    return None


def metadata_spans(symbols, sections):
    """Measure rt_caller_data by address span, not only by st_size.

    The pinned compiler writes ``rt_caller_data`` with
    ``st_size = ct_rtype_size`` (src/build/build.c), so nm's size column
    understates the caller table.  The next symbol in the same section (or the
    section end) gives the real allocated span.  Other metadata symbols use
    their recorded ``st_size`` because a generic address span also includes
    alignment padding.
    """
    data_symbols = [
        symbol for symbol in symbols
        if symbol["type"] in ("D", "d", "R", "r", "B", "b", "G", "g")
    ]
    by_name = {symbol["name"]: symbol for symbol in data_symbols}
    spans = {}
    symbol_sizes = {}
    adjustments = {}
    for name in METADATA_NAMES:
        symbol = by_name.get(name)
        if symbol is None:
            continue
        symbol_sizes[name] = symbol["size"]
        span = symbol["size"]
        if name == "rt_caller_data":
            section = section_for_symbol(symbol, sections)
            if section is not None and symbol["address"] > 0:
                section_end = section["address"] + section["size"]
                next_address = min(
                    (
                        other["address"] for other in symbols
                        if other["address"] > symbol["address"]
                        and section["address"] <= other["address"] < section_end
                    ),
                    default=section_end,
                )
                if next_address > symbol["address"]:
                    span = next_address - symbol["address"]
        spans[name] = span
        if span != symbol["size"]:
            adjustments[name] = symbol["size"]
    return spans, symbol_sizes, adjustments


def metadata_total(symbols, spans):
    total = 0
    for symbol in symbols:
        if symbol["name"].startswith("rt_") and symbol["type"] in (
            "D", "d", "R", "r", "B", "b", "G", "g",
        ):
            total += spans.get(symbol["name"], symbol["size"])
    return total


def parse_native_archive_sections(text):
    objects = {}
    current = None
    for line in text.splitlines():
        if line and not line.startswith(" ") and "(ex " in line and line.endswith("):"):
            current = line.split("(", 1)[0].strip()
            objects[current] = {}
            continue
        if current is None:
            continue
        parts = line.split()
        if len(parts) < 2 or not parts[0].startswith("."):
            continue
        try:
            objects[current][parts[0]] = int(parts[1])
        except ValueError:
            continue
    return objects


def parse_archive_symbols(text):
    objects = {}
    current = None
    for line in text.splitlines():
        if not line.strip():
            continue
        if line.endswith(":") and not line.startswith(" "):
            current = line[:-1]
            objects[current] = {}
            continue
        parts = line.split()
        if current is None or len(parts) < 3:
            continue
        try:
            width = int(parts[1], 16)
        except ValueError:
            continue
        kind = parts[2]
        name = parts[3] if len(parts) > 3 else ""
        if kind in ("T", "t", "W", "w"):
            objects[current][name] = width
    return objects


def native_shim_attribution(path, archive, binary_functions):
    archive_sections = parse_native_archive_sections(
        run(["size", "-A", archive])
    )
    archive_symbols = parse_archive_symbols(
        run(["nm", "-S", "--defined-only", archive])
    )

    by_name = {}
    for symbol in binary_functions:
        by_name.setdefault(symbol["name"], []).append(symbol)

    matched = {}
    objects = []
    for obj, symbols in archive_symbols.items():
        object_matched = {}
        for name in symbols:
            for symbol in by_name.get(name, ()):
                object_matched[symbol["address"]] = symbol["size"]
        section_sizes = archive_sections.get(obj, {})
        object_text = section_sizes.get(".text", 0)
        object_text_extra = sum(
            size for section, size in section_sizes.items()
            if section.startswith(".text.")
        )
        objects.append({
            "object": obj,
            "archive_symbols": len(symbols),
            "matched_symbols": len(object_matched),
            "matched_bytes": sum(object_matched.values()),
            "object_text": object_text,
            "object_text_extra": object_text_extra,
        })
        matched.update(object_matched)

    return {
        "archive": os.path.abspath(archive),
        "objects": objects,
        "matched_addresses": len(matched),
        "matched_symbols": len(matched),
        "matched_bytes": sum(matched.values()),
        "object_text": sum(item["object_text"] for item in objects),
        "object_text_extra": sum(
            item["object_text_extra"] for item in objects
        ),
    }


def parse_nax_archive(text):
    members = []
    current = None
    section_pattern = re.compile(
        r"^\s*\[\s*\d+\]\s+(\S+)\s+(\S+)\s+([0-9a-fA-F]+)\s+"
        r"([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+([0-9a-fA-F]+)"
    )
    for line in text.splitlines():
        if line.startswith("File: "):
            current = line[6:].strip()
            members.append({
                "member": current,
                "text_sections": [],
            })
            continue
        if current is None:
            continue
        match = section_pattern.match(line)
        if not match:
            continue
        name, kind, _address, _offset, size, _entry = match.groups()
        if kind == "PROGBITS" and name.startswith(".text"):
            members[-1]["text_sections"].append({
                "name": name,
                "size": int(size, 16),
            })
    return members


def analyze(args):
    path = os.path.abspath(args.binary)
    if not os.path.isfile(path):
        raise InputError(f"{path}: missing ELF binary")
    if "ELF" not in run(["file", "-b", path]):
        raise InputError(f"{path}: not an ELF file")

    size_text = run(["size", "-A", path])
    size_sections, size_total = parse_size_sections(size_text)
    size_columns = parse_size_columns(run(["size", path]))
    section_text = run(["readelf", "-SW", path])
    sections = parse_elf_sections(section_text)
    symbols = parse_nm_symbols(run(["nm", "-S", "--defined-only", path]))
    functions = defined_functions(symbols)
    spans = nax_spans(functions)
    stripped = strip_delta(path)

    metadata, metadata_symbol_sizes, metadata_adjustments = metadata_spans(
        symbols, sections
    )

    rt_symbols = sorted(
        (
            symbol for symbol in symbols
            if symbol["name"].startswith("rt_")
            and symbol["type"] in ("T", "t", "D", "d", "R", "r", "B", "b",
                                   "G", "g")
        ),
        key=lambda symbol: (-symbol["size"], symbol["name"]),
    )

    package_code = {}
    for span in spans:
        group = package_group(span["name"])
        entry = package_code.setdefault(group, {"count": 0, "bytes": 0})
        entry["count"] += 1
        entry["bytes"] += span["size"]

    result = {
        "binary": path,
        "size": file_size(path),
        "sha256": sha256(path),
        "file": run(["file", "-b", path]).strip(),
        "size_total": size_total,
        "size_sections": size_sections,
        "size_columns": size_columns,
        "elf_sections": sections,
        "strip_all": stripped,
        "strip_delta": file_size(path) - stripped["size"],
        "symbol_count": len(symbols),
        "defined_function_count": len(functions),
        "nax_span_count": len(spans),
        "nax_span_bytes": sum(span["size"] for span in spans),
        "nax_package_code": package_code,
        "feature_groups": feature_groups(spans),
        "metadata": metadata,
        "metadata_symbol_sizes": metadata_symbol_sizes,
        "metadata_adjustments": metadata_adjustments,
        "metadata_total": sum(metadata.values()),
        "rt_data_total": metadata_total(symbols, metadata),
        "rt_symbols": [
            {
                "name": symbol["name"],
                "type": symbol["type"],
                "size": symbol["size"],
                "span_size": metadata.get(symbol["name"], symbol["size"]),
            }
            for symbol in rt_symbols[:args.top]
        ],
        "top_nax_spans": sorted(
            spans, key=lambda span: (-span["size"], span["name"])
        )[:args.top],
    }

    if args.native_archive:
        result["native_shims"] = native_shim_attribution(
            path, args.native_archive, functions
        )
        shim_bytes = result["native_shims"]["matched_bytes"]
        text_size = size_sections.get(".text", 0)
        result["other_text_estimate"] = text_size - result["nax_span_bytes"] - shim_bytes
    else:
        result["native_shims"] = None
        result["other_text_estimate"] = None

    if args.nax_archive:
        members = parse_nax_archive(run(["readelf", "-SW", args.nax_archive]))
        result["nax_archive"] = {
            "archive": os.path.abspath(args.nax_archive),
            "members": members,
            "member_count": len(members),
            "single_text_members": sum(
                1 for member in members
                if len([item for item in member["text_sections"]
                        if item["name"] == ".text"]) == 1
            ),
            "members_with_text_fragments": sum(
                1 for member in members
                if any(item["name"].startswith(".text.")
                       for item in member["text_sections"])
            ),
        }
    else:
        result["nax_archive"] = None

    return result


def format_section_table(sections):
    lines = [
        "Section layout (readelf -SW):",
        "  name                    type            size       flags",
    ]
    for section in sections:
        lines.append(
            f"  {section['name']:<22} {section['type']:<15} "
            f"{section['size']:>10} {section['flags']}"
        )
    return lines


def print_report(result):
    strip = result["strip_all"]
    strip_delta = result["strip_delta"]
    percentage = 100.0 * strip_delta / result["size"] if result["size"] else 0.0
    print(f"Binary: {result['binary']}")
    print(f"Size: {result['size']:,} bytes")
    print(f"SHA-256: {result['sha256']}")
    print(f"ELF: {result['file']}")
    print(
        f"strip --strip-all: {strip['size']:,} bytes "
        f"(delta {strip_delta:,} bytes, {percentage:.3f}%)"
    )
    print(f"strip --strip-all SHA-256: {strip['sha256']}")
    print()

    if result["size_columns"]:
        columns = result["size_columns"]
        print(
            "size columns: "
            f"text {columns['text']:,}; "
            f"data {columns['data']:,}; "
            f"bss {columns['bss']:,}"
        )
        print()

    print("Primary sections (size -A):")
    for name in (
        ".text", ".rodata", ".data", ".ndata", ".nstrtable", ".bss",
        ".debug_info", ".symtab", ".strtab",
    ):
        if name in result["size_sections"]:
            print(f"  {name:<16} {result['size_sections'][name]:>10,} bytes")
    print(f"  Total             {result['size_total']:>10,} bytes")
    print()

    print("\n".join(format_section_table(result["elf_sections"])))
    print()

    print(
        f"Nax code spans: {result['nax_span_count']:,} functions, "
        f"{result['nax_span_bytes']:,} bytes"
    )
    print("Feature spans (matchers overlap; not a partition):")
    for group in result["feature_groups"]:
        print(
            f"  {group['label']:<20} {group['count']:>5} spans "
            f"{group['bytes']:>10,} bytes"
        )
    print()

    print("Nax package/module code:")
    for group, values in sorted(
        result["nax_package_code"].items(),
        key=lambda item: (-item[1]["bytes"], item[0]),
    ):
        print(
            f"  {group:<28} {values['count']:>5} spans "
            f"{values['bytes']:>10,} bytes"
        )
    print()

    print("Metadata spans:")
    for name in METADATA_NAMES:
        if name in result["metadata"]:
            span = result["metadata"][name]
            symbol_size = result["metadata_symbol_sizes"].get(name)
            suffix = ""
            if symbol_size is not None and symbol_size != span:
                suffix = f"  (nm st_size {symbol_size:,})"
            print(f"  {name:<20} {span:>10,} bytes{suffix}")
    print(f"  {'metadata total':<20} {result['metadata_total']:>10,} bytes")
    print(f"  {'all rt_* data':<20} {result['rt_data_total']:>10,} bytes")
    if result["metadata_adjustments"]:
        for name, symbol_size in result["metadata_adjustments"].items():
            print(
                f"  adjusted {name}: nm st_size {symbol_size:,} -> "
                f"{result['metadata'][name]:,}"
            )
    print()

    print("Largest rt_* symbols:")
    for symbol in result["rt_symbols"]:
        print(
            f"  {symbol['span_size']:>10,} {symbol['type']:<7} {symbol['name']}"
        )
    print()

    if result["native_shims"]:
        shims = result["native_shims"]
        print(f"C shim archive: {shims['archive']}")
        print(
            f"  matched {shims['matched_symbols']} binary symbols, "
            f"{shims['matched_bytes']:,} bytes"
        )
        for item in shims["objects"]:
            print(
                f"  {item['object']:<16} "
                f"symbols {item['matched_symbols']:>3}/"
                f"{item['archive_symbols']:<3} "
                f"matched {item['matched_bytes']:>8,} "
                f"object .text {item['object_text']:>8,} "
                f"text.* {item['object_text_extra']:>5,}"
            )
        print(
            f"  object .text total {shims['object_text']:,}; "
            f"additional .text.* {shims['object_text_extra']:,}"
        )
        print(
            f"Other .text estimate (runtime/CRT/padding): "
            f"{result['other_text_estimate']:,} bytes"
        )
        print()
    else:
        print("C shim archive: not supplied (native/C shims remain in residual)")
        print()

    print(f"Top {len(result['top_nax_spans'])} Nax functions:")
    for span in result["top_nax_spans"]:
        print(f"  {span['size']:>10,} {span['name']}")
    print()

    if result["nax_archive"]:
        archive = result["nax_archive"]
        print(f"Nax archive: {archive['archive']}")
        print(
            f"  {archive['member_count']} members; "
            f"{archive['single_text_members']} have exactly one .text; "
            f"{archive['members_with_text_fragments']} have .text.* sections"
        )
        for member in archive["members"][:20]:
            text = [
                f"{item['name']}={item['size']}"
                for item in member["text_sections"]
            ]
            print(f"  {member['member']}: {', '.join(text) or 'no .text'}")


def main():
    parser = argparse.ArgumentParser(
        description="Attribute a Linux NaxUI ELF size by section, symbol, and "
                    "Nax function span."
    )
    parser.add_argument("binary", help="ELF executable to inspect")
    parser.add_argument(
        "--native-archive",
        help="libnaxui_native.a used to link the binary; attributes C shims",
    )
    parser.add_argument(
        "--nax-archive",
        help="archive produced by `nax build --archive`; reports .text layout",
    )
    parser.add_argument(
        "--json",
        help="write the full measurement as JSON to this path",
    )
    parser.add_argument(
        "--top",
        type=int,
        default=20,
        help="number of largest symbols/functions to print (default: 20)",
    )
    args = parser.parse_args()
    if args.top < 1:
        parser.error("--top must be a positive integer")
    try:
        result = analyze(args)
    except InputError as error:
        print(error, file=sys.stderr)
        return 1

    print_report(result)
    if args.json:
        with open(args.json, "w", encoding="utf-8") as output:
            json.dump(result, output, indent=2, sort_keys=True)
            output.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
