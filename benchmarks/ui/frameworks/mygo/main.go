// Command mygo is MyGo's app for the comparison of benchmarks/README.md, with
// the scenes the other frameworks' apps have.
//
// It is written as 1.0 apps are: the views run once, and what a scene
// changes each frame is a signal that the elements showing it follow. A
// recorder element asks for a frame after each, as long as the run goes,
// and has the scene take its step before the next.
package main

import (
	"fmt"
	"io"
	"log"
	"math"
	"os"
	"slices"
	"strconv"
	"strings"
	"time"

	"github.com/egoist/mygo"
	s "github.com/egoist/mygo/style"
	"github.com/egoist/mygo/ui"
)

// recorder times frames and says on standard output how the run goes.
type recorder struct {
	warmup, frames int
	seen           int
	last, started  time.Time
	intervals      []time.Duration
	out            io.Writer
	// now is the clock the frames are timed by: the wall clock, but in
	// tests.
	now func() time.Time
}

func newRecorder() *recorder {
	return &recorder{warmup: env("BENCH_WARMUP", 120), frames: env("BENCH_FRAMES", 600), out: os.Stdout, now: time.Now}
}

func env(name string, fallback int) int {
	if n, err := strconv.Atoi(os.Getenv(name)); err == nil {
		return n
	}
	return fallback
}

// view makes the recorder's element, which paints nothing and counts the
// frames it is painted in: while the run wants more, it asks for the next
// and has step take the scene's step before it (Context.Post), so that
// every frame of the run shows a change.
func (r *recorder) view(step func()) {
	c := ui.Current()
	ui.Box().Style(s.Position(s.Absolute), s.Left(0), s.Top(0), s.Width(1), s.Height(1)).
		Draw(func(p *ui.Painter, _ ui.Rect) {
			if r.tick() {
				p.AnimationFrame()
				c.Post(step)
			}
		})
}

// tick counts a frame, and reports whether the run wants another.
func (r *recorder) tick() bool {
	now := r.now()
	r.seen++
	switch {
	case r.seen == r.warmup:
		fmt.Fprintln(r.out, "start")
		r.started = now
	case r.seen > r.warmup && r.seen <= r.warmup+r.frames:
		r.intervals = append(r.intervals, now.Sub(r.last))
		if len(r.intervals) == r.frames {
			slices.Sort(r.intervals)
			fmt.Fprintf(r.out, `done {"frames":%d,"wallUs":%d,"p50Us":%d,"p95Us":%d,"p99Us":%d,"maxUs":%d}`+"\n",
				r.frames, now.Sub(r.started).Microseconds(),
				r.intervals[r.frames/2].Microseconds(), r.intervals[r.frames*95/100].Microseconds(), r.intervals[r.frames*99/100].Microseconds(), r.intervals[r.frames-1].Microseconds())
		}
	}
	r.last = now
	return r.seen < r.warmup+r.frames
}

var wordList = [...]string{
	"window", "button", "layout", "render", "scroll", "update", "shadow", "cursor",
	"memory", "thread", "signal", "bitmap", "stroke", "column", "editor", "kernel",
	"packet", "vector", "syntax", "buffer", "format", "cipher", "socket", "module",
	"branch", "commit", "server", "client", "screen", "pointer", "display", "palette",
}

// words is the text of a seed, the same in every framework's app.
func words(seed, n int) string {
	x := uint32(seed)
	var b []byte
	for i := range n {
		x = x*1103515245 + 12345
		if i > 0 {
			b = append(b, ' ')
		}
		b = append(b, wordList[(x>>16)%uint32(len(wordList))]...)
	}
	return string(b)
}

func cellValue(cell, frame int) float64 {
	return float64((cell*7919+frame*31)%100000) / 100
}

func inc(n int) int { return n + 1 }
func dec(n int) int { return n - 1 }

var (
	fill   = s.Of(s.Width(s.Fill), s.Height(s.Fill))
	center = s.Of(s.Width(s.Fill), s.Height(s.Fill), s.Align(s.Center), s.Justify(s.Center), s.Gap(16))
	big    = s.Of(s.FontSize(56), s.FontWeight(s.Bold))
	row    = s.Of(s.Direction(s.Horizontal), s.Gap(8))
	square = s.Width(44)
)

// counter: the smallest app, for starting and idling.
func idleMarker() {
	ui.Box().Style(s.Position(s.Absolute), s.Left(0), s.Top(0), s.Width(1), s.Height(1)).
		Draw(func(_ *ui.Painter, _ ui.Rect) { fmt.Println("idle-frame") })
}

func counter() {
	idleMarker()
	n := ui.NewSignal(0)
	ui.Column().Style(center).Children(func() {
		ui.Textf("%d", n).Style(big)
		ui.Row().Style(row).Children(func() {
			ui.Button("−").Label("Decrement").Style(square).OnClick(func() { n.Update(dec) })
			ui.Button("Reset").OnClick(func() { n.Set(0) })
			ui.Button("+").Label("Increment").Style(square).OnClick(func() { n.Update(inc) })
		})
	})
}

var (
	listRow  = s.Of(s.Direction(s.Horizontal), s.Height(40), s.Padding(0, 12), s.Gap(12), s.Align(s.Center))
	grow     = s.Grow(1)
	itemText = s.Of(s.FontSize(13), s.NoWrap(true))
	itemSub  = s.Of(s.FontSize(11), s.TextColor(s.Palette.TextMuted), s.NoWrap(true))
	// The rows' own padding goes; the base's gap and radius stay (a row
	// holds one element and none is chosen), as a zero sets neither.
	listRows = s.Padding(0)
	bare     = s.Of(s.Width(s.Fill), s.Height(s.Fill), s.Padding(0))
)

// list: 100,000 rows of text, scrolling 8 DIPs a frame. The list makes
// only the rows in view, and as it scrolls, those that come into it.
func list(rec *recorder, scene string) func() {
	items := make([]int, 100_000)
	for i := range items {
		items[i] = i
	}
	return func() {
		var l *ui.ListElement[int, int]
		frame := ui.NewSignal(0)
		base := fill
		if scene == "largefull" {
			base = s.Of(fill, s.Dynamic(func() s.Attr {
				if frame.Get()%2 == 1 {
					return s.Background(s.RGB(0xf3, 0xf4, 0xf6))
				}
				return s.Background(s.RGB(0xff, 0xff, 0xff))
			}))
		}
		ui.Box().Style(base).Children(func() {
			l = ui.List(items, func(i int) int { return i }, func(i int, _ ui.ListRow) {
				ui.Row().Style(listRow).Children(func() {
					ui.Column().Style(grow).Children(func() {
						ui.Textf("Item %d", i).Style(itemText)
						ui.Text(words(i+1, 6)).Style(itemSub)
					})
					ui.Textf("%.2f", cellValue(i, 0)).Style(itemText)
				})
			}).RowHeight(40).RowStyle(listRows).Style(bare)
		})
		if scene == "idlelist" {
			idleMarker()
			return
		}
		rec.view(func() {
			if scene == "largefull" {
				frame.Update(inc)
			}
			l.ScrollBy(8)
		})
	}
}

var (
	cell     = s.Of(s.Width(40), s.Height(20), s.Align(s.Center), s.Justify(s.Center))
	cellText = s.Of(s.FontSize(11), s.TextColor(s.RGB(0x10, 0x10, 0x10)), s.NoWrap(true))
	cellRow  = s.Direction(s.Horizontal)
	low      = s.Of(cell, s.Background(s.RGB(0xf6, 0xc9, 0xc4)))
	mid      = s.Of(cell, s.Background(s.RGB(0xf4, 0xe8, 0xb8)))
	high     = s.Of(cell, s.Background(s.RGB(0xc6, 0xe9, 0xc8)))
)

// grid: 600 cells of a live dashboard, each changing every frame. Each
// cell's text and color follow the frame's signal: a frame runs their
// bindings, which change those two properties alone.
func grid(rec *recorder) func() {
	return func() {
		frame := ui.NewSignal(0)
		ui.Column().Style(fill).Children(func() {
			for r := range 30 {
				ui.Row().Style(cellRow).Children(func() {
					for col := range 20 {
						i := r*20 + col
						v := ui.NewMemo(func() float64 { return cellValue(i, frame.Get()) })
						ui.Box().Style(s.Dynamic(func() s.Attr { return cellStyle(v.Get()) })).Children(func() {
							ui.Textf("%.2f", v).Style(cellText)
						})
					}
				})
			}
		})
		rec.view(func() { frame.Update(inc) })
	}
}

func cellStyle(v float64) s.Attr {
	switch {
	case v < 333:
		return low
	case v < 666:
		return mid
	}
	return high
}

var (
	page      = s.Of(s.Gap(8), s.Padding(12))
	paragraph = s.FontSize(13)
)

// document: 40 paragraphs wrapping to a width that changes every frame, as
// when a window of text is resized. The column's width follows the frame;
// its paragraphs keep their shaping and break their lines anew.
func document(rec *recorder, paragraphs []string) func() {
	return func() {
		frame := ui.NewSignal(0)
		ui.ScrollView().Style(fill).Children(func() {
			ui.Column().Style(s.Dynamic(func() s.Attr {
				width := float32(math.Round(600 + 150*math.Sin(float64(frame.Get())/30)))
				return s.Of(page, s.Width(s.Length(width)))
			})).Children(func() {
				for _, p := range paragraphs {
					ui.Text(p).Style(paragraph)
				}
			})
		})
		rec.view(func() { frame.Update(inc) })
	}
}

func paragraphs() []string {
	var ps []string
	for i := range 40 {
		ps = append(ps, words(i+1, 70))
	}
	return ps
}

func treeView(rec *recorder) func() {
	items := make([]int, 10_100)
	for i := range items {
		items[i] = i
	}
	var list *ui.ListElement[int, int]
	return func() {
		ui.Box().Style(fill).Children(func() {
			list = ui.List(items, func(i int) int { return i }, func(i int, _ ui.ListRow) {
				if i%101 == 0 {
					ui.Textf("▾ folder-%d", i/101).Style(s.Of(s.FontSize(13), s.Padding(0, 8), s.Background(s.RGB(0xf3, 0xf4, 0xf6))))
				} else {
					ui.Textf("file-%d.rs", (i-1)%100).Style(s.Of(s.FontSize(13), s.Padding(0, 24)))
				}
			}).RowHeight(24).RowStyle(listRows).Style(bare)
		})
		rec.view(func() {
			list.ScrollBy(8)
		})
	}
}

func selectView(rec *recorder) func() {
	options := make([]string, 1_000)
	for i := range options {
		options[i] = fmt.Sprintf("Option %d — %s", i, words(i+1, 3))
	}
	selected := 500
	hovered := ui.NewSignal(1)
	return func() {
		ui.Column().Style(fill).Children(func() {
			ui.Text("1,000 options").Style(s.Of(s.Height(24), s.FontSize(14), s.FontWeight(s.Bold)))
			ui.List(options, func(option string) string { return option }, func(option string, row ui.ListRow) {
				look := s.Of(s.Height(28), s.Padding(0, 8), s.Align(s.Center))
				ui.Box().Style(look, s.Width(s.Fill), s.Dynamic(func() s.Attr {
					if row.Index() == selected || row.Index() == hovered.Get() {
						return s.Background(s.RGB(0xe8, 0xed, 0xf5))
					}
					return s.Background(s.RGB(0xff, 0xff, 0xff))
				})).Children(func() {
					ui.Text(option).Style(s.Of(s.FontSize(13), s.NoWrap(true)))
				})
			}).RowHeight(28).RowStyle(listRows).Style(bare)
		})
		rec.view(func() {
			hovered.Set(3 - hovered.Peek())
		})
	}
}

func textareaView(rec *recorder) func() {
	items := make([]int, 10_000)
	for i := range items {
		items[i] = i
	}
	return func() {
		frame := ui.NewSignal(0)
		ui.Column().Style(fill).Children(func() {
			ui.List(items, func(i int) int { return i }, func(i int, _ ui.ListRow) {
				line := fmt.Sprintf("Line %d: %s", i+1, words(i+1, 3))
				if i == 4 {
					ui.Text(func() string { return line + strings.Repeat("字", frame.Get()%24) }).Style(itemText)
				} else {
					ui.Text(line).Style(itemText)
				}
			}).RowHeight(20).RowStyle(listRows).Style(bare)
		})
		rec.view(func() { frame.Update(inc) })
	}
}

func arabicView(rec *recorder) func() {
	frame := ui.NewSignal(0)
	return func() {
		ui.Column().Style(s.Of(fill, s.Padding(16), s.Gap(12))).Children(func() {
			ui.Text(func() string {
				return fmt.Sprintf("النص العربي يتصل حرفًا بحرف، ويُكتب من اليمين إلى اليسار؛ الأرقام مثل 2026 والكلمات مثل CPUI تبقى من اليسار إلى اليمين. — %d", frame.Get())
			}).Style(s.FontSize(17))
			ui.Text(func() string {
				return fmt.Sprintf("שלום עולם, טקסט בעברית עם ניקוד: שָׁלוֹם, ומספרים כמו 123. تُعرض الواجهة على المعالج المركزي. — %d", frame.Get())
			}).Style(s.FontSize(17))
			ui.Text(func() string {
				return fmt.Sprintf("تتغير مساحة النص في كل إطار لقياس التشكيل والالتفاف. العربية، עברית، English, 42 options. — %d", frame.Get())
			}).Style(s.FontSize(17))
		})
		rec.view(func() { frame.Update(inc) })
	}
}

func cardsView(rec *recorder) func() {
	items := make([]int, 200)
	for i := range items {
		items[i] = i
	}
	var list *ui.ListElement[int, int]
	return func() {
		ui.Box().Style(fill).Children(func() {
			list = ui.List(items, func(i int) int { return i }, func(i int, _ ui.ListRow) {
				ui.Box().Style(s.Of(
					s.Width(s.Fill), s.Height(112), s.Gap(8), s.Padding(12), s.Background(s.RGB(0xff, 0xff, 0xff)), s.Radius(8),
				)).Children(func() {
					ui.Textf("Card %d", i+1).Style(s.FontSize(16), s.FontWeight(s.Bold))
					ui.Text("CPU composition copies existing pixels and draws only newly exposed content.").Style(s.FontSize(13))
				})
			}).RowHeight(112).RowStyle(listRows).Style(bare)
		})
		rec.view(func() {
			list.ScrollBy(7)
		})
	}
}

func form(rec *recorder, scene string) func() {
	return func() {
		frame := ui.NewSignal(0)
		ui.Column().Style(fill, s.Padding(24), s.Gap(14), s.Dynamic(func() s.Attr {
			if scene == "repaint" && frame.Get()%2 == 1 {
				return s.Background(s.RGB(0xf3, 0xf4, 0xf6))
			}
			return s.Background(s.RGB(0xff, 0xff, 0xff))
		})).Children(func() {
			ui.Text("Hello").Style(s.FontSize(20), s.FontWeight(s.Bold))
			ui.Row().Style(row).Children(func() {
				for i, label := range []string{"First", "Second"} {
					ui.Box().Style(s.Width(100), s.Height(32), s.Align(s.Center), s.Justify(s.Center), s.Radius(6), s.Dynamic(func() s.Attr {
						if scene == "hover" && frame.Get()%2 == i {
							return s.Background(s.RGB(0xc6, 0xe9, 0xc8))
						}
						return s.Background(s.RGB(0xe8, 0xe8, 0xe8))
					})).Children(func() { ui.Text(label).Style(s.FontSize(14)) })
				}
			})
			ui.Row().Style(s.Width(420), s.Height(32), s.Padding(0, 8), s.Align(s.Center), s.Background(s.RGB(0xe8, 0xed, 0xf5))).Children(func() {
				ui.Text(func() string {
					if scene == "typing" {
						return strings.Repeat("字", frame.Get()%24)
					}
					return ""
				}).Style(s.FontSize(14))
			})
		})
		rec.view(func() { frame.Update(inc) })
	}
}

func main() {
	scene := "counter"
	if len(os.Args) > 1 {
		scene = os.Args[1]
	}
	var content mygo.Content
	width, height := 800, 600
	if strings.HasPrefix(scene, "large") {
		width, height = 1600, 900
	}
	switch scene {
	case "counter":
		width, height = 360, 260
		content = ui.View(counter)
	case "list", "idlelist", "largelist", "largefull":
		content = ui.View(list(newRecorder(), scene))
	case "hover", "typing", "repaint":
		content = ui.View(form(newRecorder(), scene))
	case "grid":
		content = ui.View(grid(newRecorder()))
	case "document":
		content = ui.View(document(newRecorder(), paragraphs()))
	case "tree":
		content = ui.View(treeView(newRecorder()))
	case "select":
		content = ui.View(selectView(newRecorder()))
	case "textarea":
		content = ui.View(textareaView(newRecorder()))
	case "arabic":
		content = ui.View(arabicView(newRecorder()))
	case "cards", "largecards":
		content = ui.View(cardsView(newRecorder()))
	default:
		log.Fatalf("no scene %q", scene)
	}
	mygo.App.WhenReady(func() {
		w := mygo.NewWindow(mygo.WindowOptions{Title: "Benchmark", Width: width, Height: height, UseContentSize: true, Content: content})
		// Called once the first frame is drawn. Windows show from here too.
		w.OnReadyToShow(func() { fmt.Println("ready") })
	})
	if err := mygo.App.Run(); err != nil {
		log.Fatal(err)
	}
}
