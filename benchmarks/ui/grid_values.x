// Each cell value is an integer number of cents. Keep formatting and the
// bucket calculation in one pass over the fixed-size output records.
pub type cell_t = struct {
    [u8; 7] text
    i32 bucket
}

pub fn fill(ptr<cell_t> cells, int count, int frame) {
    for int index = 0; index < count; index += 1 {
        var cents = (index * 7919 + frame * 31) % 100000
        var out = (cells as anyptr + (index * @sizeof(cell_t)) as anyptr) as ptr<cell_t>
        var offset = 0
        if cents >= 10000 {
            out.text[offset] = (48 + cents / 10000) as u8
            offset += 1
        }
        if cents >= 1000 {
            out.text[offset] = (48 + cents / 1000 % 10) as u8
            offset += 1
        }
        out.text[offset] = (48 + cents / 100 % 10) as u8
        out.text[offset + 1] = 46
        out.text[offset + 2] = (48 + cents / 10 % 10) as u8
        out.text[offset + 3] = (48 + cents % 10) as u8
        out.text[offset + 4] = 0
        out.bucket = 2
        if cents < 33300 {
            out.bucket = 0
        } else if cents < 66600 {
            out.bucket = 1
        }
    }
}

pub fn fill_cents(ptr<u32> values, int count, int frame) {
    for int index = 0; index < count; index += 1 {
        var value = (index * 7919 + frame * 31) % 100000
        var out = (values as anyptr + (index * @sizeof(u32)) as anyptr) as ptr<u32>
        *out = value as u32
    }
}
