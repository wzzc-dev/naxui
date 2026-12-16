#!/usr/bin/env python3
"""Week 8 .text characterization over the Week 7 liveness archive.

Reads ELF64 objects directly (no pyelftools dependency) and the combined
objdump -d output produced for the archive.  Produces per-closure sizes,
opcode/MOV histograms, exact whole-section duplicates, normalized
(operand-shape) near duplicates, and repeated normalized 8-instruction
windows.  Report only: no folding is performed.
"""
import collections
import hashlib
import os
import re
import struct
import sys

ARCHIVE = "/tmp/nax-week8/arx"
DIS = "/tmp/nax-week8/analysis/nax.dis"
OUT = "/tmp/nax-week8/analysis"

ELF_HDR = struct.Struct("<16sHHIQQQIHHHHHH")
SHDR = struct.Struct("<IIQQQQIIQQ")


def elf_sections(path):
    data = open(path, "rb").read()
    (ident, e_type, e_machine, e_version, e_entry, e_phoff, e_shoff,
     e_flags, e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum,
     e_shstrndx) = ELF_HDR.unpack_from(data, 0)
    if ident[:4] != b"\x7fELF" or ident[4] != 2:
        raise ValueError(path)
    shdrs = [SHDR.unpack_from(data, e_shoff + i * e_shentsize)
             for i in range(e_shnum)]
    shstr = shdrs[e_shstrndx]
    strtab = data[shstr[4]:shstr[4] + shstr[5]]
    out = []
    for sh in shdrs:
        name_off, sh_type, sh_flags, sh_addr, sh_offset, sh_size = sh[:6]
        end = strtab.find(b"\0", name_off)
        name = strtab[name_off:end].decode("utf-8", "replace")
        if name.startswith(".text.") and sh_type == 1:
            out.append((name, data[sh_offset:sh_offset + sh_size]))
    return out


INS_RE = re.compile(r"^\s*([0-9a-f]+):\s+((?:[0-9a-f]{2}(?:\s+|$))+)\s*(.*)$")
SEC_RE = re.compile(r"^Disassembly of section (.*):$")
OBJ_RE = re.compile(r"^([^:\s]+\.(?:n|x)\.o):\s+file format ")


def normalize(text):
    # Drop symbolic annotations and comments.
    text = re.sub(r"<[^>]*>", "", text)
    text = text.split("#", 1)[0]
    # Remove REX/data16 prefixes from the mnemonic so they group by operation.
    text = re.sub(r"^(?:rex(?:\.[A-Za-z0-9]+)?|data16|lock|rep[nez]*)\s+", "", text)
    text = text.strip()
    # Numeric immediates, displacements, and branch targets -> IMM.
    text = re.sub(r"-?0x[0-9a-f]+", "IMM", text)
    text = re.sub(r"(?<![%\w])-?[0-9]+(?![%\w])", "IMM", text)
    # Bare hexadecimal branch targets such as "2b" or "1f".
    text = re.sub(r"(?<![%\w])[0-9a-f]+(?![%\w])", "IMM", text)
    return re.sub(r"\s+", " ", text).strip()


def mnemonic(text):
    text = re.sub(r"<[^>]*>", "", text).split("#", 1)[0].strip()
    text = re.sub(r"^(?:rex(?:\.[A-Za-z0-9]+)?|data16|lock|rep[nez]*)\s+", "", text)
    return text.split(None, 1)[0] if text else "?"


def parse_dis(path):
    """Return {(object, section): [(normalized, bytes, mnemonic), ...]}."""
    sections = {}
    obj = None
    sec = None
    cur = None
    with open(path, "r", errors="replace") as fh:
        for line in fh:
            m = OBJ_RE.match(line)
            if m:
                obj = m.group(1)
                sec = None
                continue
            m = SEC_RE.match(line)
            if m:
                sec = m.group(1).strip()
                sections.setdefault((obj, sec), [])
                cur = None
                continue
            m = INS_RE.match(line)
            if not m or sec is None:
                continue
            addr = int(m.group(1), 16)
            nbytes = len(m.group(2).split())
            text = m.group(3).strip()
            if not text:
                # Continuation of the previous instruction's byte listing.
                if cur is not None:
                    cur[1] += nbytes
                continue
            norm = normalize(text)
            cur = [norm, nbytes, mnemonic(text)]
            sections[(obj, sec)].append(cur)
    return sections


def h_hex(data):
    return hashlib.sha256(data).hexdigest()


def h_norm(items):
    h = hashlib.sha256()
    for item in items:
        h.update(item[0].encode())
        h.update(b"\n")
    return h.hexdigest()


def main():
    sec_rows = []
    for name in sorted(os.listdir(ARCHIVE)):
        if not name.endswith(".o"):
            continue
        for secname, blob in elf_sections(os.path.join(ARCHIVE, name)):
            sec_rows.append({"obj": name, "sec": secname, "size": len(blob),
                             "sha": h_hex(blob)})

    dis = parse_dis(DIS)
    by_key = {(r["obj"], r["sec"]): r for r in sec_rows}
    for key, items in dis.items():
        row = by_key.get(key)
        if row is None:
            continue
        row["insns"] = len(items)
        row["norm"] = h_norm(items)
        row["mnemonic_hist"] = collections.Counter(i[2] for i in items)
        row["mov_forms"] = collections.Counter()
        for norm, nbytes, mnem in items:
            if mnem == "mov":
                if "(" in norm and ")" in norm:
                    # memory operand: identify source vs dest by comma order.
                    left, _, right = norm.partition(",")
                    if "(" in left:
                        row["mov_forms"]["mem->reg"] += 1
                    else:
                        row["mov_forms"]["reg->mem"] += 1
                elif re.search(r"\$IMM", norm):
                    row["mov_forms"]["imm->reg"] += 1
                else:
                    row["mov_forms"]["reg->reg"] += 1

    missing = [r for r in sec_rows if "insns" not in r]
    rows = sorted(sec_rows, key=lambda r: (-r["size"], r["obj"], r["sec"]))
    total = sum(r["size"] for r in rows)
    total_insns = sum(r.get("insns", 0) for r in rows)

    with open(os.path.join(OUT, "WEEK8-closures.tsv"), "w") as fh:
        fh.write("object\tsection\tsize\tinstructions\tsha256\tnormalized_sha256\n")
        for r in rows:
            fh.write(f'{r["obj"]}\t{r["sec"]}\t{r["size"]}\t{r.get("insns", "")}\t'
                     f'{r["sha"]}\t{r.get("norm", "")}\n')

    with open(os.path.join(OUT, "WEEK8-top30.tsv"), "w") as fh:
        fh.write("rank\tobject\tsection\tsize\tshare_of_nax_text\n")
        for i, r in enumerate(rows[:30], 1):
            fh.write(f'{i}\t{r["obj"]}\t{r["sec"]}\t{r["size"]}\t{r["size"]/total:.6f}\n')

    opcode = collections.Counter()
    opcode_bytes = collections.Counter()
    mov_forms = collections.Counter()
    mov_form_bytes = collections.Counter()
    for r in rows:
        for mnem, n in r.get("mnemonic_hist", {}).items():
            opcode[mnem] += n
        for form, n in r.get("mov_forms", {}).items():
            mov_forms[form] += n
    # Byte attribution needs a second pass over parsed instructions.
    for items in dis.values():
        for norm, nbytes, mnem in items:
            opcode_bytes[mnem] += nbytes
            if mnem == "mov":
                if "(" in norm and ")" in norm:
                    left, _, right = norm.partition(",")
                    form = "mem->reg" if "(" in left else "reg->mem"
                elif "$IMM" in norm:
                    form = "imm->reg"
                else:
                    form = "reg->reg"
                mov_form_bytes[form] += nbytes
    with open(os.path.join(OUT, "WEEK8-opcodes.tsv"), "w") as fh:
        fh.write("mnemonic\tinstructions\tbytes\n")
        for mnem, n in opcode.most_common():
            fh.write(f"{mnem}\t{n}\t{opcode_bytes[mnem]}\n")
    with open(os.path.join(OUT, "WEEK8-mov-forms.tsv"), "w") as fh:
        fh.write("form\tinstructions\tbytes\n")
        for form, n in mov_forms.most_common():
            fh.write(f"{form}\t{n}\t{mov_form_bytes[form]}\n")

    # Exact whole-section duplicates.
    exact = collections.defaultdict(list)
    for r in rows:
        exact[r["sha"]].append(r)
    exact_groups = [g for g in exact.values() if len(g) > 1]
    exact_groups.sort(key=lambda g: (-(g[0]["size"] * (len(g) - 1)), -g[0]["size"]))
    # Normalized duplicates ignore immediates/addresses.
    near = collections.defaultdict(list)
    for r in rows:
        if r.get("norm"):
            near[r["norm"]].append(r)
    near_groups = [g for g in near.values() if len(g) > 1]
    near_groups.sort(key=lambda g: (-(min(x["size"] for x in g) * (len(g) - 1)),
                                    -min(x["size"] for x in g)))
    with open(os.path.join(OUT, "WEEK8-duplicates.tsv"), "w") as fh:
        fh.write("kind\tgroup\tsize_min\tsize_max\tcount\tredundant_bytes\tsample_members\n")
        for gi, g in enumerate(exact_groups, 1):
            sizes = [x["size"] for x in g]
            redundant = sum(sizes) - sizes[0]
            sample = ";".join(f'{x["obj"]}:{x["sec"]}' for x in g[:4])
            fh.write(f"exact\t{gi}\t{min(sizes)}\t{max(sizes)}\t{len(g)}\t{redundant}\t{sample}\n")
        for gi, g in enumerate(near_groups, 1):
            sizes = [x["size"] for x in g]
            redundant = sum(sizes) - min(sizes)
            sample = ";".join(f'{x["obj"]}:{x["sec"]}' for x in g[:4])
            fh.write(f"normalized\t{gi}\t{min(sizes)}\t{max(sizes)}\t{len(g)}\t{redundant}\t{sample}\n")

    # Repeated normalized 8-instruction windows.  This is a gross,
    # overlapping-window count, not a foldable byte estimate.
    gram_counts = collections.Counter()
    gram_bytes = {}
    gram_secs = {}
    for key, items in dis.items():
        norms = [x[0] for x in items]
        nbytes = [x[1] for x in items]
        for i in range(0, len(norms) - 7):
            window = tuple(norms[i:i + 8])
            keyh = hash(window)
            gram_counts[keyh] += 1
            if keyh not in gram_bytes:
                gram_bytes[keyh] = sum(nbytes[i:i + 8])
                gram_secs[keyh] = (key, window)
    repeated = [(h, c) for h, c in gram_counts.items() if c > 1]
    repeated.sort(key=lambda x: (-x[1] * gram_bytes[x[0]], -x[1]))
    gross = sum(gram_bytes[h] * (c - 1) for h, c in repeated)
    with open(os.path.join(OUT, "WEEK8-near-grams.tsv"), "w") as fh:
        fh.write("rank\tcount\twindow_bytes\tgross_repeated_bytes\tsection\tnormalized_window\n")
        for i, (h, c) in enumerate(repeated[:50], 1):
            key, window = gram_secs[h]
            fh.write(f"{i}\t{c}\t{gram_bytes[h]}\t{gram_bytes[h]*(c-1)}\t"
                     f'{key[0]}:{key[1]}\t{" | ".join(window)}\n')

    # Alignment / padding model per closure section.
    def pad(total_bytes, align):
        return (align - total_bytes % align) % align
    align_stats = {}
    for align in (8, 16, 32):
        align_stats[align] = sum(pad(r["size"], align) for r in rows)

    # Object attribution.
    obj_bytes = collections.Counter()
    for r in rows:
        obj_bytes[r["obj"]] += r["size"]
    with open(os.path.join(OUT, "WEEK8-objects.tsv"), "w") as fh:
        fh.write("object\tsections\tbytes\tshare\n")
        obj_count = collections.Counter(r["obj"] for r in rows)
        for obj, b in obj_bytes.most_common():
            fh.write(f"{obj}\t{obj_count[obj]}\t{b}\t{b/total:.6f}\n")

    summary = []
    summary.append(f"nax_text_sections {len(rows)}")
    summary.append(f"nax_text_bytes {total}")
    summary.append(f"parsed_instructions {total_insns}")
    summary.append(f"parsed_sections {len(dis)}")
    summary.append(f"missing_disassembly {len(missing)}")
    sizes = sorted(r["size"] for r in rows)
    def pct(p):
        pos = (len(sizes) - 1) * p
        lo = int(pos)
        hi = min(lo + 1, len(sizes) - 1)
        return sizes[lo] + (sizes[hi] - sizes[lo]) * (pos - lo)
    summary.append(f"size_min {sizes[0]}")
    summary.append(f"size_median {pct(0.5):.1f}")
    summary.append(f"size_max {sizes[-1]}")
    summary.append(f"size_mean {total/len(rows):.1f}")
    for p in (0.5, 0.75, 0.9, 0.95, 0.99, 0.999):
        summary.append(f"size_p{int(p*1000)/10:g} {pct(p):.1f}")
    summary.append(f"top30_bytes {sum(r['size'] for r in rows[:30])}")
    summary.append(f"top30_share {sum(r['size'] for r in rows[:30])/total:.6f}")
    summary.append(f"exact_duplicate_groups {len(exact_groups)}")
    summary.append(f"exact_duplicate_redundant_bytes {sum((sum(x['size'] for x in g) - g[0]['size']) for g in exact_groups)}")
    summary.append(f"normalized_duplicate_groups {len(near_groups)}")
    summary.append(f"normalized_duplicate_redundant_bytes {sum((sum(x['size'] for x in g) - min(x['size'] for x in g)) for g in near_groups)}")
    summary.append(f"repeated_8gram_windows {len(repeated)}")
    summary.append(f"repeated_8gram_gross_overlapping_bytes {gross}")
    for align in (8, 16, 32):
        summary.append(f"alignment_{align}_padding_bytes {align_stats[align]}")
    summary.append("top_exact_duplicate_group "
                   + (f'{exact_groups[0][0]["size"]}B x {len(exact_groups[0])}' if exact_groups else "none"))
    summary.append("top_normalized_duplicate_group "
                   + (f'{min(x["size"] for x in near_groups[0])}B x {len(near_groups[0])}' if near_groups else "none"))
    with open(os.path.join(OUT, "WEEK8-analysis-summary.txt"), "w") as fh:
        fh.write("\n".join(summary) + "\n")
    print("\n".join(summary))


if __name__ == "__main__":
    main()
