# Nax weekly.2026.51 package import check

## Compiler package rules

The Nax compiler module-layout cases distinguish directory modules from
standalone file modules. A directory entry such as `core/core.n` declares
`mod core`. A file such as `core/math.n` is imported as `naxui.core.math` when
it has no `mod` declaration. Files declaring `mod core` join the `naxui.core`
directory module and are imported through `naxui.core`.

The relevant compiler cases are:

- `tests/features/cases/20260726_00_module_layout`, which exercises directory
  imports and standalone nested file modules.
- `tests/features/cases/20260103_01_selective_imports_modules`, which imports
  individual files such as `testpkg.lib.math` and `testpkg.utils.types`.

## Weekly.2026.51 reproduction

On the Apple Silicon Mac mini, a minimal local dependency named `naxui` with
`naxui.n` (`mod naxui`), `core/core.n` (`mod core`), and standalone
`core/math.n` built and ran successfully. The application imported both
`naxui.core` and `naxui.core.math`, producing `42 6`.

A fresh counter project generated with the NaxUI CLI resolved the local
dependency symlink to the NaxUI checkout root. Copying `core/core.n` and
`native/native.n` directly into that root reproduced the diagnostic
`naxui@0.2.6/core.n:1:1: 'mod core' does not match package name 'naxui'`.
Removing those two misplaced copies restored module discovery. When copying
individual files from the checkout root, `rsync -aR` preserves their parent
directories.

## Conclusion

The lowercase package name worked with both import forms. The integration
build also needed the accessibility serializer and the macOS transform
functions restored after merging. With the source hierarchy and those APIs in
place, both the generated counter and the NaxUI benchmark linked as arm64
executables on weekly.2026.51.
