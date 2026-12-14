//! GPUI's app for the comparison of benchmarks/README.md, with the scenes the
//! other frameworks' apps have.

#[path = "../../common.rs"]
mod common;

use common::{Recorder, cell_color, cell_value, document_width, words};
use gpui::{
    App, Application, Bounds, Context, Menu, MenuItem, Rgba, SharedString, TitlebarOptions,
    UniformListScrollHandle, Window, WindowBounds, WindowOptions, actions, div, point, prelude::*,
    px, rgb, size, uniform_list,
};
use std::sync::Arc;

actions!(benchmark, [Quit]);

fn color(c: (u8, u8, u8)) -> Rgba {
    rgb((c.0 as u32) << 16 | (c.1 as u32) << 8 | c.2 as u32)
}

struct Counter {
    n: i32,
    frames: usize,
}

fn button(id: &'static str, label: &'static str) -> gpui::Stateful<gpui::Div> {
    div()
        .id(id)
        .px_3()
        .py_1()
        .rounded_md()
        .bg(rgb(0xe8e8e8))
        .text_size(px(13.0))
        .child(label)
}

impl Render for Counter {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        println!("idle-frame");
        self.frames += 1;
        if self.frames == 1 {
            window.on_next_frame(|_, _| println!("ready"));
        }
        div()
            .size_full()
            .flex()
            .flex_col()
            .items_center()
            .justify_center()
            .gap_4()
            .bg(rgb(0xffffff))
            .text_color(rgb(0x000000))
            .child(
                div()
                    .text_size(px(56.0))
                    .font_weight(gpui::FontWeight::BOLD)
                    .child(self.n.to_string()),
            )
            .child(
                div()
                    .flex()
                    .gap_2()
                    .child(
                        button("decrement", "−").on_click(cx.listener(|s, _, _, cx| {
                            s.n -= 1;
                            cx.notify();
                        })),
                    )
                    .child(
                        button("reset", "Reset").on_click(cx.listener(|s, _, _, cx| {
                            s.n = 0;
                            cx.notify();
                        })),
                    )
                    .child(
                        button("increment", "+").on_click(cx.listener(|s, _, _, cx| {
                            s.n += 1;
                            cx.notify();
                        })),
                    ),
            )
    }
}

struct List {
    rec: Recorder,
    scroll: UniformListScrollHandle,
    scene: String,
}

impl Render for List {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let y = self.rec.frame_index() as f32 * 8.0;
        let background = if self.scene == "largefull" && self.rec.frame_index() % 2 == 1 {
            0xf3f4f6
        } else {
            0xffffff
        };
        self.scroll
            .0
            .borrow()
            .base_handle
            .set_offset(point(px(0.0), px(-y)));
        let root = div()
            .size_full()
            .bg(rgb(background))
            .text_color(rgb(0x000000))
            .child(
                uniform_list(
                    "rows",
                    100_000,
                    cx.processor(|_this, range: std::ops::Range<usize>, _, _| {
                        range
                            .map(|i| {
                                div()
                                    .id(i)
                                    .w_full()
                                    .h(px(40.0))
                                    .px_3()
                                    .gap_3()
                                    .flex()
                                    .items_center()
                                    .child(
                                        div()
                                            .flex_1()
                                            .flex()
                                            .flex_col()
                                            .child(
                                                div()
                                                    .text_size(px(13.0))
                                                    .whitespace_nowrap()
                                                    .child(format!("Item {i}")),
                                            )
                                            .child(
                                                div()
                                                    .text_size(px(11.0))
                                                    .text_color(rgb(0x707070))
                                                    .whitespace_nowrap()
                                                    .child(words(i + 1, 6)),
                                            ),
                                    )
                                    .child(
                                        div()
                                            .text_size(px(13.0))
                                            .whitespace_nowrap()
                                            .child(format!("{:.2}", cell_value(i, 0))),
                                    )
                            })
                            .collect::<Vec<_>>()
                    }),
                )
                .size_full()
                .track_scroll(self.scroll.clone()),
            );
        if self.scene == "idlelist" {
            println!("idle-frame");
            window.on_next_frame(|_, _| println!("ready"));
        } else if self.rec.tick() {
            window.request_animation_frame();
        }
        root
    }
}

struct Grid {
    rec: Recorder,
}

impl Render for Grid {
    fn render(&mut self, window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        let frame = self.rec.frame_index();
        let rows = (0..30).map(move |row| {
            let cells = (0..20).map(move |col| {
                let v = cell_value(row * 20 + col, frame);
                div()
                    .w(px(40.0))
                    .h(px(20.0))
                    .flex()
                    .items_center()
                    .justify_center()
                    .bg(color(cell_color(v)))
                    .text_size(px(11.0))
                    .text_color(rgb(0x101010))
                    .whitespace_nowrap()
                    .child(format!("{v:.2}"))
            });
            div().flex().children(cells)
        });
        let root = div()
            .size_full()
            .flex()
            .flex_col()
            .bg(rgb(0xffffff))
            .children(rows);
        if self.rec.tick() {
            window.request_animation_frame();
        }
        root
    }
}

struct Document {
    rec: Recorder,
    paragraphs: Vec<SharedString>,
}

impl Render for Document {
    fn render(&mut self, window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        let width = document_width(self.rec.frame_index());
        let root = div()
            .id("document")
            .size_full()
            .overflow_y_scroll()
            .bg(rgb(0xffffff))
            .text_color(rgb(0x000000))
            .child(
                div()
                    .w(px(width))
                    .p_3()
                    .flex()
                    .flex_col()
                    .gap_2()
                    .text_size(px(13.0))
                    .children(self.paragraphs.iter().map(|p| div().child(p.clone()))),
            );
        if self.rec.tick() {
            window.request_animation_frame();
        }
        root
    }
}

#[derive(Clone, Copy)]
enum CommonListKind {
    Tree,
    Select,
    Textarea,
    Cards,
}

struct CommonList {
    rec: Recorder,
    scroll: UniformListScrollHandle,
    kind: CommonListKind,
    options: Arc<Vec<String>>,
}

impl Render for CommonList {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let frame = self.rec.frame_index();
        let offset = frame as f32
            * match self.kind {
                CommonListKind::Tree => 8.0,
                CommonListKind::Cards => 7.0,
                CommonListKind::Select | CommonListKind::Textarea => 0.0,
            };
        self.scroll
            .0
            .borrow()
            .base_handle
            .set_offset(point(px(0.0), px(-offset)));

        let kind = self.kind;
        let options = self.options.clone();
        let (count, row_height) = match kind {
            CommonListKind::Tree => (10_100, 24.0),
            CommonListKind::Select => (1_000, 28.0),
            CommonListKind::Textarea => (10_000, 20.0),
            CommonListKind::Cards => (200, 112.0),
        };
        let list = uniform_list(
            "rows",
            count,
            cx.processor(move |_this, range: std::ops::Range<usize>, _, _| {
                range
                    .map(|index| match kind {
                        CommonListKind::Tree => {
                            let (label, indent, background) = if index % 101 == 0 {
                                (format!("▾ folder-{}", index / 101), 8.0, rgb(0xf3f4f6))
                            } else {
                                (format!("file-{}.rs", (index - 1) % 100), 24.0, rgb(0xffffff))
                            };
                            div()
                                .id(index)
                                .w_full()
                                .h(px(row_height))
                                .pl(px(indent))
                                .flex()
                                .items_center()
                                .bg(background)
                                .text_size(px(13.0))
                                .child(label)
                        }
                        CommonListKind::Select => {
                            let background = if index == 500 || index == 1 + frame % 2 {
                                rgb(0xe8edf5)
                            } else {
                                rgb(0xffffff)
                            };
                            div()
                                .id(index)
                                .w_full()
                                .h(px(row_height))
                                .px_2()
                                .flex()
                                .items_center()
                                .bg(background)
                                .text_size(px(13.0))
                                .whitespace_nowrap()
                                .child(options[index].clone())
                        }
                        CommonListKind::Textarea => {
                            let mut label = format!("Line {}: {}", index + 1, words(index + 1, 3));
                            if index == 4 {
                                label.push_str(&"字".repeat(frame % 24));
                            }
                            div()
                                .id(index)
                                .w_full()
                                .h(px(row_height))
                                .text_size(px(13.0))
                                .whitespace_nowrap()
                                .child(label)
                        }
                        CommonListKind::Cards => div()
                            .id(index)
                            .w_full()
                            .h(px(row_height))
                            .p_3()
                            .rounded_lg()
                            .bg(rgb(0xffffff))
                            .flex()
                            .flex_col()
                            .gap_2()
                            .child(div().text_size(px(16.0)).font_weight(gpui::FontWeight::BOLD).child(format!("Card {}", index + 1)))
                            .child(div().text_size(px(13.0)).child("CPU composition copies existing pixels and draws only newly exposed content.")),
                    })
                    .collect::<Vec<_>>()
            }),
        )
        .size_full()
        .track_scroll(self.scroll.clone());

        let root = match kind {
            CommonListKind::Select => div()
                .size_full()
                .bg(rgb(0xffffff))
                .text_color(rgb(0x000000))
                .flex()
                .flex_col()
                .child(
                    div()
                        .h(px(24.0))
                        .text_size(px(14.0))
                        .font_weight(gpui::FontWeight::BOLD)
                        .child("1,000 options"),
                )
                .child(list),
            _ => div()
                .size_full()
                .bg(rgb(0xffffff))
                .text_color(rgb(0x000000))
                .child(list),
        };
        if self.rec.tick() {
            window.request_animation_frame();
        }
        root
    }
}

struct Arabic {
    rec: Recorder,
}

impl Render for Arabic {
    fn render(&mut self, window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        let suffix = format!(" — {}", self.rec.frame_index());
        let root = div()
            .size_full()
            .p_4()
            .flex()
            .flex_col()
            .gap_3()
            .bg(rgb(0xffffff))
            .text_color(rgb(0x000000))
            .text_size(px(17.0))
            .child(format!("النص العربي يتصل حرفًا بحرف، ويُكتب من اليمين إلى اليسار؛ الأرقام مثل 2026 والكلمات مثل CPUI تبقى من اليسار إلى اليمين.{suffix}"))
            .child(format!("שלום עולם, טקסט בעברית עם ניקוד: שָׁלוֹם, ומספרים כמו 123. تُعرض الواجهة على المعالج المركزي.{suffix}"))
            .child(format!("تتغير مساحة النص في كل إطار لقياس التشكيل والالتفاف. العربية، עברית، English, 42 options.{suffix}"));
        if self.rec.tick() {
            window.request_animation_frame();
        }
        root
    }
}

struct Form {
    rec: Recorder,
    scene: String,
}

impl Render for Form {
    fn render(&mut self, window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        let frame = self.rec.frame_index();
        let (bg, first, second) = common::form_colors(&self.scene, frame);
        let text = if self.scene == "typing" {
            "字".repeat(frame % 24)
        } else {
            String::new()
        };
        let root = div()
            .size_full()
            .flex()
            .flex_col()
            .p(px(24.0))
            .gap(px(14.0))
            .bg(rgb(bg))
            .text_color(rgb(0))
            .child(
                div()
                    .text_size(px(20.0))
                    .font_weight(gpui::FontWeight::BOLD)
                    .child("Hello"),
            )
            .child(
                div().flex().gap(px(8.0)).children(
                    [("First", first), ("Second", second)]
                        .into_iter()
                        .map(|(label, color)| {
                            div()
                                .w(px(100.0))
                                .h(px(32.0))
                                .flex()
                                .items_center()
                                .justify_center()
                                .rounded(px(6.0))
                                .bg(rgb(color))
                                .text_size(px(14.0))
                                .child(label)
                        }),
                ),
            )
            .child(
                div()
                    .w(px(420.0))
                    .h(px(32.0))
                    .px(px(8.0))
                    .flex()
                    .items_center()
                    .bg(rgb(0xe8edf5))
                    .text_size(px(14.0))
                    .child(text),
            );
        if self.rec.tick() {
            window.request_animation_frame();
        }
        root
    }
}

fn main() {
    let scene = std::env::args().nth(1).unwrap_or_else(|| "counter".into());
    Application::new().run(move |cx: &mut App| {
        let (w, h) = common::window_size(&scene);
        let options = WindowOptions {
            focus: true,
            titlebar: Some(TitlebarOptions {
                title: Some("Benchmark".into()),
                ..Default::default()
            }),
            window_bounds: Some(WindowBounds::Windowed(Bounds::centered(
                None,
                size(px(w), px(h)),
                cx,
            ))),
            ..Default::default()
        };
        // A menu, as the other frameworks give an app by default.
        cx.set_menus(vec![
            Menu {
                name: "Benchmark".into(),
                items: vec![MenuItem::action("Quit", Quit)],
            },
            Menu {
                name: "Window".into(),
                items: vec![],
            },
        ]);
        match scene.as_str() {
            "counter" => {
                cx.open_window(options, |_, cx| cx.new(|_| Counter { n: 0, frames: 0 }))
                    .unwrap();
            }
            "hover" | "typing" | "repaint" => {
                cx.open_window(options, |_, cx| {
                    cx.new(|_| Form {
                        rec: Recorder::new(),
                        scene: scene.clone(),
                    })
                })
                .unwrap();
            }
            "list" | "idlelist" | "largelist" | "largefull" => {
                cx.open_window(options, |_, cx| {
                    cx.new(|_| List {
                        rec: Recorder::new(),
                        scroll: UniformListScrollHandle::new(),
                        scene: scene.clone(),
                    })
                })
                .unwrap();
            }
            "grid" => {
                cx.open_window(options, |_, cx| {
                    cx.new(|_| Grid {
                        rec: Recorder::new(),
                    })
                })
                .unwrap();
            }
            "document" => {
                cx.open_window(options, |_, cx| {
                    cx.new(|_| Document {
                        rec: Recorder::new(),
                        paragraphs: (0..40).map(|i| words(i + 1, 70).into()).collect(),
                    })
                })
                .unwrap();
            }
            "tree" | "select" | "textarea" | "cards" | "largecards" => {
                let kind = match scene.as_str() {
                    "tree" => CommonListKind::Tree,
                    "select" => CommonListKind::Select,
                    "textarea" => CommonListKind::Textarea,
                    _ => CommonListKind::Cards,
                };
                cx.open_window(options, |_, cx| {
                    let select_options = if matches!(kind, CommonListKind::Select) {
                        Arc::new(
                            (0..1_000)
                                .map(|index| format!("Option {index} — {}", words(index + 1, 3)))
                                .collect(),
                        )
                    } else {
                        Arc::new(Vec::new())
                    };
                    cx.new(|_| CommonList {
                        rec: Recorder::new(),
                        scroll: UniformListScrollHandle::new(),
                        kind,
                        options: select_options,
                    })
                })
                .unwrap();
            }
            "arabic" => {
                cx.open_window(options, |_, cx| {
                    cx.new(|_| Arabic {
                        rec: Recorder::new(),
                    })
                })
                .unwrap();
            }
            other => panic!("no scene {other:?}"),
        }
        cx.activate(true);
    });
}
