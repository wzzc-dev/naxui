// The runner checks hw.optional.arm.FEAT_FP16 before launching this binary.
// FADD Vd.8H, Vn.8H, Vm.8H performs eight half-precision additions.
#target arm64
inst FADD8H(vreg a, vreg b):(vreg dst) -> {
    return 0x4e401400 | (b.id << 16) | (a.id << 5) | dst.id
}

#target arm64
asm add_half8(ptr<[u16;8]> a, ptr<[u16;8]> b, ptr<[u16;8]> out) {
    v128 p = VLD [a]
    v128 q = VLD [b]
    v128 sum = FADD8H p, q
    [out] = VST sum
    RET
}

fn main() {
    // IEEE binary16 bit patterns. The inputs and sums are all exact.
    [u16;8] a = [0x3c00, 0xbc00, 0x4000, 0x3800, 0x4400, 0x4800, 0x4c00, 0xc000]
    [u16;8] b = [0x4000, 0x3c00, 0xb800, 0x3800, 0xc400, 0x4800, 0xc800, 0xc000]
    [u16;8] expected = [0x4200, 0, 0x3e00, 0x3c00, 0, 0x4c00, 0x4800, 0xc400]
    [u16;8] out = [0; 8]
    add_half8(&a, &b, &out)
    for int i = 0; i < 8; i += 1 {
        if out[i] != expected[i] {
            println('FP16 mismatch', i, out[i], expected[i])
            return
        }
    }
    println('FP16_OK')
}
