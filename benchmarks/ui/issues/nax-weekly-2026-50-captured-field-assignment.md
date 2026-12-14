# weekly.2026.50 aborts on field assignment from a captured local

On an M4 Mac mini with macOS 26.5.2, Nax `weekly.2026.50` (release build 2026-12-08) aborts while compiling the following standalone program.

```nax
type item_t = struct { int value }

fn main() {
    var index = 1
    var item = item_t{}
    item.value = index
    var callback = fn() { println(index) }
    callback()
    println(item.value)
}
```

`nax build -o captured captured.n` exits with status 134.

```text
Assertion failed: (target == NULL), function linear_ident, file linear.c, line 1116.
```

The program should compile and print `1` twice. It builds and prints both lines when the closure captures a parameter of a separate function. NaxUI uses that form for the click callbacks in numeric cells.

```nax
fn printer(int index):fn():void {
    return fn() { println(index) }
}
```

Replace the anonymous function in `main` with `var callback = printer(index)` to verify the workaround.
