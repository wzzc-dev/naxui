const { test, expect } = require("@playwright/test");
const { startServer } = require("./server");

const BIN_DIR = process.env.NAXUI_WEB_BIN_DIR;

let server;

test.beforeAll(async () => {
  if (!BIN_DIR) {
    throw new Error("NAXUI_WEB_BIN_DIR must point at built Web server binaries");
  }
  server = await startServer("web_e2e", BIN_DIR);
});

test.afterAll(async () => {
  if (server) await server.stop();
});

test("font family and letter spacing reach computed browser styles", async ({
  page,
}) => {
  await page.goto(server.url, { waitUntil: "networkidle" });

  const defaults = page.locator('[data-key="typography-default"]');
  const mono = page.locator('[data-key="typography-mono"]');
  const tracked = page.locator('[data-key="typography-tracked"]');
  const combined = page.locator('[data-key="typography-combined"]');

  await expect(defaults).toBeVisible();
  await expect(mono).toHaveCSS("font-family", /DejaVu Sans Mono/);
  await expect(tracked).toHaveCSS("letter-spacing", "2.5px");
  await expect(combined).toHaveCSS("font-family", /DejaVu Sans Mono/);
  await expect(combined).toHaveCSS("letter-spacing", "1.5px");

  const defaultStyle = (await defaults.getAttribute("style")) || "";
  expect(defaultStyle).not.toContain("font-family");
  expect(defaultStyle).not.toContain("letter-spacing");
});
