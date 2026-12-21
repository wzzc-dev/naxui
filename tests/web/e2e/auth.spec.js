const crypto = require("node:crypto");
const { execFileSync } = require("node:child_process");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { test, expect } = require("@playwright/test");
const { startServer } = require("./server");

const BIN_DIR = process.env.NAXUI_WEB_BIN_DIR;
const USER = "alice";
const PASSWORD = "correct-horse-battery";
const ITERATIONS = 120000;

test.describe.configure({ mode: "serial" });

let server;
let dataDir;

function tempDir(prefix) {
  return fs.mkdtempSync(path.join(os.tmpdir(), prefix));
}

function removeTempDir(dir) {
  if (!dir) return;
  const options = {
    recursive: true,
    force: true,
    maxRetries: 20,
    retryDelay: 100,
  };
  try {
    fs.rmSync(dir, options);
    return;
  } catch (error) {
    if (
      process.platform !== "win32" ||
      !["EACCES", "EBUSY", "EPERM"].includes(error.code)
    ) {
      throw error;
    }
  }
  execFileSync("icacls.exe", [dir, "/reset", "/T", "/C"], {
    stdio: "ignore",
  });
  fs.rmSync(dir, options);
}

async function startAuth(dir, bootstrap = true, extraArgs = []) {
  const env = { NAXUI_WEB_AUTH_DIR: dir };
  if (bootstrap) {
    env.NAXUI_WEB_BOOTSTRAP_USER = USER;
    env.NAXUI_WEB_BOOTSTRAP_PASSWORD = PASSWORD;
  }
  return startServer("web_auth", BIN_DIR, extraArgs, { env });
}

async function primeAuthDir(dir) {
  const seeded = await startAuth(dir);
  await seeded.stop();
}

function authUserRow(username = USER) {
  const salt = Buffer.from("00112233445566778899aabbccddeeff", "hex");
  const hash = crypto.pbkdf2Sync(PASSWORD, salt, ITERATIONS, 32, "sha256");
  return `${username}\t${ITERATIONS}\t${salt.toString("hex")}\t${hash.toString("hex")}`;
}

function writeUsers(dir, usernames = [USER]) {
  const content = ["naxui-web-users-v1", ...usernames.map(authUserRow)].join("\n") + "\n";
  fs.writeFileSync(path.join(dir, "users.tsv"), content, { mode: 0o600 });
}

function writeSessions(dir, rows) {
  const content = ["naxui-web-sessions-v1", ...rows.map((row) => row.join("\t"))].join("\n") + "\n";
  fs.writeFileSync(path.join(dir, "sessions.tsv"), content, { mode: 0o600 });
}

function readSessionRows(dir) {
  const lines = fs
    .readFileSync(path.join(dir, "sessions.tsv"), "utf8")
    .split("\n")
    .filter((line) => line.length > 0);
  expect(lines[0]).toBe("naxui-web-sessions-v1");
  return lines.slice(1).map((line) => line.split("\t"));
}

function hexToken(value) {
  return value.toString(16).padStart(64, "0");
}

function sessionRow(token, csrf, username, lastSeen, createdAt) {
  const fields = [token, csrf, username || "-", String(lastSeen)];
  if (createdAt !== undefined) fields.push(String(createdAt));
  return fields;
}

function rowsForUser(rows, username) {
  return rows.filter((row) => row[2] === username);
}

function cookieFrom(response) {
  const setCookie = response.headers.get("set-cookie") || "";
  return setCookie.match(/naxui_session=([0-9a-f]{64})/)?.[1] || "";
}

function csrfFrom(html) {
  return html.match(
    /<meta name="naxui-csrf-token" content="([0-9a-f]{64})">/,
  )?.[1];
}

async function openSession(target = server) {
  const response = await fetch(target.url);
  const html = await response.text();
  return {
    cookie: cookieFrom(response),
    csrf: csrfFrom(html),
    html,
    setCookie: response.headers.get("set-cookie") || "",
    headers: response.headers,
  };
}

async function postForm(target, pathname, cookie, fields, options = {}) {
  const headers = {
    "Content-Type": "application/x-www-form-urlencoded",
    Origin: options.origin || new URL(target.url).origin,
  };
  if (cookie) headers.Cookie = `naxui_session=${cookie}`;
  const response = await fetch(new URL(pathname, target.url), {
    method: "POST",
    headers,
    body: new URLSearchParams(fields).toString(),
    redirect: "manual",
  });
  return {
    status: response.status,
    body: await response.text(),
    setCookie: response.headers.get("set-cookie") || "",
    cookie: cookieFrom(response),
    location: response.headers.get("location") || "",
    headers: response.headers,
  };
}

async function login(target, session, options = {}) {
  const fields = {
    username: options.username ?? USER,
    password: options.password ?? PASSWORD,
  };
  if (options.csrf !== null) {
    fields.csrf_token = options.csrf ?? session.csrf;
  }
  return postForm(target, "/login", session.cookie, fields, options);
}

async function logout(target, session, options = {}) {
  const fields = {};
  if (options.csrf !== null) {
    const token = options.csrf ?? session.csrf;
    if (token) fields.csrf_token = token;
  }
  return postForm(target, "/logout", session.cookie, fields, options);
}

async function event(target, cookie, csrf, options = {}) {
  const fields = { path: "0.2.1.0", event: "click", value: "" };
  if (csrf !== null) fields.csrf_token = csrf;
  return postForm(target, "/event", cookie, fields, options);
}

async function reset(target, cookie, csrf, options = {}) {
  const fields = {};
  if (csrf !== null) fields.csrf_token = csrf;
  return postForm(target, "/session/reset", cookie, fields, options);
}

async function pageFor(target, cookie) {
  const response = await fetch(target.url, {
    headers: { Cookie: `naxui_session=${cookie}` },
  });
  return {
    status: response.status,
    html: await response.text(),
    headers: response.headers,
    setCookie: response.headers.get("set-cookie") || "",
  };
}

function expectCspNonces(result, label) {
  const csp = result.headers.get("content-security-policy") || "";
  expect(csp, label).toContain("script-src-attr 'none'");
  expect(csp, label).not.toMatch(/(?:^|; )script-src [^;]*'unsafe-inline'/);
  expect(csp, label).not.toMatch(/(?:^|; )style-src [^;]*'unsafe-inline'/);
  expect(csp, label).toContain("style-src-attr 'none'");
  const scriptNonce = csp.match(
    /(?:^|; )script-src [^;]*'nonce-([0-9a-f]{64})'/,
  )?.[1];
  const styleNonce = csp.match(
    /(?:^|; )style-src [^;]*'nonce-([0-9a-f]{64})'/,
  )?.[1];
  expect(scriptNonce, label).toMatch(/^[0-9a-f]{64}$/);
  expect(styleNonce, label).toMatch(/^[0-9a-f]{64}$/);
  expect(result.html, label).toContain(`<script nonce="${scriptNonce}">`);
  expect(result.html, label).toContain(`<style nonce="${styleNonce}">`);
}

function expectFragmentNonce(result, label) {
  const csp = result.headers.get("content-security-policy") || "";
  const styleNonce = csp.match(
    /(?:^|; )style-src [^;]*'nonce-([0-9a-f]{64})'/,
  )?.[1];
  expect(styleNonce, label).toMatch(/^[0-9a-f]{64}$/);
  expect(result.body, label).toContain(
    `<style data-naxui-dynamic="1" nonce="${styleNonce}">`,
  );
  expect(result.body, label).not.toMatch(/<script\b/);
}

test.beforeAll(async () => {
  if (!BIN_DIR) {
    throw new Error("NAXUI_WEB_BIN_DIR must point at built Web server binaries");
  }
  dataDir = tempDir("naxui-web-auth-");
  server = await startAuth(dataDir);
});

test.afterAll(async () => {
  if (server) await server.stop();
  removeTempDir(dataDir);
});

test("unauthenticated state changes are rejected", async () => {
  const anonymous = await openSession();
  expect(anonymous.cookie).toMatch(/^[0-9a-f]{64}$/);
  expect(anonymous.csrf).toMatch(/^[0-9a-f]{64}$/);
  expect(anonymous.html).toContain("<h1 id=\"nax-login-title\">Sign in</h1>");
  expectCspNonces(anonymous, "anonymous login page");

  const withoutSession = await event(server, "", null);
  expect(withoutSession.status).toBe(401);
  expect(withoutSession.body).toBe("authentication required");

  const withAnonymousSession = await event(
    server,
    anonymous.cookie,
    anonymous.csrf,
  );
  expect(withAnonymousSession.status).toBe(401);
  expect(withAnonymousSession.body).toBe("authentication required");

  const unauthReset = await reset(server, anonymous.cookie, anonymous.csrf);
  expect(unauthReset.status).toBe(401);
  expect(unauthReset.body).toBe("authentication required");
});

test("login, authenticated CSRF, origin checks, logout, and fixation", async () => {
  const beforeLogin = await openSession();
  const wrongPassword = await login(server, beforeLogin, {
    password: "wrong-password",
  });
  expect(wrongPassword.status).toBe(401);
  expect(wrongPassword.body).toContain("Invalid username or password");
  expectCspNonces(
    { html: wrongPassword.body, headers: wrongPassword.headers },
    "invalid login page",
  );

  const missingLoginCsrf = await login(server, beforeLogin, { csrf: null });
  expect(missingLoginCsrf.status).toBe(403);
  expect(missingLoginCsrf.body).toBe("forbidden: missing CSRF token");

  const crossOriginLogin = await login(server, beforeLogin, {
    origin: "http://attacker.example",
  });
  expect(crossOriginLogin.status).toBe(403);
  expect(crossOriginLogin.body).toBe(
    "forbidden: cross-origin state-changing request",
  );

  const authenticated = await login(server, beforeLogin);
  expect(authenticated.status).toBe(303);
  expect(authenticated.location).toBe("/");
  expect(authenticated.cookie).toMatch(/^[0-9a-f]{64}$/);
  expect(authenticated.cookie).not.toBe(beforeLogin.cookie);
  expect(authenticated.setCookie).not.toContain("Secure");
  expect(authenticated.setCookie).toContain("HttpOnly");
  expect(authenticated.setCookie).toContain("SameSite=Lax");

  const authenticatedPage = await pageFor(server, authenticated.cookie);
  expect(authenticatedPage.status).toBe(200);
  expect(authenticatedPage.html).toContain("Signed in as <strong>alice</strong>");
  expect(authenticatedPage.html).toContain("count 0");
  expectCspNonces(authenticatedPage, "authenticated page");
  const csrf = csrfFrom(authenticatedPage.html);
  expect(csrf).toMatch(/^[0-9a-f]{64}$/);
  expect(csrf).not.toBe(beforeLogin.csrf);

  const fixedOldCookie = await event(server, beforeLogin.cookie, beforeLogin.csrf);
  expect(fixedOldCookie.status).toBe(401);
  expect(fixedOldCookie.body).toBe("authentication required");

  const missingCsrf = await event(server, authenticated.cookie, null);
  expect(missingCsrf.status).toBe(403);
  expect(missingCsrf.body).toBe("forbidden: missing CSRF token");

  const forgedCsrf = await event(
    server,
    authenticated.cookie,
    "a".repeat(64),
  );
  expect(forgedCsrf.status).toBe(403);
  expect(forgedCsrf.body).toBe("forbidden: invalid CSRF token");

  const crossOrigin = await event(server, authenticated.cookie, csrf, {
    origin: "https://attacker.example",
  });
  expect(crossOrigin.status).toBe(403);
  expect(crossOrigin.body).toBe(
    "forbidden: cross-origin state-changing request",
  );

  const valid = await event(server, authenticated.cookie, csrf);
  expect(valid.status).toBe(200);
  expect(valid.body).toContain("count 1");
  expectFragmentNonce(valid, "authenticated /event");

  const missingLogoutCsrf = await logout(server, { cookie: authenticated.cookie });
  expect(missingLogoutCsrf.status).toBe(403);
  expect(missingLogoutCsrf.body).toBe("forbidden: missing CSRF token");

  const signedOut = await logout(server, {
    cookie: authenticated.cookie,
    csrf,
  });
  expect(signedOut.status).toBe(303);
  expect(signedOut.cookie).not.toBe(authenticated.cookie);
  const oldSessionAfterLogout = await event(server, authenticated.cookie, csrf);
  expect(oldSessionAfterLogout.status).toBe(401);
  const signedOutPage = await pageFor(server, signedOut.cookie);
  expect(signedOutPage.html).toContain(
    "<h1 id=\"nax-login-title\">Sign in</h1>",
  );
});

test("session reset preserves the user and rotates session and CSRF", async () => {
  const start = await openSession();
  const authenticated = await login(server, start);
  const page = await pageFor(server, authenticated.cookie);
  const csrf = csrfFrom(page.html);

  const missingCsrf = await reset(server, authenticated.cookie, null);
  expect(missingCsrf.status).toBe(403);
  expect(missingCsrf.body).toBe("forbidden: missing CSRF token");

  const rotated = await reset(server, authenticated.cookie, csrf);
  expect(rotated.status).toBe(200);
  expect(rotated.cookie).toMatch(/^[0-9a-f]{64}$/);
  expect(rotated.cookie).not.toBe(authenticated.cookie);
  expect(rotated.body).toContain("count 0");
  expectFragmentNonce(rotated, "authenticated /session/reset");

  const rotatedPage = await pageFor(server, rotated.cookie);
  expect(rotatedPage.html).toContain("Signed in as <strong>alice</strong>");
  const newCsrf = csrfFrom(rotatedPage.html);
  expect(newCsrf).toMatch(/^[0-9a-f]{64}$/);
  expect(newCsrf).not.toBe(csrf);

  const staleCookie = await event(server, authenticated.cookie, csrf);
  expect(staleCookie.status).toBe(401);
  const staleCsrf = await event(server, rotated.cookie, csrf);
  expect(staleCsrf.status).toBe(403);
  expect(staleCsrf.body).toBe("forbidden: invalid CSRF token");

  const usable = await event(server, rotated.cookie, newCsrf);
  expect(usable.status).toBe(200);
  expect(usable.body).toContain("count 1");
});

test("browser login form, event, and logout work with auth pages", async ({
  page,
}) => {
  await page.goto(server.url);
  await expect(page).toHaveTitle(/Sign in/);
  await expect(page.locator('meta[name="theme-color"]')).toHaveAttribute(
    "content",
    "#101828",
  );
  await expect(page.locator('link[rel="manifest"]')).toHaveAttribute(
    "href",
    "/manifest.webmanifest",
  );
  await expect
    .poll(() => page.evaluate(() => window.__naxuiPwa?.status))
    .toBe("registered");
  await page.locator("#nax-username").fill(USER);
  await page.locator("#nax-password").fill(PASSWORD);
  await page.getByRole("button", { name: "Sign in" }).click();
  await page.waitForURL(server.url);
  await expect(page.getByText("Signed in as", { exact: false })).toContainText(
    USER,
  );

  await page.getByRole("button", { name: "+1" }).click();
  await expect(page.locator("#naxui-root")).toContainText("count 1");
  await expect
    .poll(() => page.evaluate(() => window.__naxuiPwa?.status))
    .toBe("registered");

  await page.getByRole("button", { name: "Sign out" }).click();
  await page.waitForURL(server.url);
  await expect(page).toHaveTitle(/Sign in/);
});

test("authenticated sessions survive a server restart", async () => {
  const dir = tempDir("naxui-web-restart-");
  let first;
  let second;
  try {
    first = await startAuth(dir);
    const start = await openSession(first);
    const authenticated = await login(first, start);
    const page = await pageFor(first, authenticated.cookie);
    const csrf = csrfFrom(page.html);
    const firstEvent = await event(first, authenticated.cookie, csrf);
    expect(firstEvent.status).toBe(200);
    expect(firstEvent.body).toContain("count 1");
    await first.stop();
    first = null;

    second = await startAuth(dir, false);
    const restored = await pageFor(second, authenticated.cookie);
    expect(restored.status).toBe(200);
    expect(restored.html).toContain("Signed in as <strong>alice</strong>");
    const afterRestart = await event(second, authenticated.cookie, csrf);
    expect(afterRestart.status).toBe(200);
    expect(afterRestart.body).toContain("count 1");
  } finally {
    if (first) await first.stop();
    if (second) await second.stop();
    removeTempDir(dir);
  }
});

test("restored sessions expire, normalize legacy rows, and honor caps", async () => {
  const dir = tempDir("naxui-web-restore-");
  let target;
  try {
    const now = Math.floor(Date.now() / 1000);
    await primeAuthDir(dir);
    writeUsers(dir, [USER]);
    const rows = [];
    for (let i = 0; i < 9; i += 1) {
      rows.push(
        sessionRow(
          hexToken(10 + i),
          hexToken(60 + i),
          USER,
          now - 900 + i * 10,
          now - 950,
        ),
      );
    }
    rows.push(sessionRow(hexToken(19), hexToken(69), USER, now - 5));
    rows.push(
      sessionRow(hexToken(20), hexToken(70), USER, now - 1900, now - 2000),
    );
    rows.push(
      sessionRow(hexToken(21), hexToken(71), USER, now - 1, now - 28801),
    );
    rows.push(
      sessionRow(hexToken(22), hexToken(72), "mallory", now - 1, now - 10),
    );
    rows.push(
      sessionRow(hexToken(23), hexToken(73), "", now - 100, now - 200),
    );
    rows.push(sessionRow(hexToken(24), hexToken(74), "", now - 50));
    rows.push([
      hexToken(25),
      hexToken(76),
      USER,
      String(now - 1),
      String(now - 100),
      "",
    ]);
    rows.push(["bad-token", hexToken(75), "-", String(now)]);
    writeSessions(dir, rows);

    target = await startAuth(dir, false);
    const restored = readSessionRows(dir);
    expect(restored.every((row) => row.length === 5)).toBe(true);

    const alice = rowsForUser(restored, USER);
    expect(alice.map((row) => row[0]).sort()).toEqual(
      Array.from({ length: 8 }, (_, index) => hexToken(12 + index)).sort(),
    );
    const legacy = alice.find((row) => row[0] === hexToken(19));
    expect(legacy[3]).toBe(String(now - 5));
    expect(legacy[4]).toBe(legacy[3]);

    const anonymous = rowsForUser(restored, "-");
    expect(anonymous.map((row) => row[0]).sort()).toEqual(
      [hexToken(23), hexToken(24)].sort(),
    );
    const legacyAnonymous = anonymous.find((row) => row[0] === hexToken(24));
    expect(legacyAnonymous[4]).toBe(legacyAnonymous[3]);

    for (const dropped of [
      hexToken(10),
      hexToken(11),
      hexToken(20),
      hexToken(21),
      hexToken(22),
      hexToken(25),
      "bad-token",
    ]) {
      expect(restored.some((row) => row[0] === dropped), dropped).toBe(false);
    }
  } finally {
    if (target) await target.stop();
    removeTempDir(dir);
  }
});

test("malformed trailing-tab user rows are rejected during restore", async () => {
  const dir = tempDir("naxui-web-bad-user-");
  let target;
  try {
    await primeAuthDir(dir);
    fs.writeFileSync(
      path.join(dir, "users.tsv"),
      ["naxui-web-users-v1", `${authUserRow("bob")}\t`].join("\n") + "\n",
      { mode: 0o600 },
    );
    target = await startAuth(dir, false);
    const anonymous = await openSession(target);
    const rejected = await login(target, anonymous, { username: "bob" });
    expect(rejected.status).toBe(401);
    expect(rejected.body).toContain("Invalid username or password");
  } finally {
    if (target) await target.stop();
    removeTempDir(dir);
  }
});

test("reserved anonymous sentinel username is rejected everywhere", async () => {
  const bootstrapDir = tempDir("naxui-web-reserved-bootstrap-");
  const dir = tempDir("naxui-web-reserved-user-");
  let target;
  try {
    await primeAuthDir(dir);
    await expect(
      startServer("web_auth", BIN_DIR, [], {
        env: {
          NAXUI_WEB_AUTH_DIR: bootstrapDir,
          NAXUI_WEB_BOOTSTRAP_USER: "-",
          NAXUI_WEB_BOOTSTRAP_PASSWORD: PASSWORD,
        },
      }),
    ).rejects.toThrow(/cannot be a single dash/);
    expect(fs.existsSync(path.join(bootstrapDir, "users.tsv"))).toBe(false);

    const now = Math.floor(Date.now() / 1000);
    writeUsers(dir, ["-", USER]);
    writeSessions(dir, [
      sessionRow(hexToken(100), hexToken(200), USER, now - 1, now - 100),
      sessionRow(hexToken(101), hexToken(201), "-", now - 1, now - 100),
    ]);
    target = await startAuth(dir, false);

    const restored = readSessionRows(dir);
    expect(rowsForUser(restored, USER).map((row) => row[0])).toEqual([
      hexToken(100),
    ]);
    expect(rowsForUser(restored, "-").map((row) => row[0])).toEqual([
      hexToken(101),
    ]);

    const anonymous = { cookie: hexToken(101), csrf: hexToken(201) };
    const rejected = await login(target, anonymous, { username: "-" });
    expect(rejected.status).toBe(401);
    expect(rejected.body).toContain("Invalid username or password");
    expect(rejected.setCookie).toBe("");
    const stillAnonymous = await pageFor(target, anonymous.cookie);
    expect(stillAnonymous.status).toBe(200);
    expect(stillAnonymous.html).toContain(
      '<h1 id="nax-login-title">Sign in</h1>',
    );
    expect(stillAnonymous.html).not.toContain("Signed in as <strong>-</strong>");

    const accepted = await login(target, anonymous, { username: USER });
    expect(accepted.status).toBe(303);
    expect(accepted.cookie).toMatch(/^[0-9a-f]{64}$/);
    const afterLogin = readSessionRows(dir);
    expect(rowsForUser(afterLogin, "-")).toEqual([]);
    const created = rowsForUser(afterLogin, USER).find(
      (row) => row[0] === accepted.cookie,
    );
    expect(created).toBeDefined();
    expect(created[2]).toBe(USER);
  } finally {
    if (target) await target.stop();
    removeTempDir(bootstrapDir);
    removeTempDir(dir);
  }
});

test("anonymous session flood never evicts authenticated sessions", async () => {
  const dir = tempDir("naxui-web-anon-flood-");
  let target;
  try {
    const now = Math.floor(Date.now() / 1000);
    await primeAuthDir(dir);
    writeUsers(dir, [USER]);
    const authTokens = Array.from({ length: 8 }, (_, index) =>
      hexToken(9000 + index),
    );
    const rows = authTokens.map((token, index) =>
      sessionRow(
        token,
        hexToken(9100 + index),
        USER,
        now - 1600 + index * 2,
        now - 1700 + index * 2,
      ),
    );
    const oldestAnonymous = hexToken(10000);
    const nextEvictedAnonymous = hexToken(10008);
    for (let i = 0; i < 512; i += 1) {
      rows.push(
        sessionRow(
          hexToken(10000 + i),
          hexToken(20000 + i),
          "",
          now - (512 - i) * 2,
          now - 800,
        ),
      );
    }
    writeSessions(dir, rows);

    target = await startAuth(dir, false);
    const restored = readSessionRows(dir);
    expect(restored).toHaveLength(512);
    expect(rowsForUser(restored, USER)).toHaveLength(8);
    for (const token of authTokens) {
      expect(restored.some((row) => row[0] === token)).toBe(true);
    }
    expect(restored.some((row) => row[0] === oldestAnonymous)).toBe(false);
    expect(restored.some((row) => row[0] === nextEvictedAnonymous)).toBe(true);

    const fresh = await openSession(target);
    const afterCreate = readSessionRows(dir);
    expect(afterCreate).toHaveLength(512);
    expect(rowsForUser(afterCreate, USER)).toHaveLength(8);
    for (const token of authTokens) {
      expect(afterCreate.some((row) => row[0] === token)).toBe(true);
    }
    expect(afterCreate.some((row) => row[0] === nextEvictedAnonymous)).toBe(false);
    expect(afterCreate.some((row) => row[0] === hexToken(10009))).toBe(true);
    expect(afterCreate.some((row) => row[0] === fresh.cookie)).toBe(true);

    const signedIn = await pageFor(target, authTokens[0]);
    expect(signedIn.status).toBe(200);
    expect(signedIn.html).toContain("Signed in as <strong>alice</strong>");
  } finally {
    if (target) await target.stop();
    removeTempDir(dir);
  }
});

test("full authenticated session cap rejects creation without evicting", async () => {
  const dir = tempDir("naxui-web-auth-full-");
  let target;
  try {
    const now = Math.floor(Date.now() / 1000);
    await primeAuthDir(dir);
    writeUsers(dir, [USER]);
    const rows = [];
    for (let i = 0; i < 513; i += 1) {
      rows.push(
        sessionRow(
          hexToken(12000 + i),
          hexToken(13000 + i),
          USER,
          now - 10,
          now - 100,
        ),
      );
    }
    writeSessions(dir, rows);

    target = await startAuth(dir, false, ["1800", "http", "300", "1000"]);
    const restored = readSessionRows(dir);
    expect(restored).toHaveLength(512);
    const restoredTokens = new Set(restored.map((row) => row[0]));
    expect(restoredTokens.has(hexToken(12000))).toBe(false);
    for (let i = 1; i < 513; i += 1) {
      expect(restoredTokens.has(hexToken(12000 + i))).toBe(true);
    }

    const overflow = await fetch(target.url);
    expect(overflow.status).toBe(503);
    expect(overflow.headers.get("set-cookie")).toBeFalsy();
    expect(await overflow.text()).toBe("session capacity exhausted");

    const afterOverflow = readSessionRows(dir);
    expect(afterOverflow).toHaveLength(512);
    expect(new Set(afterOverflow.map((row) => row[0]))).toEqual(restoredTokens);

    const signedIn = await pageFor(target, hexToken(12001));
    expect(signedIn.status).toBe(200);
    expect(signedIn.html).toContain("Signed in as <strong>alice</strong>");
  } finally {
    if (target) await target.stop();
    removeTempDir(dir);
  }
});

test("per-user cap evicts deterministically and login stays within cap", async () => {
  const dir = tempDir("naxui-web-cap-");
  let target;
  try {
    const now = Math.floor(Date.now() / 1000);
    await primeAuthDir(dir);
    writeUsers(dir, [USER, "bob"]);
    writeSessions(dir, [
      sessionRow(hexToken(101), hexToken(501), USER, now - 100, now - 250),
      sessionRow(hexToken(102), hexToken(502), USER, now - 100, now - 250),
      sessionRow(hexToken(103), hexToken(503), USER, now - 100, now - 200),
      sessionRow(hexToken(104), hexToken(504), USER, now - 500, now - 600),
      sessionRow(hexToken(105), hexToken(505), USER, now - 1, now - 400),
      sessionRow(hexToken(201), hexToken(601), "bob", now - 10, now - 20),
      sessionRow(hexToken(202), hexToken(602), "bob", now - 20, now - 60),
      sessionRow(hexToken(203), hexToken(603), "bob", now - 1, now - 400),
    ]);

    target = await startAuth(dir, false, ["1800", "http", "300", "2"]);
    const restored = readSessionRows(dir);
    expect(rowsForUser(restored, USER).map((row) => row[0]).sort()).toEqual(
      [hexToken(102), hexToken(103)].sort(),
    );
    expect(rowsForUser(restored, "bob").map((row) => row[0]).sort()).toEqual(
      [hexToken(201), hexToken(202)].sort(),
    );
    expect(restored.some((row) => row[0] === hexToken(105))).toBe(false);
    expect(restored.some((row) => row[0] === hexToken(203))).toBe(false);

    const anonymous = await openSession(target);
    const authenticated = await login(target, anonymous);
    expect(authenticated.status).toBe(303);
    expect(authenticated.cookie).toMatch(/^[0-9a-f]{64}$/);
    const loginMaxAge = Number(
      authenticated.setCookie.match(/Max-Age=(\d+)/)?.[1],
    );
    expect(loginMaxAge).toBeGreaterThanOrEqual(299);
    expect(loginMaxAge).toBeLessThanOrEqual(300);

    const afterLogin = readSessionRows(dir);
    const aliceAfter = rowsForUser(afterLogin, USER);
    expect(aliceAfter).toHaveLength(2);
    expect(aliceAfter.map((row) => row[0]).sort()).toEqual(
      [hexToken(103), authenticated.cookie].sort(),
    );
    expect(afterLogin.some((row) => row[0] === hexToken(102))).toBe(false);
    expect(rowsForUser(afterLogin, "bob").map((row) => row[0]).sort()).toEqual(
      [hexToken(201), hexToken(202)].sort(),
    );
    const created = aliceAfter.find((row) => row[0] === authenticated.cookie);
    expect(created).toHaveLength(5);
    expect(created[2]).toBe(USER);
    expect(Number(created[3])).toBeGreaterThanOrEqual(now);
    expect(Number(created[4])).toBeGreaterThanOrEqual(now);
  } finally {
    if (target) await target.stop();
    removeTempDir(dir);
  }
});

test("idle activity refreshes sessions and cookies without extending absolute expiry", async () => {
  const dir = tempDir("naxui-web-idle-");
  let first;
  let second;
  try {
    const now = Math.floor(Date.now() / 1000);
    await primeAuthDir(dir);
    writeUsers(dir, [USER]);
    const slidingToken = hexToken(301);
    const slidingCsrf = hexToken(401);
    const slidingLastSeen = now - 900;
    const slidingCreated = now - 950;
    const shortAbsoluteToken = hexToken(304);
    const shortAbsoluteCsrf = hexToken(404);
    const absoluteToken = hexToken(303);
    writeSessions(dir, [
      sessionRow(
        slidingToken,
        slidingCsrf,
        USER,
        slidingLastSeen,
        slidingCreated,
      ),
      sessionRow(
        hexToken(302),
        hexToken(402),
        USER,
        now - 1900,
        now - 2000,
      ),
      sessionRow(
        shortAbsoluteToken,
        shortAbsoluteCsrf,
        USER,
        now - 1,
        now - 28700,
      ),
      sessionRow(absoluteToken, hexToken(403), USER, now - 1, now - 28801),
    ]);

    first = await startAuth(dir, false);
    const bootRows = readSessionRows(dir);
    expect(bootRows.map((row) => row[0]).sort()).toEqual(
      [slidingToken, shortAbsoluteToken].sort(),
    );

    const initial = await pageFor(first, slidingToken);
    expect(initial.status).toBe(200);
    expect(initial.html).toContain("Signed in as <strong>alice</strong>");
    expect(initial.setCookie).toContain(`naxui_session=${slidingToken}`);
    expect(initial.setCookie).toContain("Max-Age=1800");

    const persistedRows = readSessionRows(dir);
    const persistedSliding = persistedRows.find(
      (row) => row[0] === slidingToken,
    );
    expect(persistedSliding).toBeDefined();
    expect(persistedSliding[3]).toBe(String(slidingLastSeen));
    expect(persistedSliding[4]).toBe(String(slidingCreated));

    const csrf = csrfFrom(initial.html);
    await new Promise((resolve) => setTimeout(resolve, 1100));
    const invalidEvent = await postForm(first, "/event", slidingToken, {
      csrf_token: csrf,
    });
    expect(invalidEvent.status).toBe(400);
    expect(invalidEvent.body).toBe("missing path");
    expect(invalidEvent.setCookie).toBe("");
    const afterFailure = readSessionRows(dir).find(
      (row) => row[0] === slidingToken,
    );
    expect(afterFailure[3]).toBe(persistedSliding[3]);

    const click = await event(first, slidingToken, csrf);
    expect(click.status).toBe(200);
    expect(click.body).toContain("count 1");
    expect(click.setCookie).toContain(`naxui_session=${slidingToken}`);
    expect(click.setCookie).toContain("Max-Age=1800");

    const shortPage = await pageFor(first, shortAbsoluteToken);
    expect(shortPage.status).toBe(200);
    expect(shortPage.html).toContain("Signed in as <strong>alice</strong>");
    expect(shortPage.setCookie).toContain(
      `naxui_session=${shortAbsoluteToken}`,
    );
    const shortMaxAge = Number(
      shortPage.setCookie.match(/Max-Age=(\d+)/)?.[1],
    );
    expect(shortMaxAge).toBeGreaterThan(0);
    expect(shortMaxAge).toBeLessThanOrEqual(100);

    const shortCsrf = csrfFrom(shortPage.html);
    const shortClick = await event(first, shortAbsoluteToken, shortCsrf);
    expect(shortClick.status).toBe(200);
    expect(shortClick.setCookie).toContain(
      `naxui_session=${shortAbsoluteToken}`,
    );
    const shortClickMaxAge = Number(
      shortClick.setCookie.match(/Max-Age=(\d+)/)?.[1],
    );
    expect(shortClickMaxAge).toBeGreaterThan(0);
    expect(shortClickMaxAge).toBeLessThanOrEqual(100);

    const absolutePage = await pageFor(first, absoluteToken);
    expect(absolutePage.status).toBe(200);
    expect(absolutePage.html).toContain('<h1 id="nax-login-title">Sign in</h1>');
    expect(absolutePage.setCookie).toContain("naxui_session=");
    expect(absolutePage.setCookie).not.toContain(absoluteToken);

    await first.stop();
    first = null;
    second = await startAuth(dir, false);
    const resumed = await pageFor(second, slidingToken);
    expect(resumed.status).toBe(200);
    expect(resumed.html).toContain("Signed in as <strong>alice</strong>");
    expect(resumed.setCookie).toContain(`naxui_session=${slidingToken}`);
    const resumedClick = await event(second, slidingToken, csrf);
    expect(resumedClick.status).toBe(200);
    expect(resumedClick.body).toContain("count 1");
  } finally {
    if (first) await first.stop();
    if (second) await second.stop();
    removeTempDir(dir);
  }
});

test("activity persistence is throttled and survives a restart", async () => {
  const dir = tempDir("naxui-web-throttle-");
  let first;
  let second;
  try {
    const now = Math.floor(Date.now() / 1000);
    await primeAuthDir(dir);
    writeUsers(dir, [USER]);
    const token = hexToken(801);
    const csrf = hexToken(901);
    const initialSeen = now - 1;
    const createdAt = now - 100;
    writeSessions(dir, [
      sessionRow(token, csrf, USER, initialSeen, createdAt),
    ]);

    first = await startAuth(dir, false, ["16", "http", "300", "2"]);
    const bootRows = readSessionRows(dir);
    expect(bootRows.find((row) => row[0] === token)[3]).toBe(
      String(initialSeen),
    );

    const initial = await pageFor(first, token);
    expect(initial.status).toBe(200);
    expect(initial.html).toContain("Signed in as <strong>alice</strong>");
    expect(initial.setCookie).toContain("Max-Age=16");

    const beforeFlush = readSessionRows(dir).find(
      (row) => row[0] === token,
    );
    expect(beforeFlush[3]).toBe(String(initialSeen));

    await new Promise((resolve) => setTimeout(resolve, 4200));
    const refreshed = await pageFor(first, token);
    expect(refreshed.status).toBe(200);
    expect(refreshed.html).toContain("Signed in as <strong>alice</strong>");
    expect(refreshed.setCookie).toContain(`naxui_session=${token}`);

    const afterFlush = readSessionRows(dir).find((row) => row[0] === token);
    expect(Number(afterFlush[3])).toBeGreaterThanOrEqual(initialSeen + 3);
    expect(afterFlush[4]).toBe(String(createdAt));

    await first.stop();
    first = null;
    second = await startAuth(dir, false, ["16", "http", "300", "2"]);
    const resumed = await pageFor(second, token);
    expect(resumed.status).toBe(200);
    expect(resumed.html).toContain("Signed in as <strong>alice</strong>");
  } finally {
    if (first) await first.stop();
    if (second) await second.stop();
    removeTempDir(dir);
  }
});

test("global session cap restores newest rows and evicts on creation", async () => {
  const dir = tempDir("naxui-web-global-cap-");
  let target;
  try {
    const now = Math.floor(Date.now() / 1000);
    await primeAuthDir(dir);
    writeUsers(dir, [USER]);
    const rows = [];
    for (let i = 0; i < 525; i += 1) {
      rows.push(
        sessionRow(
          hexToken(6000 + i),
          hexToken(7000 + i),
          "",
          now - (524 - i) * 3,
          now - 100,
        ),
      );
    }
    writeSessions(dir, rows);

    target = await startAuth(dir, false);
    const restored = readSessionRows(dir);
    expect(restored).toHaveLength(512);
    const restoredTokens = new Set(restored.map((row) => row[0]));
    for (let i = 0; i < 13; i += 1) {
      expect(restoredTokens.has(hexToken(6000 + i))).toBe(false);
    }
    for (let i = 13; i < 525; i += 1) {
      expect(restoredTokens.has(hexToken(6000 + i))).toBe(true);
    }

    const fresh = await openSession(target);
    expect(fresh.cookie).toMatch(/^[0-9a-f]{64}$/);
    const afterCreate = readSessionRows(dir);
    expect(afterCreate).toHaveLength(512);
    const tokens = new Set(afterCreate.map((row) => row[0]));
    expect(tokens.has(hexToken(6013))).toBe(false);
    expect(tokens.has(hexToken(6014))).toBe(true);
    expect(tokens.has(fresh.cookie)).toBe(true);
  } finally {
    if (target) await target.stop();
    removeTempDir(dir);
  }
});

test("users and sessions are private files with PBKDF2 password hashes", async () => {
  const usersPath = path.join(dataDir, "users.tsv");
  const sessionsPath = path.join(dataDir, "sessions.tsv");
  if (process.platform !== "win32") {
    expect(fs.statSync(dataDir).mode & 0o777).toBe(0o700);
    expect(fs.statSync(usersPath).mode & 0o777).toBe(0o600);
    expect(fs.statSync(sessionsPath).mode & 0o777).toBe(0o600);
  }

  const users = fs.readFileSync(usersPath, "utf8");
  expect(users).not.toContain(PASSWORD);
  const lines = users.trim().split("\n");
  expect(lines[0]).toBe("naxui-web-users-v1");
  const fields = lines.find((line) => line.startsWith(`${USER}\t`)).split("\t");
  expect(fields).toHaveLength(4);
  expect(fields[0]).toBe(USER);
  expect(Number(fields[1])).toBeGreaterThanOrEqual(ITERATIONS);
  expect(fields[2]).toMatch(/^[0-9a-f]{32}$/);
  expect(fields[3]).toMatch(/^[0-9a-f]{64}$/);

  const derived = crypto.pbkdf2Sync(
    PASSWORD,
    Buffer.from(fields[2], "hex"),
    Number(fields[1]),
    32,
    "sha256",
  );
  expect(derived.toString("hex")).toBe(fields[3]);
  expect(fs.readFileSync(sessionsPath, "utf8")).not.toContain(PASSWORD);
});
