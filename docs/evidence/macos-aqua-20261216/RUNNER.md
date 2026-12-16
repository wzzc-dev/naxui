# macOS Aqua self-hosted runner setup

Status: this change lands the runner workflow and gate only. As of
2026-12-16, `wzzc-dev/naxui` has no registered self-hosted runner, so there is
no macOS measurement in this evidence directory.

The gate measures native windows, so it requires a display-backed Aqua session.
A system daemon, SSH-only service, or headless CI process is not sufficient.

## Prerequisites

- Apple Silicon Mac running a current macOS release, with Xcode command-line
  tools installed (`xcode-select --install`).
- Homebrew and network access to GitHub, Homebrew, and the pinned Nax and MyGo
  downloads.
- A logged-in desktop user. Keep the display connected and the console
  unlocked for the run. `caffeinate -di` prevents idle and display sleep during
  measurement, but it cannot unlock a locked console.
- Repository administration access to create a self-hosted runner token.

The campaign treats repository access as private and trusted-only. At the time
of this setup, `gh repo view wzzc-dev/naxui --json visibility` reports
`PUBLIC`; verify and correct the repository visibility before registering a
runner. Register the runner only for this repository, do not attach it to
forks or untrusted pull requests, and measure only trusted branches. Remove
the runner after the campaign.

## Register an ephemeral runner

Download the current macOS arm64 runner archive from the official
`actions/runner` release page:

```sh
RUNNER_VERSION="$(gh api repos/actions/runner/releases/latest \
  --jq .tag_name | sed 's/^v//')"
mkdir -p "$HOME/actions-runner"
cd "$HOME/actions-runner"
curl -fL -o "actions-runner-osx-arm64-${RUNNER_VERSION}.tar.gz" \
  "https://github.com/actions/runner/releases/download/v${RUNNER_VERSION}/actions-runner-osx-arm64-${RUNNER_VERSION}.tar.gz"
tar xzf "actions-runner-osx-arm64-${RUNNER_VERSION}.tar.gz"
```

In the repository's **Settings > Actions > Runners > New self-hosted runner**
page, choose macOS and copy the generated registration token, or create a
short-lived token from an admin shell:

```sh
RUNNER_TOKEN="$(gh api -X POST \
  repos/wzzc-dev/naxui/actions/runners/registration-token --jq .token)"
```

Never commit the token or put it in a plist. Configure the runner as ephemeral
and label it exactly for this workflow:

```sh
cd "$HOME/actions-runner"
./config.sh \
  --url "https://github.com/wzzc-dev/naxui" \
  --token "$RUNNER_TOKEN" \
  --name "macos-aqua" \
  --labels "macOS,aqua" \
  --work "$HOME/actions-runner/_work" \
  --unattended \
  --replace \
  --ephemeral
```

`--ephemeral` means the runner accepts one job, removes its registration, and
exits. Register a fresh runner for each campaign or repeated measurement.

## Run it in the GUI session

Do not install this as a system LaunchDaemon and do not use `sudo` for the
runner process. Create a user LaunchAgent in the logged-in Aqua session:

```sh
mkdir -p "$HOME/Library/LaunchAgents" "$HOME/Library/Logs/naxui-aqua-runner"
cat > "$HOME/Library/LaunchAgents/com.naxui.macos-aqua-runner.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" \
"http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key>
  <string>com.naxui.macos-aqua-runner</string>
  <key>ProgramArguments</key>
  <array>
    <string>/bin/bash</string>
    <string>-lc</string>
    <string>exec "$HOME/actions-runner/run.sh"</string>
  </array>
  <key>RunAtLoad</key>
  <true/>
  <key>LimitLoadToSessionType</key>
  <array>
    <string>Aqua</string>
  </array>
  <key>StandardOutPath</key>
  <string>$HOME/Library/Logs/naxui-aqua-runner/runner.out.log</string>
  <key>StandardErrPath</key>
  <string>$HOME/Library/Logs/naxui-aqua-runner/runner.err.log</string>
</dict>
</plist>
EOF
plutil -lint "$HOME/Library/LaunchAgents/com.naxui.macos-aqua-runner.plist"
```

Load the agent into the current user's GUI launchd domain, not the system
domain:

```sh
launchctl bootout "gui/$(id -u)" \
  "$HOME/Library/LaunchAgents/com.naxui.macos-aqua-runner.plist" 2>/dev/null || true
launchctl bootstrap "gui/$(id -u)" \
  "$HOME/Library/LaunchAgents/com.naxui.macos-aqua-runner.plist"
launchctl kickstart -k "gui/$(id -u)/com.naxui.macos-aqua-runner"
```

Verify that the shell is in an Aqua session with WindowServer and an attached
display before dispatching a job:

```sh
launchctl managername
launchctl print "gui/$(id -u)" >/dev/null
pgrep -x WindowServer
system_profiler SPDisplaysDataType
```

The workflow repeats these checks and fails with a headless/session error if
the runner is not in a logged-in Aqua session.

## Dispatch and remove

After the workflow exists on the default branch, dispatch it by hand. There is
no `pull_request` trigger and it is not a required check:

```sh
gh workflow run macos-aqua.yml --ref main \
  -f ref=main -f runs=3 -f warmup=20 -f frames=120
```

The workflow uploads `results.json`, `naxui-benchmark.log`,
`runner-console.log`, `machine-info.txt`, display/session files, and the
comparison summaries under `test-results/macos-aqua/`.

After the campaign, stop and remove the ephemeral runner:

```sh
launchctl bootout "gui/$(id -u)" \
  "$HOME/Library/LaunchAgents/com.naxui.macos-aqua-runner.plist" 2>/dev/null || true
rm -f "$HOME/Library/LaunchAgents/com.naxui.macos-aqua-runner.plist"
cd "$HOME/actions-runner" && ./config.sh remove --token "$RUNNER_TOKEN"
```

The ephemeral job normally removes itself after one run; the final `remove`
command is for a runner that has not accepted a job yet.

## Public-repository risk

`wzzc-dev/naxui` is currently public, and a self-hosted runner on a public
repository can be selected by a workflow file introduced by an untrusted pull
request. Keep the runner registered only for the measurement window:

- In **Settings > Actions > General**, set *Fork pull request workflows from
  outside collaborators* to **Require approval for all outside collaborators**
  (or disable fork pull-request workflows) for the whole window.
- Do not leave the runner registered between campaigns. Use `--ephemeral`,
  dispatch one trusted job, collect the artifacts, and remove the runner as
  shown above.
- Before dispatching, check that no untrusted PR workflow is queued and that
  the repository has no pending `pull_request` run that could claim the
  `macOS,aqua` labels.
- Use a dedicated label set (`macOS,aqua`) and never add these labels to a
  workflow that runs on `pull_request` or `pull_request_target`.
- Prefer making the repository private before a long-lived runner is attached;
  if it stays public, treat each measurement as a one-shot trusted operation.
