// A non-ASCII byte requires the full UTF-8 / emoji path. ASCII keycap
// sequences also contain non-ASCII bytes, so they take that path.
pub fn control_count(string text):int {
    var count = 0
    for int i = 0; i < text.len(); i += 1 {
        var b = text[i]
        if b >= 128 { return -1 }
        if b < 32 { count += 1 }
    }
    return count
}
