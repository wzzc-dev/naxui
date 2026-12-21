# NaxUI Web Backend Threat Model

Status: P0-7 implemented, reviewed against `web/web.n`, `web/html/html.n`,
`web/secure_private.n`, `web/secure_private.windows_amd64.n`, and
`web/win32_secure.c` on main `21a014e` plus the CSP nonce branch
(2026-12-14).

## 1. Scope and deployment assumptions

NaxUI's Web target is a server-rendered HTTP application with a small
JavaScript event/patch client, optional PWA assets, and an authenticated mode
that persists users and sessions under a data directory.

The supported production shape is:

- NaxUI listens on loopback by default (`web_bind_addr()` returns
  `127.0.0.1` unless `NAXUI_WEB_BIND_ADDR` is explicitly set).
- TLS is terminated by a reverse proxy. The backend itself speaks HTTP.
- The browser, reverse proxy, and local data directory are outside NaxUI's
  trust boundary; the backend treats every request header, form value and
  asset path as untrusted.
- `NAXUI_WEB_SECURE_COOKIE`/the caller's `secure_cookie` flag is enabled when
  the public origin is HTTPS.

Out of scope for this document: native desktop backends, the WebView typed
bridge (covered by `tests/webview_ipc/bridge_security_test.c`), OS-level file
ACLs (see `docs/security/windows-acl.md`), and third-party dependency CVEs.

## 2. Assets

| Asset | Where it lives | Impact if compromised |
|---|---|---|
| Session token | `naxui_session` cookie; `sessions` map / `sessions.tsv` | Session takeover, state-changing event injection |
| CSRF token | `naxui-csrf-token` meta tag and `X-CSRF-Token` / form field | Cross-origin state change if both cookie and token leak |
| Password hash | `users.tsv` (`PBKDF2-SHA256`, 120000 iterations) | Offline password cracking |
| Rendered DOM | `render_root()` / `page_with_csrf()` output | XSS, data exfiltration, UI spoofing |
| Static assets | allowlisted `assets/`, `examples/`, `packaging/icons/` paths | Path traversal or content-type confusion |
| Server availability | one process, `MAX_SESSIONS = 512` and per-user authenticated cap `8` | DoS through session churn or expensive requests |

## 3. Trust boundaries and data flow

```
browser / reverse proxy
        |
        | HTTP request (Host, Origin, Referer, Cookie, body)
        v
  http.server() routes in web/web.n
        |
        +--> request_same_origin() + CSRF check (state-changing POSTs)
        +--> session map guarded by co.mutex
        +--> UI event dispatch -> render_root()/page_with_csrf()
        +--> asset allowlist -> filesystem read
        |
        v
  response headers + escaped HTML + patch payload
```

The security boundary is the HTTP handler. No request string is concatenated
into HTML without going through `html.escape()`; asset paths are normalized by
an allowlist rather than by filesystem canonicalization.

## 4. Threats and current mitigations

### 4.1 Cross-site scripting (XSS)

**Attack:** user-controlled text, tooltip labels, rich-editor runs, Markdown,
or SVG content reaches the DOM as markup.

**Current mitigations:**

- `web/html/html.n` routes text through `escape()` (`&`, `<`, `>`, `"`, `'`)
  and escapes rich-text/newline output before emitting spans.
- `page_with_csrf()` escapes the title and CSRF token before placing them in
  `<title>` and `<meta content="...">`.
- SVG is a bounded, non-executable subset: active elements/attributes,
  external `href`/`src`, entities and DOCTYPE are rejected in `core/svg.n`.
- Markdown is rendered as NaxUI nodes, not raw HTML; the fuzz corpus asserts
  that user text containing `<script>` is escaped.
- Every full HTML response generates a fresh 32-byte nonce and emits it on the
  base `<style>`, the dynamic `<style data-naxui-dynamic="1">`, and the client
  `<script>`. `csp_policy()` uses the same nonce in `style-src` and
  `script-src`; no `'unsafe-inline'` remains in either directive.
- Per-node presentation is emitted as `data-nax-style="N"` markers plus
  `#naxui-root [data-nax-style="N"]{…}` rules in the nonced dynamic
  stylesheet, so no `style="…"` attribute reaches the DOM. Runtime
  tooltip/popover positioning appends its rules to the same nonced sheet.
- `style-src-attr 'none'` blocks style attributes entirely.
- `script-src-attr 'none'` blocks inline event handlers. Image error fallback
  is installed through a capture-phase `error` listener instead of
  `onerror="..."`.
- The CSP also sets `default-src 'self'`, `frame-ancestors 'none'`,
  `object-src 'none'`, `base-uri 'none'`, and `form-action 'self'`.

**Residual risk:** the attribute-based style channel is closed:
`style-src-attr 'none'`, and the renderer no longer emits `style="..."` (the
marker/rule split is enforced by `tests/smoke/web_smoke.sh` and the serializer
suite). Presentation is still driven by server-generated CSS, so a compromised
theme token could change appearance, but an HTML injection that survives
escaping cannot add style attributes or event handlers.

### 4.2 Cross-site request forgery (CSRF)

**Attack:** a third-party page submits a state-changing POST using the
victim's session cookie.

**Current mitigations:**

- `request_same_origin()` validates `Origin` or `Referer` against the request
  authority when present; malformed or cross-origin values are rejected.
- `authorize_post()` / `authorize()` require the per-session CSRF token from
  `X-CSRF-Token` or `csrf_token`, and compare it after validating the session.
- Session cookies are `HttpOnly; SameSite=Lax`, with `Secure` on HTTPS
  deployments.
- Login, logout, reset and event routes all go through the same authorization
  helper.

**Residual risk:** non-browser clients that omit both `Origin` and `Referer`
are allowed to reach the CSRF-token check; this is intentional because they
still need the token. A compromised same-origin script bypasses CSRF by
design.

### 4.3 Session fixation and token handling

**Attack:** an attacker fixes a known session token, or reuses a token after
logout/expiry.

**Current mitigations:**

- Tokens are generated with `TOKEN_BYTES = 32` random bytes and validated as
  hex before lookup.
- Login deletes the pre-auth session and creates a fresh authenticated one;
  logout deletes the session and issues a new anonymous session.
- Sessions enforce both an idle timeout (`DEFAULT_SESSION_TTL_SECS = 1800`)
  and an absolute timeout (`DEFAULT_SESSION_ABSOLUTE_TTL_SECS = 28800`), both
  configurable. Activity refreshes `last_seen` and the browser cookie, but
  never extends `created_at`; cookie `Max-Age` is bounded by the smaller of
  idle TTL and absolute remaining time.
- Authenticated sessions are capped at
  `DEFAULT_MAX_SESSIONS_PER_USER = 8` per non-empty username. The global map
  is capped at `MAX_SESSIONS = 512`. Oldest eviction is deterministic by
  `last_seen`, then `created_at`, then token bytes. Startup restore trims
  anonymous rows first; if more than 512 authenticated rows were persisted, it
  retains the newest 512 authenticated rows to enforce the hard storage cap.
  Runtime creation selects the oldest anonymous session for global-cap
  eviction and never evicts an authenticated session; when all 512 slots are
  authenticated, creation returns `503 session capacity exhausted` without
  mutating active rows. A single dash is reserved as the anonymous persisted
  sentinel and is not a valid username.
- Authenticated sessions are persisted atomically with `0600`/`0700`
  permissions on POSIX (`ensure_private_dir`, `write_private_file`). The row
  format is `token\tcsrf\tusername-or-\tlast_seen\tcreated_at`; legacy 4-field
  rows are accepted with `created_at = last_seen`. Invalid rows and rows for
  unknown users are dropped on restore, caps are trimmed, and normalized rows
  are persisted immediately. Session creation, deletion, expiry, and cap
  trimming also persist immediately; idle activity updates memory and the
  cookie each request and flushes the map at most once per
  `clamp(idle TTL / 4, 1, 60)` seconds. A crash may lose at most one throttle
  window of idle-refresh timestamps. On Windows the same functions use a
  protected DACL granting
  only the process user, `LOCAL SYSTEM`, and `BUILTIN\Administrators`; inherited
  `Users` grants are replaced, temporary files are created with the DACL, and a
  second standard local user is denied in the Windows NTFS CI test.

**Residual risk:** token rotation happens only on login, logout, and
`/session/reset`; there is no general privilege-change hook. Password or role
changes must explicitly invalidate or rotate the user's sessions.

### 4.4 Authentication brute force

**Attack:** repeated guesses against `/login`.

**Current mitigations:**

- PBKDF2-SHA256 with 120000 iterations and per-user random salt.
- Unknown usernames run a decoy PBKDF2 derivation so response timing is not a
  simple username oracle.
- Login errors are generic (`Invalid username or password`).

**Residual risk:** there is no per-IP/per-user rate limit, lockout, or
backoff. A public deployment should add a reverse-proxy rate limit now and a
backend attempt counter in P1.

### 4.5 Path traversal and asset confusion

**Attack:** `/asset?path=../../etc/passwd` or a non-image file with an image
extension.

**Current mitigations:**

- `valid_asset_path()` rejects empty/absolute paths, trailing `/`, any `..`,
  `\`, `:` and NUL, and only allows `assets/`, `examples/` and
  `packaging/icons/` prefixes.
- `asset_content_type()` only serves `.png`, `.jpg` and `.jpeg`; every other
  path returns 404.
- `X-Content-Type-Options: nosniff` is set on every response.

**Residual risk:** the allowlist trusts those directories not to contain
user-uploaded or symlinked content; packaging should keep them read-only.

### 4.6 Header/response splitting and origin confusion

**Current mitigations:**

- Security headers are set centrally in `common_security_headers()`,
  `no_store_headers()` and `web_security_headers()`.
- `Host`, `Origin` and `Referer` parsing is bounded by the authority parser;
  cross-origin or malformed values fail closed.
- `Vary: Cookie` and `Cache-Control: no-store` are applied to session pages.

**Residual risk:** the reverse proxy must not overwrite `Host`/`Origin`
ambiguously, and must terminate TLS consistently with the configured
`expected_scheme`. Add a proxy integration test in P1.

### 4.7 Denial of service

**Current mitigations:**

- `MAX_SESSIONS = 512` bounds the session map and
  `DEFAULT_MAX_SESSIONS_PER_USER = 8` bounds authenticated sessions per user;
  expired entries are purged on lookup/create and trimmed on restore. Global
  creation evicts anonymous sessions only and refuses overflow without
  evicting authenticated sessions.
- UI state is per-session and the event path rejects missing paths and
  unauthorized requests before dispatch.
- Asset size is bounded by what the allowlisted files contain; there is no
  request-body limit visible in `web/web.n`, so body-size enforcement depends
  on the HTTP server/runtime.

**Residual risk:** anonymous-session floods still consume global slots and
repeatedly evict anonymous sessions; a full authenticated map refuses new
anonymous/login sessions with 503 until slots expire or free. There is no
application-level session creation rate limit; an external reverse proxy
should bound request rates before public exposure. The HTTP runtime's
request-body and header limits are also not asserted by this repository. Add
an explicit body-size limit and a slowloris test at the server layer before
exposing the backend beyond loopback.

### 4.8 Logging and diagnostics

The native C/Objective-C/Win32 layers now use `native/diagnostics.c` for
levelled logging and best-effort crash reports. Web code continues to use
`println` for startup and bind diagnostics. Logs must never include session
tokens, CSRF tokens or password material; current startup logs only include
paths, addresses and usernames.

## 5. Security invariants worth testing

1. A text node containing `<script>` or `onerror=` never appears unescaped in
   `render_root()` or `page_with_csrf()`.
2. A cross-origin or malformed `Origin`/`Referer` cannot reach a state-changing
   handler, even with a valid CSRF token.
3. Missing/expired session cookies cannot mutate per-session state.
4. `/asset` rejects `..`, absolute paths, backslashes, non-image extensions and
   unknown prefixes.
5. Logout/login always emits a fresh token and deletes the previous session.
6. `MAX_SESSIONS` and per-user cap eviction never leave maps above their caps;
   a full authenticated map refuses creation without mutating rows, and an
   anonymous flood evicts anonymous sessions only.
7. Activity cannot extend absolute expiry; lifecycle changes persist immediately
   and idle refresh persists at a bounded throttle.
8. A full HTML response has matching per-response nonces on every `<style>`
   and `<script>`, and no inline script handler.
9. A strict-CSP browser accepts the initial and patched dynamic stylesheet
   without a console violation.

The deterministic corpus in `tests/fuzz/fuzz.n` covers invariant 1 for
markdown/rich text/HTML and the SVG fail-closed cases. Invariants 2-7 remain
covered by `tests/web/e2e` and `tests/suite_core`; proxy-level tests should
extend the Origin/Referer/TLS integration coverage.

## 6. Recommended P1 follow-ups

- Keep the `data-nax-style` marker/nonced-rule contract enforced by
  `tests/smoke/web_smoke.sh` and the serializer suite when new renderers are
  added; `style-src-attr 'none'` is now unconditional.
- Add login rate limiting and lockout/backoff.
- Add explicit request-body and header size limits in the HTTP server, plus a
  slowloris regression test.
- Add an operational session invalidation hook for privilege changes
  (password/role updates), rotating or deleting that user's sessions.
- Add a reverse-proxy integration test for `Host`/`Origin`/TLS termination.
- Run an external XSS/CSRF review against `web/html/html.n` and the JS patch
  client before a public deployment.
