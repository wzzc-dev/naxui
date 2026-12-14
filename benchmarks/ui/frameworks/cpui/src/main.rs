use std::io::Write;
use std::time::Duration;

use cpui::{App, AppControl, Color, Options, Ui};

#[path = "../../common.rs"]
mod common;

const ROWS: usize = 100_000;
const GRID_ROWS: usize = 30;
const GRID_COLUMNS: usize = 20;
const TREE_FOLDERS: usize = 100;
const TREE_FILES: usize = 100;
const TREE_ROWS: usize = TREE_FOLDERS * (TREE_FILES + 1);
const OPTIONS: usize = 1_000;
const TEXT_LINES: usize = 10_000;

use common::Recorder;

struct Benchmark {
    scene: String,
    recorder: Recorder,
    ready: bool,
    counter: i32,
    last_elapsed: Option<Duration>,
    frame: usize,
    animate: bool,
    options: Vec<String>,
    paragraphs: Vec<String>,
    arabic: [&'static str; 3],
}

impl Benchmark {
    fn new(scene: String) -> Self {
        let options = if scene == "select" {
            (0..OPTIONS)
                .map(|index| format!("Option {index} — {}", common::words(index + 1, 3)))
                .collect()
        } else {
            Vec::new()
        };
        let paragraphs = if scene == "document" {
            (0..40).map(|index| common::words(index + 1, 70)).collect()
        } else {
            Vec::new()
        };
        Self {
            scene,
            recorder: Recorder::new(),
            ready: false,
            counter: 0,
            last_elapsed: None,
            frame: 0,
            animate: false,
            options,
            paragraphs,
            arabic: [
                "النص العربي يتصل حرفًا بحرف، ويُكتب من اليمين إلى اليسار؛ الأرقام مثل 2026 والكلمات مثل CPUI تبقى من اليسار إلى اليمين.",
                "שלום עולם, טקסט בעברית עם ניקוד: שָׁלוֹם, ומספרים כמו 123. تُعرض الواجهة على المعالج المركزي.",
                "تتغير مساحة النص في كل إطار لقياس التشكيل والالتفاف. العربية، עברית، English, 42 options.",
            ],
        }
    }

    fn list(&mut self, ui: &mut Ui<'_>, frame: usize) {
        let offset = frame as f32 * 8.0;
        let list = ui.list(ROWS).row_height(40).fill().show(|ui, index| {
            let background = if self.scene == "largefull" && frame % 2 == 1 {
                0xf3f4f6
            } else {
                0xffffff
            };
            ui.row()
                .fill()
                .bg(Color::hex(background))
                .px(12)
                .gap(12)
                .items_center()
                .children(|ui| {
                    ui.column().fill().children(|ui| {
                        ui.text(format_args!("Item {index}"))
                            .text_size(13)
                            .truncate();
                        ui.text(common::words(index + 1, 6))
                            .text_size(11)
                            .muted()
                            .truncate();
                    });
                    ui.text(format_args!("{:.2}", common::cell_value(index, 0)))
                        .text_size(13);
                });
        });
        ui.set_scroll_offset(&list, offset);
    }

    fn grid(&mut self, ui: &mut Ui<'_>, frame: usize) {
        ui.column().fill().children(|ui| {
            for row in 0..GRID_ROWS {
                ui.row().children(|ui| {
                    for column in 0..GRID_COLUMNS {
                        let index = row * GRID_COLUMNS + column;
                        let value = common::cell_value(index, frame);
                        let (r, g, b) = common::cell_color(value);
                        let color = Color::hex(((r as u32) << 16) | ((g as u32) << 8) | b as u32);
                        ui.row()
                            .w(40)
                            .h(20)
                            .items_center()
                            .justify_center()
                            .bg(color)
                            .children(|ui| {
                                ui.text(format_args!("{value:.2}")).text_size(11);
                            });
                    }
                });
            }
        });
    }

    fn document(&mut self, ui: &mut Ui<'_>, frame: usize) {
        let width = common::document_width(frame);
        ui.scroll().fill().children(|ui| {
            ui.column().w(width).p(12).gap(8).children(|ui| {
                for paragraph in &self.paragraphs {
                    ui.text(paragraph).text_size(13);
                }
            });
        });
    }

    fn tree(&mut self, ui: &mut Ui<'_>, frame: usize) {
        let offset = frame as f32 * 8.0;
        let list = ui.list(TREE_ROWS).row_height(24).fill().show(|ui, index| {
            if index % 101 == 0 {
                let folder = index / 101;
                ui.row()
                    .fill()
                    .px(8)
                    .h(24)
                    .items_center()
                    .bg(Color::hex(0xf3f4f6))
                    .children(|ui| {
                        ui.text(format_args!("▾ folder-{folder}")).text_size(13);
                    });
            } else {
                let file = (index - 1) % 100;
                ui.row().fill().px(24).h(24).items_center().children(|ui| {
                    ui.text(format_args!("file-{file}.rs")).text_size(13);
                });
            }
        });
        ui.set_scroll_offset(&list, offset);
    }

    fn select(&mut self, ui: &mut Ui<'_>, frame: usize) {
        let hovered = 1 + frame % 2;
        ui.column().fill().children(|ui| {
            ui.row().h(24).children(|ui| {
                ui.text("1,000 options").text_size(14).font_bold();
            });
            ui.list(OPTIONS).row_height(28).fill().show(|ui, index| {
                if index == 500 || index == hovered {
                    ui.row()
                        .fill()
                        .h(28)
                        .px(8)
                        .items_center()
                        .bg(Color::hex(0xe8edf5))
                        .children(|ui| {
                            ui.text(&self.options[index]).text_size(13).truncate();
                        });
                } else {
                    ui.row().fill().h(28).px(8).items_center().children(|ui| {
                        ui.text(&self.options[index]).text_size(13).truncate();
                    });
                }
            });
        });
    }

    fn textarea(&mut self, ui: &mut Ui<'_>, frame: usize) {
        ui.list(TEXT_LINES).row_height(20).fill().show(|ui, index| {
            let text = if index == 4 {
                format!(
                    "Line {}: {}{}",
                    index + 1,
                    common::words(index + 1, 3),
                    "字".repeat(frame % 24)
                )
            } else {
                format!("Line {}: {}", index + 1, common::words(index + 1, 3))
            };
            ui.text(text).text_size(13).truncate();
        });
    }

    fn arabic(&mut self, ui: &mut Ui<'_>, frame: usize) {
        ui.column().fill().p(16).gap(12).children(|ui| {
            for text in &self.arabic {
                ui.text(format_args!("{text} — {frame}")).text_size(17);
            }
        });
    }

    fn cards(&mut self, ui: &mut Ui<'_>, frame: usize) {
        let offset = frame as f32 * 7.0;
        let list = ui.list(200).row_height(112).fill().show(|ui, index| {
            ui.column().fill().p(12).gap(8).bg(Color::hex(0xffffff)).rounded(8)
                .children(|ui| {
                    ui.text(format_args!("Card {}", index + 1)).text_size(16).font_bold();
                    ui.text("CPU composition copies existing pixels and draws only newly exposed content.")
                        .text_size(13);
                });
        });
        ui.set_scroll_offset(&list, offset);
    }
}

impl App for Benchmark {
    fn ui(&mut self, ui: &mut Ui<'_>) {
        // CPUI can run multiple layout passes for one logical frame.
        let first_pass = self.last_elapsed != Some(ui.elapsed());
        if first_pass {
            self.last_elapsed = Some(ui.elapsed());
            self.frame = self.recorder.frame_index();
        }
        let frame = self.frame;
        match self.scene.as_str() {
            "counter" => {
                ui.column()
                    .fill()
                    .items_center()
                    .justify_center()
                    .gap(16)
                    .children(|ui| {
                        ui.text(format_args!("{}", self.counter))
                            .text_size(56)
                            .font_bold();
                        ui.row().gap(8).children(|ui| {
                            if ui.button("−").w(44).clicked() {
                                self.counter -= 1;
                            }
                            if ui.button("Reset").clicked() {
                                self.counter = 0;
                            }
                            if ui.button("+").w(44).clicked() {
                                self.counter += 1;
                            }
                        });
                    });
            }
            "idlelist" | "list" | "largelist" | "largefull" => self.list(ui, frame),
            "hover" | "typing" | "repaint" => {
                let (bg, first, second) = common::form_colors(&self.scene, frame);
                let text = if self.scene == "typing" {
                    "字".repeat(frame % 24)
                } else {
                    String::new()
                };
                ui.column()
                    .fill()
                    .p(24)
                    .gap(14)
                    .bg(Color::hex(bg))
                    .children(|ui| {
                        ui.text("Hello").text_size(20).font_bold();
                        ui.row().gap(8).children(|ui| {
                            for (label, color) in [("First", first), ("Second", second)] {
                                ui.row()
                                    .w(100)
                                    .h(32)
                                    .items_center()
                                    .justify_center()
                                    .rounded(6)
                                    .bg(Color::hex(color))
                                    .children(|ui| {
                                        ui.text(label).text_size(14);
                                    });
                            }
                        });
                        ui.row()
                            .w(420)
                            .h(32)
                            .px(8)
                            .items_center()
                            .bg(Color::hex(0xe8edf5))
                            .children(|ui| {
                                ui.text(text).text_size(14);
                            });
                    });
            }
            "grid" => self.grid(ui, frame),
            "document" => self.document(ui, frame),
            "tree" => self.tree(ui, frame),
            "select" => self.select(ui, frame),
            "textarea" => self.textarea(ui, frame),
            "arabic" => self.arabic(ui, frame),
            "cards" | "largecards" => self.cards(ui, frame),
            other => panic!("no scene {other:?}"),
        }
        if first_pass {
            if matches!(self.scene.as_str(), "counter" | "idlelist") {
                println!("idle-frame");
            } else {
                self.animate = self.recorder.tick();
            }
        }
        // Layout can clear the request between passes. Reissue it without
        // advancing the workload or counting the same frame twice.
        if self.animate {
            ui.request_repaint();
        }
        if !self.ready {
            self.ready = true;
            println!("ready");
            let _ = std::io::stdout().flush();
        }
    }

    fn update(&mut self, app: &mut AppControl<'_>) {
        if app.windows().is_empty() {
            app.quit();
        }
    }
}

fn main() -> Result<(), cpui::Error> {
    let scene = std::env::args()
        .nth(1)
        .unwrap_or_else(|| "counter".to_owned());
    let size = common::window_size(&scene);
    cpui::run(
        Options::new("Benchmark").size(size.0, size.1),
        Benchmark::new(scene),
    )
}
