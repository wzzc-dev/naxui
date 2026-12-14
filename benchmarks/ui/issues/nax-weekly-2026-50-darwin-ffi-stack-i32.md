# Darwin arm64 FFI misplaces i32 arguments passed on the stack

On an M4 Mac mini running macOS 26.5.2, Nax `weekly.2026.50` (release build
2026-12-08) passes incorrect values to a C function with 11 `int32_t` arguments.
The first eight arguments use registers. The C control caller receives all
three stack arguments in order.

Save this as `stack_arguments.c`.

```c
#include <stdint.h>
#include <stdio.h>

void print_stack_arguments(int32_t a, int32_t b, int32_t c, int32_t d,
                           int32_t e, int32_t f, int32_t g, int32_t h,
                           int32_t ninth, int32_t tenth, int32_t eleventh) {
    printf("stack=%d,%d,%d\n", ninth, tenth, eleventh);
}

#ifdef C_CONTROL
int main(void) {
    print_stack_arguments(1, 2, 3, 4, 5, 6, 7, 8, 90, 100, 110);
}
#endif
```

Save this as `stack_arguments.n`.

```nax
#linkid print_stack_arguments
fn emit(i32 a, i32 b, i32 c, i32 d, i32 e, i32 f, i32 g, i32 h,
        i32 ninth, i32 tenth, i32 eleventh)

fn main() {
    emit(1, 2, 3, 4, 5, 6, 7, 8, 90, 100, 110)
}
```

```sh
xcrun clang -O2 -c stack_arguments.c -o stack_arguments.o
xcrun clang -DC_CONTROL stack_arguments.c -o c-control
nax build --target darwin_arm64 --ldflags "$PWD/stack_arguments.o" \
    -o nax-caller stack_arguments.n
./c-control
./nax-caller
```

Both callers should print `stack=90,100,110` on this target. The Nax caller
printed `stack=90,1,100`.

NaxUI passes its paragraph paint parameters by pointer to a record of `i32`
fields. The same window workload then matches the reference pixels.
