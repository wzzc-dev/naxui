// Same lower bound, then optional upper bound, as core/layout.n.
pub asm clamp_dim(int value, int lower, int upper):int {
    BGE value, lower, check_upper
    value = MOV lower
check_upper:
    BLT upper, 0, done
    BLE value, upper, done
    value = MOV upper
done:
    RET value
}

pub asm offset_scalar(ptr<[f32;4096]> positions, ptr<[f32;4096]> deltas) {
    i64 i = 0
loop:
    f32 p = LD [positions + i * 4]
    f32 d = LD [deltas + i * 4]
    p = FADD p, d
    [positions + i * 4] = ST p
    i = ADD i, 1
    BLT i, 4096, loop
    RET
}

pub asm offset_simd(ptr<[f32;4096]> positions, ptr<[f32;4096]> deltas) {
    i64 i = 0
loop:
    f32x4 p = VLD [positions + i * 4]
    f32x4 d = VLD [deltas + i * 4]
    p = VADD p, d
    [positions + i * 4] = VST p
    i = ADD i, 4
    BLT i, 4096, loop
    RET
}
