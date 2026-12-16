#!/usr/bin/env python3
"""Encoding-level Week 8 candidates from the Week 7 liveness disassembly."""
import re, struct

DIS = "/tmp/nax-week8/analysis/nax.dis"
INS_RE = re.compile(r"^\s*([0-9a-f]+):\s+((?:[0-9a-f]{2}(?:\s+|$))+)\s*(.*)$")
SEC_RE = re.compile(r"^Disassembly of section (.*):$")
OBJ_RE = re.compile(r"^([^:\s]+\.(?:n|x)\.o):\s+file format ")

def parse():
    sections = {}
    cur_sec = None
    cur = None
    with open(DIS, errors="replace") as fh:
        for line in fh:
            if OBJ_RE.match(line):
                cur_sec = None
                continue
            m = SEC_RE.match(line)
            if m:
                cur_sec = m.group(1).strip()
                sections.setdefault(cur_sec, [])
                cur = None
                continue
            m = INS_RE.match(line)
            if not m or cur_sec is None:
                continue
            addr = int(m.group(1), 16)
            raw = bytes(int(x, 16) for x in m.group(2).split())
            text = m.group(3).strip()
            if not text:
                if cur is not None:
                    cur[2] += raw
                    cur[3] = cur[0] + len(cur[2])
                continue
            cur = [addr, text, raw, addr + len(raw)]
            sections[cur_sec].append(cur)
    return sections

def imm_from_text(text):
    m = re.search(r"\$(-?0x[0-9a-f]+|-?[0-9]+)", text)
    if not m:
        return None
    return int(m.group(1), 0) if not m.group(1).lstrip("-").startswith("0x") else int(m.group(1), 16)

def s8(v):
    return v - 0x100 if v >= 0x80 else v

def s32(v):
    return v - 0x100000000 if v >= 0x80000000 else v

def main():
    secs = parse()
    npro = nsub = 0
    imm7 = imm7_fit = 0
    imm10 = imm10_fit32 = 0
    near_cond = near_cond_fit = 0
    near_cond_bytes = near_cond_fit_bytes = 0
    near_jmp = near_jmp_fit = 0
    short_cond = short_jmp = 0
    by_mnem = {}
    for sec, insns in secs.items():
        if len(insns) >= 2 and " ".join(insns[0][1].split()).startswith("push %rbp") and " ".join(insns[1][1].split()).startswith("mov %rsp,%rbp"):
            npro += 1
        if len(insns) >= 3 and re.match(r"sub \$[0-9a-fx]+,%rsp", " ".join(insns[2][1].split())):
            nsub += 1
        for addr, text, raw, end in insns:
            mnem = text.split()[0]
            by_mnem[mnem] = by_mnem.get(mnem, 0) + 1
            if mnem == "mov" and len(raw) == 7 and raw[0] in (0x48, 0x49, 0x4c, 0x4d) and raw[1] == 0xc7:
                imm7 += 1
                v = imm_from_text(text)
                if v is not None and 0 <= v <= 0x7fffffff:
                    imm7_fit += 1
            elif (mnem in ("mov", "movabs") and len(raw) == 10 and raw[0] in (0x48, 0x49, 0x4c, 0x4d)
                  and 0xb8 <= raw[1] <= 0xbf):
                imm10 += 1
                v = imm_from_text(text)
                if v is not None and 0 <= v <= 0xffffffff:
                    imm10_fit32 += 1
            elif len(raw) == 6 and raw[0] == 0x0f and 0x80 <= raw[1] <= 0x8f:
                near_cond += 1
                near_cond_bytes += 6
                disp = s32(struct.unpack_from("<I", raw, 2)[0])
                target = end + disp
                if -128 <= (target - end) <= 127:
                    near_cond_fit += 1
                    near_cond_fit_bytes += 6
            elif len(raw) == 2 and (0x70 <= raw[0] <= 0x7f):
                short_cond += 1
            elif len(raw) == 5 and raw[0] == 0xe9:
                near_jmp += 1
                disp = s32(struct.unpack_from("<I", raw, 1)[0])
                target = end + disp
                if -128 <= (target - end) <= 127:
                    near_jmp_fit += 1
            elif len(raw) == 2 and raw[0] == 0xeb:
                short_jmp += 1
    lines = [
        f"closures_with_push_mov_rbp {npro}",
        f"closures_with_frame_sub {nsub}",
        f"frame_setup_bytes {npro*4 + nsub*4}",
        f"frame_teardown_bytes {nsub*5}",
        f"mov_r64_imm32_7byte {imm7}",
        f"mov_r64_imm32_7byte_immediate_le_INT32_MAX {imm7_fit}",
        f"mov_r64_imm32_theoretical_saving_if_5byte {imm7_fit*2}",
        f"movabs_10byte {imm10}",
        f"movabs_10byte_immediate_le_UINT32_MAX {imm10_fit32}",
        f"movabs_theoretical_saving_if_5byte {imm10_fit32*5}",
        f"near_conditional_6byte {near_cond}",
        f"near_conditional_rel8_fits {near_cond_fit}",
        f"near_conditional_theoretical_saving_if_short {near_cond_fit*4}",
        f"short_conditional_2byte_already {short_cond}",
        f"near_jmp_5byte {near_jmp}",
        f"near_jmp_rel8_fits {near_jmp_fit}",
        f"near_jmp_theoretical_saving_if_short {near_jmp_fit*3}",
        f"short_jmp_2byte_already {short_jmp}",
        f"total_branch_relaxation_theoretical_saving {near_cond_fit*4 + near_jmp_fit*3}",
    ]
    print("\n".join(lines))
    with open("/tmp/nax-week8/analysis/WEEK8-encodings.txt", "w") as fh:
        fh.write("\n".join(lines) + "\n")

if __name__ == "__main__":
    main()
