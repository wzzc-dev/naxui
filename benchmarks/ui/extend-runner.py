#!/usr/bin/env python3
"""Add the four-way unified UI suite to the pinned MyGo process runner."""

from pathlib import Path
import sys


upstream = Path(sys.argv[1]) / "benchmarks/run"
destination = upstream.with_name("naxui-run")
source = (upstream / "main.go").read_text()

replacements = [
    (
        'var frameworks = []string{"mygo", "gpui", "nsh", "zgui", "rune"}',
        'var frameworks = []string{"mygo", "gpui", "naxui", "cpui"}',
    ),
    (
        'var animated = []string{"list", "grid", "document"}',
        'var animated = []string{"list", "grid", "document", "tree", "select", "textarea", "arabic", "cards", "hover", "typing", "repaint", "largelist", "largefull", "largecards"}',
    ),
    (
        '''		cmd = exec.Command("go", "build", "-trimpath", "-tags", "mygo_noinspector",
			"-ldflags", "-s -w -X github.com/egoist/mygo.production=1", "-o", path, "./benchmarks/mygo")
		cmd.Dir = root''',
        '''		app := os.Getenv("NAXUI_BENCH_MYGO_APP")
		if app == "" {
			return "", errors.New("NAXUI_BENCH_MYGO_APP is required for the unified MyGo app")
		}
		cmd = exec.Command("go", "build", "-trimpath", "-tags", "mygo_noinspector",
			"-ldflags", "-s -w -X github.com/egoist/mygo.production=1", "-o", path, app)
		cmd.Dir = root''',
    ),
    (
        '''\t} else {
\t\tcmd = exec.Command("cargo", "build", "--release", "--locked")
\t\tcmd.Dir = filepath.Join(root, "benchmarks", f)
\t}''',
        '''\t} else if f == "gpui" || f == "cpui" {
\t\targs := []string{"build", "--release", "--locked"}
\t\tif f == "gpui" && os.Getenv("NAXUI_BENCH_GPUI_SHADERS") == "runtime" {
\t\t\targs = append(args, "--features", "gpui/runtime_shaders")
\t\t}
\t\tcmd = exec.Command("cargo", args...)
\t\tcmd.Dir = filepath.Join(os.Getenv("NAXUI_BENCH_FRAMEWORKS"), f)
\t} else if f == "naxui" {
\t\tbuildScript := os.Getenv("NAXUI_BENCH_BUILD")
\t\tif buildScript == "" {
\t\t\treturn "", errors.New("NAXUI_BENCH_BUILD is required for the naxui benchmark")
\t\t}
\t\tcmd = exec.Command(buildScript, path, os.Getenv("NAXUI_BENCH_NATIVE_SOURCE"))
\t\tcmd.Dir = os.Getenv("NAXUI_ROOT")
\t}''',
    ),
    (
        '''\tif err := cmd.Run(); err != nil {
\t\treturn "", err
\t}
\tif f != "mygo" {''',
        '''\tif err := cmd.Run(); err != nil {
\t\treturn "", err
\t}
\tif f == "naxui" {
\t\treturn path, nil
\t}
\tif f != "mygo" {''',
    ),
    (
        '''\t\tdir := filepath.Join(root, "benchmarks", f, "target", "release", "bench-"+f+ext)''',
        '''\t\tdir := filepath.Join(cmd.Dir, "target", "release", "bench-"+f+ext)''',
    ),
    (
        '''\tif rv := strings.Fields(output(root, "rustc", "--version")); len(rv) >= 2 {
\t\tv["rustc"] = rv[1]
\t}''',
        '''\tif rv := strings.Fields(output(root, "rustc", "--version")); len(rv) >= 2 {
\t\tv["rustc"] = rv[1]
\t}
\tif value := os.Getenv("NAXUI_BENCH_VERSION"); value != "" {
\t\tv["naxui"] = value
\t}
\tif value := os.Getenv("NAXUI_BENCH_MYGO_COMMIT"); value != "" {
\t\tv["mygoCommit"] = value
\t}
\tif value := os.Getenv("NAXUI_BENCH_CPUI_COMMIT"); value != "" {
\t\tv["cpuiCommit"] = value
\t}''',
    ),
    (
        '''\tres := &Results{
\t\tDate:       time.Now().UTC().Format(time.RFC3339),
\t\tCommit:     output(root, "git", "rev-parse", "HEAD"),''',
        '''\tbenchmarkCommit := output(root, "git", "rev-parse", "HEAD")
\tif benchmarkCommit == "" {
\t\tbenchmarkCommit = os.Getenv("NAXUI_BENCH_MYGO_COMMIT")
\t}
\tres := &Results{
\t\tDate:       time.Now().UTC().Format(time.RFC3339),
\t\tCommit:     benchmarkCommit,''',
    ),
    (
        '''\tFrames     int               `json:"frames"`
\tFrameworks''',
        '''\tFrames     int               `json:"frames"`
\tWarmup     int               `json:"warmup"`
\tIdle       string            `json:"idle"`
\tFrameworks''',
    ),
    (
        '''\t\tFrames:     *frames,
\t\tFrameworks:''',
        '''\t\tFrames:     *frames,
\t\tWarmup:     *warmup,
\t\tIdle:       idle.String(),
\t\tFrameworks:''',
    ),
    (
        '''\tlog.SetPrefix("run: ")

\tselected''',
        '''\tlog.SetPrefix("run: ")
\tif *runs < 1 || *frames < 1 || *warmup < 1 || *idle <= 0 {
\t\tlog.Fatal("runs, frames, warmup and idle must be positive")
\t}
\tif *sceneFilter != "" && *sceneFilter != "counter" && *sceneFilter != "idlelist" && !slices.Contains(animated, *sceneFilter) {
\t\tlog.Fatalf("unknown scene %q", *sceneFilter)
\t}

\tselected''',
    ),
    (
        '''\tflag.Parse()
\tlog.SetFlags''',
        '''\tsceneFilter := flag.String("scene", "", "run only one unified benchmark scene")
\tbuildDir := flag.String("build-dir", "", "build apps into this directory and exit")
\tflag.Parse()
\tlog.SetFlags''',
    ),
    (
        '''\tbin, err := os.MkdirTemp("", "mygo-comparison-*")
\tif err != nil {
\t\tlog.Fatal(err)
\t}
\tdefer os.RemoveAll(bin)''',
        '''\tvar bin string
\tif *buildDir == "" {
\t\tbin, err = os.MkdirTemp("", "mygo-comparison-*")
\t\tif err != nil {
\t\t\tlog.Fatal(err)
\t\t}
\t\tdefer os.RemoveAll(bin)
\t} else {
\t\tbin = *buildDir
\t\tif !filepath.IsAbs(bin) {
\t\t\tbin = filepath.Join(os.Getenv("NAXUI_BENCH_START_DIR"), bin)
\t\t}
\t\tif err := os.MkdirAll(bin, 0o755); err != nil {
\t\t\tlog.Fatal(err)
\t\t}
\t}''',
    ),
    (
        '''\t// The system checks a program the first time it starts''',
        '''\tif *buildDir != "" {
\t\tlog.Printf("built UI benchmark apps in %s", bin)
\t\treturn
\t}

\t// Calibrate before any app starts, outside the idle and animation windows.
\tif runtime.GOOS == "darwin" {
\t\tif _, err := usageOf(os.Getpid()); err != nil {
\t\t\tlog.Fatal(err)
\t\t}
\t}

\t// The system checks a program the first time it starts''',
    ),
    (
        '"strings"',
        '"strings"\n\t"sync/atomic"',
    ),
    (
        'root, err := moduleRoot()',
        '''if len(selected) == 0 {
        log.Fatal("select at least one framework")
    }
    for i, f := range selected {
        if !slices.Contains(frameworks, f) || slices.Contains(selected[:i], f) {
            log.Fatalf("unknown or duplicate framework %q", f)
        }
    }
    root, err := moduleRoot()''',
    ),
    (
        '''for _, f := range selected {
            m, err := runCounter(paths[f], *idle)
            if err != nil {
                log.Fatalf("%s counter: %v", f, err)
            }
            log.Printf("round %d %s counter: %v", round+1, f, m)
            add(f, "counter", m)
        }'''.replace("    ", "\t"),
        '''for _, scene := range []string{"counter", "idlelist"} {
            if *sceneFilter != "" && *sceneFilter != scene { continue }
            for _, f := range selected {
                m, err := runCounter(paths[f], scene, *idle)
                if err != nil { log.Fatalf("%s %s: %v", f, scene, err) }
                log.Printf("round %d %s %s: %v", round+1, f, scene, m)
                add(f, scene, m)
            }
        }''',
    ),
    ('func runCounter(path string,', 'func runCounter(path, scene string,'),
    ('start(path, "counter")', 'start(path, scene)'),
    ('lines chan string', 'lines chan string\n    idleFrames atomic.Uint64'),
    ('p.lines <- s.Text()', '''if s.Text() == "idle-frame" {
                p.idleFrames.Add(1)
                continue
            }
            p.lines <- s.Text()'''),
    (
        'time.Sleep(idle)\n\tbefore, err := usageOf(p.cmd.Process.Pid)',
        '''settle := min(idle, 2*time.Second)
    time.Sleep(settle)
    startupUsage, err := usageOf(p.cmd.Process.Pid)
    if err != nil { return nil, err }
    time.Sleep(idle - settle)
    idleFrames := p.idleFrames.Load()
    before, err := usageOf(p.cmd.Process.Pid)''',
    ),
    ('"idleMemory":', '"startupPeakMemory": float64(startupUsage.peak),\n        "idleFrames": float64(p.idleFrames.Load()-idleFrames),\n        "idleMemory":'),
    ('P99Us  float64', 'P95Us  float64 `json:"p95Us"`\n        P99Us  float64'),
    ('"p99Ms":', '"p95Ms": done.P95Us / 1e3,\n        "p99Ms":'),
    (
        '''\t\tfor _, scene := range animated {
\t\t\tfor _, f''',
        '''\t\tfor _, scene := range animated {
\t\t\tif *sceneFilter != "" && *sceneFilter != scene {
\t\t\t\tcontinue
\t\t\t}
\t\t\tfor _, f''',
    ),
    (
        'guard := time.After(3 * time.Minute)',
        'guard := time.After(12 * time.Minute)',
    ),
    (
        '''\t} else if err := os.WriteFile(*out, append(b, '\\n'), 0o644); err != nil {
\t\tlog.Fatal(err)
\t}''',
        '''\t} else if err := os.WriteFile(*out, append(b, '\\n'), 0o644); err != nil {
\t\tlog.Fatal(err)
\t} else {
\t\tlog.Printf("saved UI benchmark results to %s", *out)
\t}''',
    ),
    (
        '''\tcrates := map[string]string{"gpui": "gpui",''',
        '''\tv["gpuiShaders"] = os.Getenv("NAXUI_BENCH_GPUI_SHADERS")
\tcrates := map[string]string{"gpui": "gpui", "cpui": "cpui",''',
    ),
    (
        '''\t\tb, err := os.ReadFile(filepath.Join(root, "benchmarks", f, "Cargo.lock"))''',
        '''\t\tb, err := os.ReadFile(filepath.Join(os.Getenv("NAXUI_BENCH_FRAMEWORKS"), f, "Cargo.lock"))''',
    ),
]

for old, new in replacements:
    if source.count(old) != 1:
        raise SystemExit(f"pinned MyGo runner no longer matches the NaxUI extension near {old[:60]!r}")
    source = source.replace(old, new, 1)

destination.mkdir(exist_ok=True)
(destination / "main.go").write_text(source)
for platform in upstream.glob("usage_*.go"):
    (destination / platform.name).write_bytes(platform.read_bytes())
