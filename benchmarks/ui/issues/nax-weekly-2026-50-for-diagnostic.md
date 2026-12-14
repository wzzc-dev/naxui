# weekly.2026.50 reports “for stmt exception” for a single-line loop

On macOS arm64, reducing a binding test to the following program reproduced a compiler diagnostic that points at `in` without explaining which part of the loop it rejected.

```nax
fn main() {
    var numbers = [1, 2]
    for item in numbers { println(item) }
}
```

Save the program as `single_line.n` and run `nax build -o single_line single_line.n`. On the M4 Mac mini, Nax weekly.2026.50 (release build 2026-12-08) exited with status 1.

```text
compiler-repro/single_line.n:3:12: for stmt exception
```

Moving the same body onto its own line builds successfully and prints `1` and `2`.

```nax
    for item in numbers {
        println(item)
    }
```

The reproduction uses only a local integer array. If a newline is required by the grammar, the diagnostic should identify the required newline and its location. The NaxUI test uses the multiline form.
