// Temporary numeric state for one flex container. No UI nodes or GC references.
import allocator as ac

pub type item_t = struct {
    int main_size
    int cross_size
    int grow
    int shrink
    int minimum
    int maximum
    int baseline
    int child_index
    int line
}

pub fn reserve(int count):vec<item_t> {
    return vec<item_t>.alloc(&ac.heap, item_t{}, count)
}

pub fn grow(vec<item_t> items, int start, int end, int free) {
    if free <= 0 { return }
    var remaining = free
    for int pass = 0; pass < 6; pass += 1 {
        var weight = 0
        for int i = start; i < end; i += 1 {
            if items[i].grow > 0 && (items[i].maximum < 0 || items[i].main_size < items[i].maximum) {
                weight += items[i].grow
            }
        }
        if weight <= 0 || remaining <= 0 { break }
        var base = remaining
        for int i = start; i < end; i += 1 {
            if items[i].grow > 0 {
                var add = base * items[i].grow / weight
                var cap = add
                if items[i].maximum >= 0 {
                    cap = items[i].maximum - items[i].main_size
                    if cap < 0 { cap = 0 }
                }
                if add > cap { add = cap }
                if add > 0 {
                    items[i].main_size = items[i].main_size + add
                    remaining -= add
                }
            }
        }
    }
    for int pass = 0; pass < 4; pass += 1 {
        if remaining <= 0 { break }
        for int i = start; i < end; i += 1 {
            if remaining <= 0 { break }
            if items[i].grow > 0 && (items[i].maximum < 0 || items[i].main_size < items[i].maximum) {
                items[i].main_size = items[i].main_size + 1
                remaining -= 1
            }
        }
    }
}

pub fn shrink(vec<item_t> items, int start, int end, int overflow) {
    if overflow >= 0 { return }
    var deficit = 0 - overflow
    for int pass = 0; pass < 6; pass += 1 {
        var weight = 0
        for int i = start; i < end; i += 1 {
            if items[i].shrink > 0 && items[i].main_size > items[i].minimum {
                weight += items[i].shrink
            }
        }
        if weight <= 0 || deficit <= 0 { break }
        var base = deficit
        for int i = start; i < end; i += 1 {
            if items[i].shrink > 0 && items[i].main_size > items[i].minimum {
                var cut = base * items[i].shrink / weight
                var cap = items[i].main_size - items[i].minimum
                if cut > cap { cut = cap }
                if cut > 0 {
                    items[i].main_size = items[i].main_size - cut
                    deficit -= cut
                }
            }
        }
    }
    for int pass = 0; pass < 8; pass += 1 {
        if deficit <= 0 { break }
        for int i = start; i < end; i += 1 {
            if deficit <= 0 { break }
            if items[i].shrink > 0 && items[i].main_size > items[i].minimum {
                items[i].main_size = items[i].main_size - 1
                deficit -= 1
            }
        }
    }
}
