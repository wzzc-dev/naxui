const { test, expect } = require("@playwright/test");
const { expectNoPageErrors } = require("./console-errors");
const { startServer } = require("./server");

const BIN_DIR = process.env.NAXUI_WEB_BIN_DIR;

let server;
let url;

test.beforeAll(async () => {
  if (!BIN_DIR) {
    throw new Error("NAXUI_WEB_BIN_DIR must point at built Web server binaries");
  }
  server = await startServer("web_events", BIN_DIR);
  url = server.url;
});

test.afterAll(async () => {
  if (server) {
    await server.stop();
  }
});

function trackPageErrors(page, testInfo) {
  const errors = [];
  testInfo._naxuiEventModelErrors = errors;
  page.on("console", (message) => {
    if (message.type() === "error") {
      errors.push(`console.error: ${message.text()}`);
    }
  });
  page.on("pageerror", (error) => {
    errors.push(`pageerror: ${error.message}`);
  });
  page.on("requestfailed", (request) => {
    if (request.url().startsWith("data:")) return;
    const failure = request.failure();
    errors.push(
      `requestfailed: ${request.method()} ${request.url()} ${failure ? failure.errorText : ""}`,
    );
  });
  page.on("response", (response) => {
    if (response.status() >= 400) {
      errors.push(`HTTP ${response.status()}: ${response.url()}`);
    }
  });
}

test.beforeEach(async ({ page }, testInfo) => {
  trackPageErrors(page, testInfo);
});

test.afterEach(async ({}, testInfo) => {
  expectNoPageErrors(testInfo, testInfo._naxuiEventModelErrors);
});

function eventPosts(page) {
  const posts = [];
  page.on("request", (request) => {
    if (request.method() === "POST" && request.url().endsWith("/event")) {
      posts.push(request.postData() || "");
    }
  });
  return posts;
}

function eventName(body) {
  return new URLSearchParams(body).get("event");
}

async function openFixture(page) {
  await page.goto(url, { waitUntil: "networkidle" });
  await expect(page).toHaveTitle("NaxUI Web Click Propagation");
  await expect(page.locator("#naxui-root")).toHaveCount(1);
}

test("markers, pointer lifecycle, wheel, focus and blur reach core", async ({
  page,
}) => {
  await openFixture(page);

  const pointerTarget = page.getByRole("button", { name: "Pointer target" });
  const pointerDownOnly = page.getByRole("button", { name: "Pointer down only" });
  const wheelTarget = page.locator('[data-key="wheel-target"]');
  const focusTarget = page.getByRole("button", { name: "Focus target" });
  const blurTarget = page.getByRole("button", { name: "Blur target" });
  const pointerState = page.locator('[data-key="pointer-state"]');
  const downOnlyState = page.locator('[data-key="pointer-down-only-state"]');
  const wheelState = page.locator('[data-key="wheel-state"]');
  const focusState = page.locator('[data-key="focus-state"]');

  await expect(pointerTarget).toHaveAttribute("data-pointer-down", "1");
  await expect(pointerTarget).toHaveAttribute("data-pointer-up", "1");
  await expect(pointerTarget).toHaveAttribute("data-pointer-cancel", "1");
  await expect(pointerTarget).not.toHaveAttribute("data-wheel");
  await expect(pointerTarget).not.toHaveAttribute("data-click");

  await expect(pointerDownOnly).toHaveAttribute("data-pointer-down", "1");
  await expect(pointerDownOnly).not.toHaveAttribute("data-pointer-up");
  await expect(pointerDownOnly).not.toHaveAttribute("data-pointer-cancel");
  await expect(pointerDownOnly).not.toHaveAttribute("data-click");

  await expect(wheelTarget).toHaveAttribute("data-wheel", "1");
  await expect(wheelTarget).not.toHaveAttribute("data-pointer-down");

  await expect(focusTarget).toHaveAttribute("data-focus", "1");
  await expect(focusTarget).not.toHaveAttribute("data-blur");
  await expect(blurTarget).toHaveAttribute("data-blur", "1");
  await expect(blurTarget).not.toHaveAttribute("data-focus");

  const posts = eventPosts(page);

  await pointerTarget.click();
  await expect(pointerState).toContainText(
    "pointer D=1 U=1 X=0 last=up b=0 mods=0000",
  );
  await expect.poll(() => posts.length).toBe(2);
  expect(posts.map(eventName)).toEqual(["pointerdown", "pointerup"]);

  await pointerDownOnly.click();
  await expect(downOnlyState).toContainText("pointer down-only=1");
  await expect(pointerState).toContainText(
    "pointer D=1 U=1 X=0 last=up b=0 mods=0000",
  );
  await expect.poll(() => posts.length).toBe(4);
  expect(eventName(posts[2])).toBe("pointerdown");
  expect(eventName(posts[3])).toBe("pointerup");
  expect(posts.some((body) => eventName(body) === "click")).toBe(false);

  await pointerTarget.evaluate((el) => {
    el.dispatchEvent(new PointerEvent("pointerdown", {
      bubbles: true,
      composed: true,
      pointerId: 7,
      button: 2,
      clientX: 12,
      clientY: 34,
      shiftKey: true,
    }));
    el.dispatchEvent(new PointerEvent("pointerup", {
      bubbles: true,
      composed: true,
      pointerId: 7,
      button: 2,
      clientX: 13,
      clientY: 35,
      ctrlKey: true,
      altKey: true,
    }));
  });
  await expect(pointerState).toContainText(
    "pointer D=2 U=2 X=0 last=up b=2 mods=0110 x=13 y=35",
  );
  await expect.poll(() => posts.length).toBe(6);

  await pointerTarget.evaluate((el) => {
    el.dispatchEvent(new PointerEvent("pointerdown", {
      bubbles: true,
      composed: true,
      pointerId: 8,
      button: 0,
      clientX: 20,
      clientY: 21,
    }));
    el.dispatchEvent(new PointerEvent("pointercancel", {
      bubbles: true,
      composed: true,
      pointerId: 8,
      button: -1,
      clientX: 22,
      clientY: 23,
      ctrlKey: true,
    }));
  });
  await expect(pointerState).toContainText(
    "pointer D=3 U=2 X=1 last=cancel b=0 mods=0100 x=22 y=23",
  );
  await expect.poll(() => posts.length).toBe(8);

  await wheelTarget.hover();
  await page.mouse.wheel(0, 120);
  await expect(wheelState).toContainText("wheel n=1");
  await expect.poll(() => posts.length).toBe(9);

  await wheelTarget.evaluate((el) => {
    const event = new WheelEvent("wheel", {
      bubbles: true,
      composed: true,
      cancelable: true,
      deltaMode: 1,
      deltaX: 0,
      deltaY: 3,
      shiftKey: true,
      clientX: 50,
      clientY: 60,
    });
    if (event.deltaMode !== 1) {
      Object.defineProperty(event, "deltaMode", { value: 1 });
    }
    el.dispatchEvent(event);
  });
  await expect(wheelState).toContainText(
    "wheel n=2 dx=48 dy=0 x=50 y=60",
  );
  await expect.poll(() => posts.length).toBe(10);

  await focusTarget.focus();
  await expect(focusState).toContainText("focus F=1 B=0");
  await blurTarget.focus();
  await expect(focusState).toContainText("focus F=1 B=0");
  await focusTarget.focus();
  await expect(focusState).toContainText("focus F=2 B=1");
  await expect.poll(() => posts.length).toBe(13);

  expect(posts.filter((body) => eventName(body) === "focus")).toHaveLength(2);
  expect(posts.filter((body) => eventName(body) === "blur")).toHaveLength(1);
  expect(posts.filter((body) => eventName(body) === "wheel")).toHaveLength(2);
  expect(posts.filter((body) => eventName(body) === "pointercancel")).toHaveLength(1);
});

test("window blur sends a best-effort cancel to the tracked press target", async ({
  page,
}) => {
  await openFixture(page);
  const posts = eventPosts(page);
  const pointerTarget = page.getByRole("button", { name: "Pointer target" });
  const pointerState = page.locator('[data-key="pointer-state"]');

  await pointerTarget.evaluate((el) => {
    el.dispatchEvent(new PointerEvent("pointerdown", {
      bubbles: true,
      composed: true,
      pointerId: 9,
      button: 0,
      clientX: 5,
      clientY: 6,
    }));
  });
  await expect(pointerState).toContainText(
    "pointer D=1 U=0 X=0 last=down b=0 mods=0000 x=5 y=6",
  );

  await page.evaluate(() => window.dispatchEvent(new Event("blur")));
  await expect(pointerState).toContainText(
    "pointer D=1 U=0 X=1 last=cancel b=0 mods=0000 x=5 y=6",
  );
  await expect.poll(() => posts.length).toBe(2);
  expect(posts.map(eventName)).toEqual(["pointerdown", "pointercancel"]);
});

test("pointerup falls back to press A when released over B", async ({
  page,
}) => {
  await openFixture(page);
  const posts = eventPosts(page);
  const pressTarget = page.getByRole("button", { name: "Pointer target" });
  const releaseTarget = page.getByRole("button", {
    name: "Pointer release only",
  });
  const pointerState = page.locator('[data-key="pointer-state"]');
  const releaseState = page.locator('[data-key="pointer-up-only-state"]');
  const pressPath = await pressTarget.getAttribute("data-path");
  const releasePath = await releaseTarget.getAttribute("data-path");

  expect(pressPath).toMatch(/^0\./);
  expect(releasePath).toMatch(/^0\./);
  expect(releasePath).not.toBe(pressPath);
  await expect(releaseTarget).toHaveAttribute("data-pointer-up", "1");
  await expect(releaseTarget).not.toHaveAttribute("data-pointer-down");

  await pressTarget.evaluate((el) => {
    el.dispatchEvent(new PointerEvent("pointerdown", {
      bubbles: true,
      composed: true,
      pointerId: 11,
      button: 2,
      clientX: 12,
      clientY: 34,
      shiftKey: true,
    }));
  });
  await releaseTarget.evaluate((el) => {
    el.dispatchEvent(new PointerEvent("pointerup", {
      bubbles: true,
      composed: true,
      pointerId: 11,
      button: 0,
      clientX: 99,
      clientY: 100,
      ctrlKey: true,
    }));
  });

  await expect(pointerState).toContainText(
    "pointer D=1 U=1 X=0 last=up b=0 mods=0100 x=99 y=100",
  );
  await expect(releaseState).toContainText("pointer release-only=0");
  await expect.poll(() => posts.length).toBe(2);
  expect(posts.map(eventName)).toEqual(["pointerdown", "pointerup"]);

  const down = new URLSearchParams(posts[0]);
  const up = new URLSearchParams(posts[1]);
  expect(down.get("path")).toBe(pressPath);
  expect(up.get("path")).toBe(pressPath);
  expect(up.get("path")).not.toBe(releasePath);
  expect(up.get("x")).toBe("99");
  expect(up.get("y")).toBe("100");
  expect(up.get("button")).toBe("0");
  expect(up.get("shift")).toBe("0");
  expect(up.get("ctrl")).toBe("1");
});

test("pointermove is captured until pointerup even over another target", async ({
  page,
}) => {
  await openFixture(page);
  const posts = eventPosts(page);
  const pressTarget = page.getByRole("button", {
    name: "Pointer capture target",
  });
  const releaseTarget = page.getByRole("button", {
    name: "Pointer release only",
  });
  const pointerState = page.locator('[data-key="pointer-state"]');
  const moveState = page.locator('[data-key="pointer-move-state"]');
  const releaseState = page.locator('[data-key="pointer-up-only-state"]');
  const pressPath = await pressTarget.getAttribute("data-path");
  const releasePath = await releaseTarget.getAttribute("data-path");
  const pressBox = await pressTarget.boundingBox();
  const releaseBox = await releaseTarget.boundingBox();

  expect(pressPath).toMatch(/^0\./);
  expect(releasePath).toMatch(/^0\./);
  expect(releasePath).not.toBe(pressPath);
  expect(pressBox).not.toBeNull();
  expect(releaseBox).not.toBeNull();
  await expect(pressTarget).toHaveAttribute("data-pointer-move", "1");
  await expect(releaseTarget).not.toHaveAttribute("data-pointer-move");
  await expect(releaseTarget).not.toHaveAttribute("data-hover-target");

  const pressX = Math.round(pressBox.x + pressBox.width / 2);
  const pressY = Math.round(pressBox.y + pressBox.height / 2);
  const releaseX = Math.round(releaseBox.x + releaseBox.width / 2);
  const releaseY = Math.round(releaseBox.y + releaseBox.height / 2);

  await page.mouse.move(pressX, pressY);
  await expect(moveState).toContainText(
    `pointer-move n=1 x=${pressX} y=${pressY}`,
  );
  await page.mouse.down();
  await expect(pointerState).toContainText(
    "pointer D=1 U=0 X=0 last=down b=0 mods=0000",
  );
  posts.length = 0;

  await page.mouse.move(releaseX, releaseY);
  await expect(moveState).toContainText(
    `pointer-move n=2 x=${releaseX} y=${releaseY}`,
  );
  await expect.poll(() => posts.filter(
    (body) => eventName(body) === "pointermove",
  ).length).toBe(1);

  const capturedMove = posts.find((body) => eventName(body) === "pointermove");
  const captured = new URLSearchParams(capturedMove);
  expect(captured.get("path")).toBe(pressPath);
  expect(captured.get("path")).not.toBe(releasePath);
  expect(captured.get("paths")).toBeNull();
  expect(captured.get("x")).toBe(String(releaseX));
  expect(captured.get("y")).toBe(String(releaseY));

  await page.mouse.up();
  await expect(pointerState).toContainText(
    `pointer D=1 U=1 X=0 last=up b=0 mods=0000 x=${releaseX} y=${releaseY}`,
  );
  await expect(releaseState).toContainText("pointer release-only=0");
  await expect.poll(() => posts.filter(
    (body) => eventName(body) === "pointerup",
  ).length).toBe(1);

  const up = new URLSearchParams(
    posts.find((body) => eventName(body) === "pointerup"),
  );
  expect(up.get("path")).toBe(pressPath);
  expect(up.get("path")).not.toBe(releasePath);
  expect(up.get("x")).toBe(String(releaseX));
  expect(up.get("y")).toBe(String(releaseY));

  posts.length = 0;
  await page.mouse.move(pressX, pressY);
  await expect(moveState).toContainText(
    `pointer-move n=3 x=${pressX} y=${pressY}`,
  );
  await expect.poll(() => posts.filter(
    (body) => eventName(body) === "pointermove",
  ).length).toBe(1);

  const hoverMove = new URLSearchParams(
    posts.find((body) => eventName(body) === "pointermove"),
  );
  expect(hoverMove.get("path")).toBe(pressPath);
  expect(hoverMove.get("paths")).toBe(pressPath);
  expect(hoverMove.get("x")).toBe(String(pressX));
  expect(hoverMove.get("y")).toBe(String(pressY));
});

test("generic keydown and keyup reach core with repeat and modifiers", async ({
  page,
}) => {
  await openFixture(page);
  const target = page.getByRole("button", { name: "Key target" });
  const state = page.locator('[data-key="key-state"]');

  await target.focus();
  await page.keyboard.press("K");
  await expect(state).toContainText(
    "key down=1 up=1 last=up code=75 mods=0000 repeat=0 seen=0 path=0.",
  );

  await target.evaluate((el) => {
    const common = {
      bubbles: true,
      composed: true,
      key: "K",
      code: "KeyK",
      shiftKey: true,
      ctrlKey: true,
    };
    el.dispatchEvent(new KeyboardEvent("keydown", {
      ...common,
      repeat: true,
    }));
    el.dispatchEvent(new KeyboardEvent("keyup", {
      ...common,
      repeat: false,
    }));
  });

  await expect(state).toContainText(
    "key down=2 up=2 last=up code=75 mods=1100 repeat=0 seen=1 path=0.",
  );
});

test("navigation, edit and shortcut keys use native event tokens", async ({
  page,
}) => {
  await openFixture(page);
  const target = page.getByRole("button", { name: "Key target" });
  const state = page.locator('[data-key="key-state"]');

  await target.focus();
  const cases = [
    ["ArrowLeft", 1001],
    ["ArrowRight", 1002],
    ["Home", 1003],
    ["End", 1004],
    ["ArrowUp", 1005],
    ["ArrowDown", 1006],
    ["Delete", 1007],
    ["PageUp", 1008],
    ["PageDown", 1009],
    ["F1", 1100],
  ];
  let down = 0;
  let up = 0;
  for (const [key, code] of cases) {
    await page.keyboard.press(key);
    down += 1;
    up += 1;
    await expect(state).toContainText(
      `key down=${down} up=${up} last=up code=${code} mods=0000`,
    );
  }

  await page.keyboard.press("Control+a");
  down += 1;
  up += 1;
  await expect(state).toContainText(
    `key down=${down} up=${up} last=up code=1010 mods=0100`,
  );

  await page.keyboard.press("Shift");
  await expect(state).toContainText(
    `key down=${down} up=${up} last=up code=1010`,
  );
});
