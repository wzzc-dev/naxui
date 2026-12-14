// CMP then CSEL. Both inputs are read before the result overwrites a register.
const SIGNED_GE = 10
const SIGNED_LE = 13

#target arm64
inst CMP_SELECT64(reg64 a, reg64 b, imm condition):(reg64 dst) -> {
    @assert(condition.val == 10 || condition.val == 13, 'expected GE or LE')
    u32 compare = 0xeb00001f | (b.id << 16) | (a.id << 5)
    u32 select_word = 0x9a800000 | (b.id << 16) | ((condition.val as u32) << 12) |
        (a.id << 5) | dst.id
    return [compare, select_word]
}

#target arm64
pub asm clamp_dim(int value, int lower, int upper):int {
    int v = CMP_SELECT64 value, lower, SIGNED_GE
    BLT upper, 0, done
    v = CMP_SELECT64 v, upper, SIGNED_LE
done:
    RET v
}

// Same architectural instruction as VADD on f32x4 in the portable asm loop.
#target arm64
inst FADD4S(vreg a, vreg b):(vreg dst) -> {
    return 0x4e20d400 | (b.id << 16) | (a.id << 5) | dst.id
}
