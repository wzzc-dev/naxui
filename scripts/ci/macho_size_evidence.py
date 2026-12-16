#!/usr/bin/env python3
import argparse
import hashlib
import json
import os
import sys


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def parse_otool_sections(path):
    sections = []
    current = None
    with open(path, encoding="utf-8") as handle:
        for raw_line in handle:
            line = raw_line.strip()
            if line == "Section":
                current = {}
                continue
            if current is None:
                continue
            fields = line.split(None, 1)
            if len(fields) != 2:
                continue
            key, value = fields
            if key == "sectname":
                current["sectname"] = value
            elif key == "segname":
                current["segname"] = value
            elif key == "size":
                current["size"] = int(value, 0)
            elif key == "offset":
                current["offset"] = int(value, 0)
                missing = [
                    key for key in ("segname", "sectname", "size", "offset")
                    if key not in current
                ]
                if missing:
                    raise SystemExit(
                        f"{path}: incomplete Mach-O section entry; missing {missing}"
                    )
                sections.append(current)
                current = None
    if current is not None:
        raise SystemExit(f"{path}: truncated Mach-O section entry")
    if not sections:
        raise SystemExit(f"{path}: no Mach-O sections found")
    return sections


def read_section(binary, section):
    offset = section["offset"]
    size = section["size"]
    binary.seek(offset)
    data = binary.read(size)
    if len(data) != size:
        raise SystemExit(
            f"{binary.name}: section {section['segname']},{section['sectname']} "
            f"range is outside the file"
        )
    return data


def string_table_metrics(data):
    if not data or data[-1:] != b"\0":
        raise SystemExit("nstrtable is empty or lacks its final NUL terminator")
    parts = data.split(b"\0")
    parts.pop()
    seen = set()
    duplicate_bytes = 0
    for part in parts:
        if part in seen:
            duplicate_bytes += len(part) + 1
        else:
            seen.add(part)
    return {
        "instances": len(parts),
        "distinct": len(seen),
        "duplicates": len(parts) - len(seen),
        "duplicate_bytes": duplicate_bytes,
    }


def main():
    parser = argparse.ArgumentParser(
        description="Record Mach-O size, hashes, sections, and nstrtable metrics."
    )
    parser.add_argument("binary")
    parser.add_argument("otool_l")
    parser.add_argument("output")
    parser.add_argument("--label", required=True)
    parser.add_argument("--nstrtable-output")
    args = parser.parse_args()

    file_size = os.path.getsize(args.binary)
    binary_hash = hashlib.sha256()
    with open(args.binary, "rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            binary_hash.update(chunk)

    sections = parse_otool_sections(args.otool_l)
    section_docs = {}
    nstrtable = None
    with open(args.binary, "rb") as handle:
        for section in sections:
            key = f"{section['segname']},{section['sectname']}"
            if key in section_docs:
                raise SystemExit(f"{args.binary}: duplicate section {key}")
            data = read_section(handle, section)
            section_docs[key] = {
                "size": section["size"],
                "sha256": sha256_bytes(data),
            }
            if section["sectname"] == "__nstrtable":
                if nstrtable is not None:
                    raise SystemExit(
                        f"{args.binary}: more than one __nstrtable section"
                    )
                metrics = string_table_metrics(data)
                nstrtable = {
                    "segment": section["segname"],
                    "section": section["sectname"],
                    "bytes": section["size"],
                    "sha256": sha256_bytes(data),
                    **metrics,
                }
                if args.nstrtable_output:
                    with open(args.nstrtable_output, "wb") as table:
                        table.write(data)

    if nstrtable is None:
        raise SystemExit(f"{args.binary}: no __nstrtable Mach-O section found")

    document = {
        "label": args.label,
        "binary": os.path.abspath(args.binary),
        "bytes": file_size,
        "sha256": binary_hash.hexdigest(),
        "sections": section_docs,
        "nstrtable": nstrtable,
    }
    with open(args.output, "w", encoding="utf-8") as handle:
        json.dump(document, handle, indent=2)
        handle.write("\n")


if __name__ == "__main__":
    try:
        main()
    except OSError as error:
        print(f"error: {error}", file=sys.stderr)
        raise SystemExit(1)
