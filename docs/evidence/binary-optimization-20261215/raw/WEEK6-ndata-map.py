#!/usr/bin/env python3
"""Attribute every byte of a Nax ELF .ndata image.

Usage: week6_ndata_map_exact.py <event-probe.unstripped> [output-prefix]

The parser is deliberately self-contained so the evidence can be reproduced
without pyelftools. It reads the compiler's final rtype/fndef records and
reconstructs the data_put() allocation ranges that own .ndata bytes.
"""

import collections
import struct
import sys


SHT_SYMTAB = 2
SHT_NOBITS = 8
POINTER_SIZE = 8
RTYPE_SIZE = 80
RTYPE_FIELD_SIZE = 24
FDEF_SIZE = 64

KIND_NAMES = {
    1: "null",
    2: "bool",
    3: "i8",
    4: "u8",
    5: "i16",
    6: "u16",
    7: "i32",
    8: "u32",
    9: "i64",
    10: "u64",
    11: "f32",
    12: "f64",
    13: "string",
    14: "vec",
    15: "arr",
    16: "map",
    17: "set",
    18: "tuple",
    19: "struct",
    20: "fn",
    21: "chan",
    22: "coroutine",
    23: "ref",
    24: "ptr",
    25: "anyptr",
    26: "any",
    27: "union",
    28: "interface",
    29: "tagged_union",
    30: "enum",
    31: "void",
    32: "unknown",
    33: "raw_string",
    34: "fn_t",
    35: "integer_t",
    36: "floater_t",
    37: "all_t",
    38: "ident",
    39: "gc_env",
    40: "gc_env_value",
    41: "gc_env_values",
}
for _i, _name in enumerate(
    ("i8x16", "u8x16", "i16x8", "u16x8", "i32x4", "u32x4",
     "i64x2", "u64x2", "f32x4", "f64x2", "v128")
):
    KIND_NAMES[42 + _i] = _name


def align_up(value, alignment):
    return (value + alignment - 1) & ~(alignment - 1)


def calc_gc_bits_size(size, ptr_size=POINTER_SIZE):
    size = align_up(size, ptr_size)
    gc_bits_size = size // ptr_size
    return align_up(gc_bits_size, 8) // 8


def kind_name(kind):
    return KIND_NAMES.get(kind, "kind%d" % kind)


def hashes_size(kind, length):
    # Mirrors src/rtype.h. The field array is length * 24 B for structs.
    if kind in (14, 15, 17, 21, 23, 24):
        return 8
    if kind == 16:
        return 16
    if kind in (18, 27, 29):
        return 8 * length
    if kind == 19:
        return RTYPE_FIELD_SIZE * length
    return 0


class Elf:
    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            self.data = f.read()
        data = self.data
        self.e_shoff = struct.unpack_from("<Q", data, 0x28)[0]
        self.e_shentsize = struct.unpack_from("<H", data, 0x3A)[0]
        self.e_shnum = struct.unpack_from("<H", data, 0x3C)[0]
        self.e_shstrndx = struct.unpack_from("<H", data, 0x3E)[0]
        self.sections = []
        for i in range(self.e_shnum):
            off = self.e_shoff + i * self.e_shentsize
            vals = struct.unpack_from("<IIQQQQIIQQ", data, off)
            self.sections.append({
                "name_index": vals[0],
                "type": vals[1],
                "flags": vals[2],
                "addr": vals[3],
                "offset": vals[4],
                "size": vals[5],
                "link": vals[6],
                "info": vals[7],
                "align": vals[8],
                "entsize": vals[9],
            })
        shstr = self.sections[self.e_shstrndx]
        for section in self.sections:
            start = shstr["offset"] + section["name_index"]
            end = data.index(b"\0", start)
            section["name"] = data[start:end].decode("utf-8", "replace")
        self.symbols = {}
        for section in self.sections:
            if section["type"] != SHT_SYMTAB:
                continue
            strtab = self.sections[section["link"]]
            count = section["size"] // section["entsize"]
            for i in range(count):
                off = section["offset"] + i * section["entsize"]
                st_name, st_info, st_other, st_shndx, st_value, st_size = \
                    struct.unpack_from("<IBBHQQ", data, off)
                start = strtab["offset"] + st_name
                end = data.index(b"\0", start)
                name = data[start:end].decode("utf-8", "replace")
                if name:
                    self.symbols[name] = {
                        "value": st_value,
                        "size": st_size,
                        "shndx": st_shndx,
                        "info": st_info,
                    }

    def section(self, name):
        for section in self.sections:
            if section["name"] == name:
                return section
        raise KeyError(name)

    def read_vaddr(self, addr, size):
        for section in self.sections:
            if section["type"] == SHT_NOBITS:
                continue
            if section["addr"] <= addr and addr + size <= section["addr"] + section["size"]:
                off = section["offset"] + (addr - section["addr"])
                return self.data[off:off + size]
        raise KeyError("vaddr %#x size %d is not in a file-backed section" % (addr, size))

    def u64(self, addr):
        return struct.unpack("<Q", self.read_vaddr(addr, 8))[0]

    def symbol_address(self, name):
        return self.symbols[name]["value"]

    def string_at_offset(self, nstr, offset):
        if offset is None or offset < 0:
            return ""
        addr = nstr["addr"] + offset
        # Read one byte at a time so the empty string at offset 0 is safe.
        out = bytearray()
        while len(out) < 4096:
            byte = self.read_vaddr(addr + len(out), 1)[0]
            if byte == 0:
                break
            out.append(byte)
        return out.decode("utf-8", "replace")


def parse_rtypes(elf, rtype_data, rtype_count, nstr):
    rtypes = []
    for i in range(rtype_count):
        base = rtype_data + i * RTYPE_SIZE
        raw = elf.read_vaddr(base, RTYPE_SIZE)
        ident_offset, gc_heap_size, storage_size, rhash, last_ptr, kind, \
            storage_kind, malloc_gc_bits_offset, gc_bits, align, length, \
            hashes_offset = struct.unpack_from("<QQQqQiiqQBxH4xq", raw)
        rtypes.append({
            "index": i,
            "addr": base,
            "ident_offset": ident_offset,
            "gc_heap_size": gc_heap_size,
            "storage_size": storage_size,
            "hash": rhash,
            "last_ptr": last_ptr,
            "kind": kind,
            "storage_kind": storage_kind,
            "malloc_gc_bits_offset": malloc_gc_bits_offset,
            "gc_bits": gc_bits,
            "align": align,
            "length": length,
            "hashes_offset": hashes_offset,
            "name": elf.string_at_offset(nstr, ident_offset) if ident_offset else "",
        })
    return rtypes


def parse_fndefs(elf, fndef_data, fndef_count):
    fndefs = []
    for i in range(fndef_count):
        base = fndef_data + i * FDEF_SIZE
        raw = elf.read_vaddr(base, FDEF_SIZE)
        fields = struct.unpack_from("<QQQqQQQQ", raw)
        fndefs.append({
            "index": i,
            "addr": base,
            "base": fields[0],
            "size": fields[1],
            "stack_size": fields[2],
            "line": fields[3],
            "column": fields[4],
            "name_offset": fields[5],
            "relpath_offset": fields[6],
            "gc_bits_offset": fields[7],
        })
    return fndefs


def parse(path, output_prefix):
    elf = Elf(path)
    ndata = elf.section(".ndata")
    nstr = elf.section(".nstrtable")
    data = elf.section(".data")
    text = elf.section(".text")

    symbols = {
        "rtype_data": elf.symbol_address("rt_rtype_data"),
        "rtype_count": elf.u64(elf.symbol_address("rt_rtype_count")),
        "fndef_data": elf.symbol_address("rt_fndef_data"),
        "fndef_count": elf.u64(elf.symbol_address("rt_fndef_count")),
        "symdef_data": elf.symbol_address("rt_symdef_data"),
        "symdef_count": elf.u64(elf.symbol_address("rt_symdef_count")),
        "errset_offset": elf.u64(elf.symbol_address("rt_errset_offset")),
        "errset_count": elf.u64(elf.symbol_address("rt_errset_count")),
    }

    rtypes = parse_rtypes(elf, symbols["rtype_data"], symbols["rtype_count"], nstr)
    fndefs = parse_fndefs(elf, symbols["fndef_data"], symbols["fndef_count"])

    ranges = []
    for rtype in rtypes:
        i = rtype["index"]
        name = rtype["name"]
        if rtype["malloc_gc_bits_offset"] != -1:
            size = calc_gc_bits_size(rtype["gc_heap_size"])
            if size:
                ranges.append({
                    "start": rtype["malloc_gc_bits_offset"],
                    "size": size,
                    "category": "rtype_gc_bits",
                    "owner": "rtype[%d]" % i,
                    "kind": rtype["kind"],
                    "name": name,
                })
        size = hashes_size(rtype["kind"], rtype["length"])
        if rtype["hashes_offset"] != -1 and size:
            ranges.append({
                "start": rtype["hashes_offset"],
                "size": size,
                "category": "rtype_hashes_or_fields",
                "owner": "rtype[%d]" % i,
                "kind": rtype["kind"],
                "name": name,
            })

    zero_gc = 0
    for fndef in fndefs:
        size = calc_gc_bits_size(fndef["stack_size"])
        if size:
            ranges.append({
                "start": fndef["gc_bits_offset"],
                "size": size,
                "category": "fndef_gc_bits",
                "owner": "fndef[%d]" % fndef["index"],
                "kind": None,
                "name": "",
            })
        else:
            zero_gc += 1

    if symbols["errset_offset"] != 0xFFFFFFFFFFFFFFFF and symbols["errset_count"]:
        ranges.append({
            "start": symbols["errset_offset"],
            "size": symbols["errset_count"] * 16,
            "category": "errset_table",
            "owner": "errset_table",
            "kind": None,
            "name": "",
        })

    ranges.sort(key=lambda r: (r["start"], r["size"], r["category"], r["owner"]))
    overlap = []
    prev_end = 0
    for r in ranges:
        if r["start"] < prev_end:
            overlap.append(r)
        prev_end = max(prev_end, r["start"] + r["size"])

    gaps = []
    prev_end = 0
    for r in ranges:
        if r["start"] > prev_end:
            gaps.append((prev_end, r["start"] - prev_end))
        prev_end = max(prev_end, r["start"] + r["size"])
    if prev_end < ndata["size"]:
        gaps.append((prev_end, ndata["size"] - prev_end))

    categories = collections.Counter()
    for r in ranges:
        categories[r["category"]] += r["size"]

    max_end = max((r["start"] + r["size"] for r in ranges), default=0)
    large_gaps = [g for g in gaps if g[1] > 1024]
    small_gaps = [g for g in gaps if g[1] <= 1024]

    print("binary", path)
    print("sections: .text=%d .data=%d .ndata=%d .nstrtable=%d" %
          (text["size"], data["size"], ndata["size"], nstr["size"]))
    print("counts: rtype=%d fndef=%d symdef=%d errset=%d" %
          (symbols["rtype_count"], symbols["fndef_count"],
           symbols["symdef_count"], symbols["errset_count"]))
    print("addresses: rtype_data=%#x fndef_data=%#x symdef_data=%#x "
          "ndata=%#x nstrtable=%#x" %
          (symbols["rtype_data"], symbols["fndef_data"], symbols["symdef_data"],
           ndata["addr"], nstr["addr"]))
    print("owned_ranges=%d owned_bytes=%d max_end=%d" %
          (len(ranges), sum(r["size"] for r in ranges), max_end))
    print("categories:")
    for category in sorted(categories):
        print("  %s %d" % (category, categories[category]))
    print("gaps: count=%d bytes=%d large=%d small=%d" %
          (len(gaps), sum(g[1] for g in gaps), len(large_gaps), len(small_gaps)))
    for start, size in gaps:
        print("  gap %d..%d size=%d" % (start, start + size, size))
    if overlap:
        print("OVERLAP_RANGES=%d" % len(overlap))
        for r in overlap[:20]:
            print("  overlap", r)
    else:
        print("OVERLAP_RANGES=0")
    print("large_gap_total=%d" % sum(g[1] for g in large_gaps))
    print("small_gap_total=%d" % sum(g[1] for g in small_gaps))
    print("zero_stack_gc_fndefs=%d" % zero_gc)

    if output_prefix:
        with open(output_prefix + ".rtypes.tsv", "w") as f:
            f.write("index\thash\tkind\tname\tgc_offset\tgc_bytes\t"
                    "hashes_offset\thashes_bytes\tlength\tfield_count\n")
            for rtype in rtypes:
                gc_bytes = (calc_gc_bits_size(rtype["gc_heap_size"])
                            if rtype["malloc_gc_bits_offset"] != -1 else 0)
                hbytes = (hashes_size(rtype["kind"], rtype["length"])
                          if rtype["hashes_offset"] != -1 else 0)
                field_count = rtype["length"] if rtype["kind"] == 19 else 0
                f.write("%d\t%d\t%s\t%s\t%d\t%d\t%d\t%d\t%d\t%d\n" % (
                    rtype["index"], rtype["hash"], kind_name(rtype["kind"]),
                    rtype["name"], rtype["malloc_gc_bits_offset"], gc_bytes,
                    rtype["hashes_offset"], hbytes, rtype["length"], field_count))

        with open(output_prefix + ".ranges.tsv", "w") as f:
            f.write("start\tend\tsize\tcategory\towner\tkind\tname\n")
            for r in ranges:
                f.write("%d\t%d\t%d\t%s\t%s\t%s\t%s\n" % (
                    r["start"], r["start"] + r["size"], r["size"],
                    r["category"], r["owner"],
                    kind_name(r["kind"]) if r["kind"] is not None else "",
                    r["name"]))

        with open(output_prefix + ".gaps.tsv", "w") as f:
            f.write("start\tend\tsize\tclassification\n")
            for start, size in gaps:
                f.write("%d\t%d\t%d\t%s\n" % (
                    start, start + size, size,
                    "large_unowned" if size > 1024 else "alignment_or_padding"))

        with open(output_prefix + ".counts.tsv", "w") as f:
            f.write("kind\tcount\n")
            counts = collections.Counter(kind_name(r["kind"]) for r in rtypes)
            for kind in sorted(counts):
                f.write("%s\t%d\n" % (kind, counts[kind]))

    print("kind_counts:")
    counts = collections.Counter(kind_name(r["kind"]) for r in rtypes)
    for kind in sorted(counts):
        print("  %s %d" % (kind, counts[kind]))


def main():
    if len(sys.argv) < 2:
        raise SystemExit("usage: %s <binary> [output-prefix]" % sys.argv[0])
    binary = sys.argv[1]
    output_prefix = sys.argv[2] if len(sys.argv) > 2 else None
    parse(binary, output_prefix)


if __name__ == "__main__":
    main()
