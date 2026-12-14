import libc

// Signed 64-bit integer, optional decimal point and trailing NUL. The
// returned pointer remains valid until the caller reuses or drops the buffer.
pub type buffer_t = struct {
    [u8;22] bytes
}

fn precision(int places):int {
    if places < 0 { places = 0 }
    if places > 18 { places = 18 }
    return places
}

// A pair at a time for the common integer and hundredths paths.
const PAIRS = '00010203040506070809101112131415161718192021222324252627282930313233343536373839404142434445464748495051525354555657585960616263646566676869707172737475767778798081828384858687888990919293949596979899'

fn write_digits<T>(ptr<T> buffer, int position, int value, int places, bool negative):int {
    var has_point = places > 0
    // Work in the negative range so INT64_MIN never needs negating.
    var remaining = value
    if remaining > 0 { remaining = 0 - remaining }
    if has_point {
        // Split before writing. A sub-unit value such as -1 at two places has
        // no integer part, and the old digit-at-a-time loop lost its -1
        // remainder, truncating -0.01 to "-0.00" (or worse after modulo).
        var divisor = 1
        var i = 0
        for i < places {
            divisor *= 10
            i += 1
        }
        var whole = remaining / divisor
        var fraction = remaining - whole * divisor
        var p = places
        for p >= 2 {
            var high = fraction / 100
            var pair = (high * 100 - fraction) * 2
            position -= 2
            buffer.bytes[position] = PAIRS[pair]
            buffer.bytes[position + 1] = PAIRS[pair + 1]
            fraction = high
            p -= 2
        }
        if p == 1 {
            position -= 1
            buffer.bytes[position] = (48 - fraction % 10) as u8
        }
        position -= 1
        buffer.bytes[position] = 46
        remaining = whole
    }
    for remaining <= -100 {
        var high = remaining / 100
        var pair = (high * 100 - remaining) * 2
        position -= 2
        buffer.bytes[position] = PAIRS[pair]
        buffer.bytes[position + 1] = PAIRS[pair + 1]
        remaining = high
    }
    if remaining <= -10 {
        position -= 2
        buffer.bytes[position] = PAIRS[0 - remaining * 2]
        buffer.bytes[position + 1] = PAIRS[1 - remaining * 2]
    } else {
        position -= 1
        buffer.bytes[position] = (48 - remaining) as u8
    }
    if negative {
        position -= 1
        buffer.bytes[position] = 45
    }
    return position
}

pub fn write_fixed(ptr<buffer_t> buffer, int value, int places):anyptr {
    buffer.bytes[21] = 0
    var position = write_digits<buffer_t>(buffer, 21, value, precision(places), value < 0)
    return &buffer.bytes[position] as anyptr
}

// Sign, 309 integer digits (DBL_MAX), point, 18 fractional digits and NUL.
pub const FLOAT_END = 329
pub type float_buffer_t = struct {
    [u8;330] bytes
}

// The uncommon large-magnitude / high-precision path works in base 10^9.
// 37 limbs hold all 327 digits. Each multiply or division uses at most
// 29 additional bits, so intermediates fit in a signed 64-bit word.
const BASE = 1000000000
type decimal_t = struct {
    [int;37] limbs
    int count
}

fn multiply(ptr<decimal_t> d, int factor) {
    var carry = 0
    for int i = 0; i < d.count; i += 1 {
        var product = d.limbs[i] * factor + carry
        d.limbs[i] = product % BASE
        carry = product / BASE
    }
    if carry > 0 {
        d.limbs[d.count] = carry
        d.count += 1
    }
}

fn divide_rounded(ptr<decimal_t> d, int bits) {
    var sticky = false
    for bits > 0 {
        var step = bits
        if step > 29 { step = 29 }
        var divisor = 1 << step
        var remainder = 0
        for int i = d.count - 1; i >= 0; i -= 1 {
            var part = remainder * BASE + d.limbs[i]
            d.limbs[i] = part / divisor
            remainder = part % divisor
        }
        for d.count > 1 && d.limbs[d.count - 1] == 0 {
            d.count -= 1
        }
        bits -= step
        if bits > 0 {
            sticky = sticky || remainder != 0
        } else if remainder * 2 > divisor ||
                  (remainder * 2 == divisor && (sticky || d.limbs[0] % 2 != 0)) {
            var i = 0
            for d.limbs[i] == BASE - 1 {
                d.limbs[i] = 0
                i += 1
            }
            if i == d.count { d.count += 1 }
            d.limbs[i] += 1
        }
    }
}

fn write_wide(ptr<float_buffer_t> buffer, int mantissa, int shift, int places, bool negative):int {
    var d = decimal_t{count: 2}
    d.limbs[0] = mantissa % BASE
    d.limbs[1] = mantissa / BASE
    var factor = 1
    for int i = 0; i < places; i += 1 {
        factor *= 5
        if factor == 1953125 { // 5^9
            multiply(&d, factor)
            factor = 1
        }
    }
    if factor > 1 { multiply(&d, factor) }
    for shift > 0 {
        var step = shift
        if step > 29 { step = 29 }
        multiply(&d, 1 << step)
        shift -= step
    }
    if shift < 0 { divide_rounded(&d, 0 - shift) }
    var position = FLOAT_END
    buffer.bytes[position] = 0
    var digits = 0
    for int i = 0; i < d.count; i += 1 {
        var part = d.limbs[i]
        var minimum = (i + 1) * 9
        if i == d.count - 1 { minimum = places + 1 }
        for part != 0 || digits < minimum {
            if places > 0 && digits == places {
                position -= 1
                buffer.bytes[position] = 46
            }
            position -= 1
            buffer.bytes[position] = (48 + part % 10) as u8
            part = part / 10
            digits += 1
        }
    }
    if negative {
        position -= 1
        buffer.bytes[position] = 45
    }
    return position
}

// Return the first byte of the NUL-terminated suffix as an offset. Work
// from the original binary64 significand to avoid rounding twice at 0.5.
pub fn write_float(ptr<float_buffer_t> buffer, f64 value, int places):int {
    places = precision(places)
    var bits = *(&value as anyptr as ptr<int>)
    var negative = bits < 0
    var exponent = (bits >> 52) & 2047
    var fraction = bits & 0xfffffffffffff
    if exponent == 2047 {
        var label = 'inf'
        if negative { label = '-inf' }
        if fraction != 0 { label = 'nan' }
        var start = FLOAT_END - label.len()
        libc.memmove(&buffer.bytes[start] as anyptr, label.ref(), (label.len() + 1) as u64)
        return start
    }
    // value * 10^p = significand * 5^p * 2^(exponent - 1023 - 52 + p).
    // Even at 18 places the product has at most 95 bits. This also covers
    // zero and subnormals, including negative values which round to -0.
    var shift = exponent - 1075 + places
    var mantissa = fraction + 0x10000000000000
    if shift > -96 && (places > 4 || shift > 0) {
        return write_wide(buffer, mantissa, shift, places, negative)
    }
    // 53 bits times 5^4 still fits in int. A right shift of 64 or more
    // leaves less than half a unit at the requested precision.
    var scaled = 0
    if shift > -64 {
        [int;5] powers = [1, 5, 25, 125, 625]
        mantissa *= powers[places]
        var right = 0 - shift
        scaled = mantissa >> right
        if right > 0 {
            var remainder = mantissa - (scaled << right)
            var half = 1 << (right - 1)
            if remainder > half || (remainder == half && scaled % 2 != 0) {
                scaled += 1
            }
        }
    }
    buffer.bytes[FLOAT_END] = 0
    return write_digits<float_buffer_t>(buffer, FLOAT_END, scaled, places, negative)
}
