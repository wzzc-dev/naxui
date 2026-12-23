# Changelog

NaxUI follows the version in `package.toml`. Entries are written for users
upgrading between tags; pre-1.0 releases may still make source-breaking
changes.

## Unreleased

- Enforced bounded Web session idle/absolute TTLs and global/per-user caps,
  reserved the single-dash anonymous sentinel from usernames, preferred
  anonymous eviction, and rejected session creation with 503 instead of
  evicting authenticated sessions.
- Added bounded rich clipboard transactions for UTF-8 text and HTML across
  Linux, macOS and Windows, with deterministic HTML-to-text fallback and
  strict transaction/snapshot validation.
- Native frame pacing now scales the active event/present delay to the key
  window monitor refresh rate (16 ms for unknown or 60 Hz panels, down to an
  8 ms floor on high-refresh panels), with a `NAXUI_FRAME_INTERVAL_MS` override
  and `native.frame_stats()` diagnostics.
- Expanded the restricted SVG parser with relative path commands, arcs,
  ellipses and rounded rectangles, and added deterministic rasterization of
  canonical SVG command streams in the soft backend.
- File-backed SVG nodes now refresh during asset polling with pre/post stat and
  byte-count checks, dev/ino/size/mtime fingerprints, native C-side asset
  tracking with view reevaluation, recursive retained-ancestor invalidation
  and paint-body hashes. Invalid or missing files preserve the initial 3/2
  aspect ratio; refresh does not advance the image asset epoch.
- Added a `soft_svg_probe` GUI lifecycle check proving file-backed SVG
  polling reevaluation on Linux GTK3 GL and X11 Cairo: an atomic SVG
  replacement produces one localized damage frame (`last_area=30996`) with
  damage-outside and fresh-snapshot parity, without a full-frame re-upload.
- Added an opt-in Linux soft-CPU runtime for GTK3+GtkGLArea and X11 Cairo, with
  retained damage transport/present, grayscale-AA shapes, platform-rasterized
  text parity and localized retained text/foreground damage.
- Added native levelled diagnostics and crash reports, a deterministic
  parser/image fuzz corpus, and Linux ASan/UBSan CI.
- Added runtime verification for Linux window state, position, borderless
  mode and backend identity instead of reporting configured values.
- Preserved code and link runs in rich-editor `rte2` serialization, with
  legacy `rte1` decoding and strict hex validation.
- Added pointer down/up/cancel capture, wheel and focus/blur dispatch across
  core, native and Web, with browser press-target fallback.
- Added 20k-node layout/paint cache regressions, enlarged the paint cache to
  128 slots and added subtree/style/theme/signal invalidation and eviction
  coverage.
- Added value-semantic animation timeline controls: delay, finite repeat,
  normal/reverse/alternate direction, pause/resume, cancel and reduced-motion
  final values, with matching Web CSS serialization.
- `naxui-cli agent test` now aggregates every discovered test file through
  the JSON test summary instead of reporting only the last file.
- `naxui-cli test --json` now includes `schemaVersion` and a summary in
  `--list` mode.
- Version-tag releases now publish verified artifacts to GitHub Releases;
  manual dispatches continue to upload only Actions artifacts.
- Unified the Windows toolchain cache key with all five pinned downstream
  patches (float keys, int64 folding, atomic rename/replace, arena cross-region
  and compiler liveness).

## 0.2.6

- Portable backend scaffold and native packaging.

## 0.2.5

- Pango text metrics and cached GL string textures.

## 0.2.4

- GTK3 + GtkGLArea window backend with Wayland support.
