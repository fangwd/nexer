# Nexer

Nexer starts and manages a development environment or server stack with one
command. You describe your apps in one config file; Nexer starts them in
dependency order, waits until each is ready, can restart them when they fail,
captures their logs, and lets you control everything from a browser console,
the CLI, or an HTTP API. Optional proxies start an app when the first client
connects and fail over between upstreams.

- [Build](#build)
- [Quick start](#quick-start)
- [Running Nexer](#running-nexer)
- [The browser console](#the-browser-console)
- [Commands](#commands)
- [Groups](#groups)
- [Configuration](#configuration)
- [Proxies](#proxies)
- [HTTP API and security](#http-api-and-security)
- [Install and run at boot](#install-and-run-at-boot)
- [Development](#development)

## Build

You need C++17, CMake 3.26+, libcurl and SQLite development libraries, Git,
npm, and make. The first build downloads libuv, llhttp, and jsini.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target nexer
```

The binary is `./build/nexer`. The examples below write `nexer`.

## Quick start

**1. Write a config.** Create `nexer.conf` beside your `api/` and `web/`
projects. This example assumes `npm run dev` listens on port 3001 for the API
and 3000 for the web app, and that `nc` is installed for the readiness checks:

```json
{
  "admin": { "enabled": true, "bind": "127.0.0.1", "port": 8301 },
  "apps": [
    {
      "name": "api",
      "command": { "file": "npm", "args": ["run", "dev"], "cwd": "./api" },
      "checker": { "file": "nc", "args": ["-z", "127.0.0.1", "3001"], "timeout": 1000 },
      "max_start_time": 60000
    },
    {
      "name": "web",
      "command": { "file": "npm", "args": ["run", "dev"], "cwd": "./web" },
      "checker": { "file": "nc", "args": ["-z", "127.0.0.1", "3000"], "timeout": 1000 },
      "depends_on": ["api"],
      "auto_start": true,
      "max_start_time": 60000
    }
  ]
}
```

**2. Set an admin token.** The console, the CLI controls and the HTTP API all
use it. Set the same value in every terminal you run `nexer` from:

```bash
export NEXER_ADMIN_TOKEN='replace-with-your-secret'
```

**3. Check the config and start.**

```bash
nexer validate
nexer --web
```

Nexer starts in the background, starts `api`, then `web` once `api` is ready,
and opens the [console](#the-browser-console) in a browser tab. From there you
can watch the logs and start, stop and restart apps.

See [nexer.conf.example](nexer.conf.example) for a Docker Compose/PostgreSQL
example. Adjust project paths, commands, and ports before using either config.

## Running Nexer

There are three ways to start an instance. Each starts the `auto_start` apps
and their dependencies.

| Command | Behavior |
| --- | --- |
| `nexer` | Runs in the foreground. |
| `nexer --daemon` (`-d`) | Returns once startup succeeds and keeps running in the background. |
| `nexer --web` (`-w`) | Runs in the background unless an instance is already running, then opens the console. |

`nexer start <app>` also starts a background instance when none is running.

**In the foreground**, Ctrl-C, SIGTERM or SIGHUP shuts down the processes Nexer
owns and their descendants. If Nexer is killed outright (`kill -9`) or crashes,
a helper process terminates them instead.

**In the background**, output from Nexer and its apps goes to `logger.file`,
and is discarded if that is unset. Stop the instance with `nexer shutdown` or
from the console.

**Startup failures** clean up and exit 1. With `--daemon`, an interrupt before
startup succeeds does the same.

**One instance per config.** A second instance using the same config is
rejected.

**Which config.** Use `--config /path/to/nexer.conf` (`-c`) **before** the
command. Otherwise Nexer searches `./nexer.conf`, then
`$XDG_CONFIG_HOME/nexer/nexer.conf`, then `$HOME/.config/nexer/nexer.conf` on
Unix.

## The browser console

`nexer --web` opens the console in a browser tab. In it you can:

- see the state of every app, updated as it changes;
- see what depends on what in a map, shown with the Map button: each app sits
  to the right of the apps it needs, and a dashed line joins apps that
  [conflict](#conflicts);
- start, stop and restart an app or a [group](#groups);
- shut the instance down (run `nexer --web` to start it again);
- follow the logs of every app in one view;
- show only the logs of one app or group by choosing it in the header, or
  clicking it in the list or the map. Hold Shift, Ctrl or Command while
  clicking to add or remove one instead;
- search the logs by text or regular expression;
- scroll back with the mouse or Page Up and Page Down. The view keeps to the
  latest line until you scroll up.

`nexer logs <app> --web` opens the console showing only the logs of that app or
group. It needs a running instance.

Things to know:

- **Log history.** The console shows what the instance still holds in memory
  (`admin.logs.max_tail_lines` lines per app, 5000 by default, since the app
  last started) and everything that arrives while the tab is open.
- **The token.** The tab receives the admin token in its address, after the
  `#`, and keeps it for that tab only. If you open
  `http://127.0.0.1:<admin port>/admin/ui` yourself, the page asks for the
  token.
- **Which browser.** The tab is opened with `$BROWSER` when it is set, and
  otherwise with the desktop's default browser.

## Commands

Controls talk to the running instance through the admin listener, so the config
needs `admin.enabled` and the terminal needs the same `NEXER_ADMIN_TOKEN`.

| Command | What it does |
| --- | --- |
| `nexer validate` | Parses and validates the config. Starts nothing. |
| `nexer running` | Exits 0 while an instance runs for the config, 1 if not. |
| `nexer status` | Shows the state of every app. |
| `nexer logs <app>` | Prints the captured output of an app. `--follow` (`-f`) keeps printing new lines. |
| `nexer start <app>` | Starts an app and the apps it depends on. |
| `nexer stop <app>` | Stops an app. |
| `nexer restart <app>` | Restarts an app. |
| `nexer shutdown` | Stops every app and the instance. |

- **`--wait`** on `start`, `stop` and `restart` waits for the result and exits
  nonzero on failure. On `shutdown` it returns once the instance has exited.
- **`start` needs no running instance.** Without one it first starts Nexer in
  the background, as `nexer --daemon` does. If an instance is shutting down, it
  waits for that one to exit and then starts a new one.
- **A deliberate stop sticks.** After `nexer stop <app>`, automatic restarts
  and proxy-triggered starts of that app are blocked until an explicit start or
  restart.

```bash
nexer status
nexer logs web --follow
nexer start api --wait
nexer stop api --wait
nexer restart api --wait
nexer shutdown --wait
```

## Groups

A root `groups` section names sets of apps:

```json
{ "groups": { "site": ["web", "api"], "mocked": ["web", "api-mock"] } }
```

`logs`, `start`, `stop` and `restart` take a group wherever they take an app:

- `nexer start site --wait` starts both apps with their dependencies, each app
  after the ones it depends on.
- `nexer stop site` stops the two in the reverse order, and leaves their
  dependencies running.
- `nexer logs site --follow` prints both logs as one, each line under its
  app's name.

An app can be in several groups. A group cannot share an app's name.

## Configuration

Configs accept ordinary JSON and relaxed JSON syntax. The root sections are
`apps`, `groups`, `admin`, `proxies`, `logger`, `http`, and `forwarder`; only
`apps` is covered in full here. See the
[configuration types](runtime/include/nexer/runtime/config.h) for the rest.

### App fields

| Field | Purpose |
| --- | --- |
| `name` | The name used by commands, `depends_on`, `conflicts`, groups and proxies. |
| `type` | `service` (default), `task` or `external`. See [App types](#app-types). |
| `command` | Executable `file`, argument array `args`, working directory `cwd`, and `env: ["KEY=value"]`. |
| `auto_start` | Start this app and its dependencies when Nexer runs. Defaults to false. |
| `depends_on` | Apps that must be ready first. `preamble` is an alias; use one spelling per app. |
| `conflicts` | Apps that cannot run beside this one. See [Conflicts](#conflicts). |
| `checker` | Command whose zero exit means the app is ready. |
| `max_start_time` | How long to keep checking readiness, in milliseconds. Defaults to 0 (unlimited). |
| `restart` | `policy`: `never` (default), `on_failure`, or `always`. See [Restarts and timeouts](#restarts-and-timeouts). |
| `logs` | Optional `stdout_file` / `stderr_file`, `max_bytes` (default 10 MiB), and `max_files` (default 5 rotated copies). |

### App types

| `type` | Behavior |
| --- | --- |
| `service` (default) | A process Nexer supervises. Ready after its checker passes, or immediately after spawning when it has no checker. |
| `task` | A command that runs to completion. Nexer waits for a zero exit, and a completed task satisfies dependencies. An explicit start or restart reruns it. No checker or automatic restart. |
| `external` | A resource such as a container, which Nexer checks and starts but does not run itself. Requires a checker. An optional `stop_command` stops resources this run started. No automatic restart. |

### Readiness checks

- Checkers run when an app is started or required, not continuously.
- If the first check already passes, the app is not launched. A resource found
  running this way is not adopted: Nexer does not stop it.

### Conflicts

`conflicts` lists apps that cannot run beside this one, such as two that
listen on the same port. It works both ways: naming it on one app is enough.

- `nexer start` or `restart` of an app first stops the apps it conflicts with,
  as `nexer stop` would, once the new app's dependencies are ready.
- A proxy or a dependant never displaces a running app: its start fails while
  the conflicting app is active.
- Apps that start together cannot conflict: an app and its dependencies, the
  `auto_start` apps, or the members of a group. Such a config is rejected.

### Restarts and timeouts

All timeouts are in milliseconds.

- Root `startup_timeout_ms` limits startup. It defaults to 180000; 0 disables
  the deadline.
- Automatic restarts default to five retries per 60000 ms, with the delay
  doubling from 1000 ms up to 30000 ms. Change these with
  `restart.max_retries`, `window_ms`, `delay_ms`, and `max_delay_ms`.
- Once the retries are used up, the app stays down until an explicit start or
  restart.

### Paths and environment

- Relative paths resolve against the config's directory.
- A relative executable path containing `/` resolves against its command's
  `cwd` when that is set.
- `env` entries replace inherited values.

### Logs

- The recent output of each app and the audit history are kept in memory.
- App output can also go to rotating files through the app's `logs` field.
  Create the log directories beforehand. Files append across restarts and
  rotate at the configured size.

## Proxies

A proxy listens on a port and forwards each client to an app, starting the app
first if needed. This one starts `web` when the first client connects to port
8080:

```json
{
  "proxies": [
    { "listen": 8080, "upstreams": [{ "host": "127.0.0.1", "port": 3000, "app": "web" }] }
  ]
}
```

A proxy listens on `bind` (default `127.0.0.1`) and `listen`.

### How an upstream is chosen

1. Each client is connected to the first usable entry of `upstreams`. Entries
   whose `app` is not ready are skipped.
2. When none connects, each app is required in order, which starts it if
   needed. So `nexer stop <app>` moves new connections to the next upstream.

Checkers are not re-run for every connection. An app is required again, which
re-runs its checker, only when no upstream served the client and the app's own
upstream failed to connect or stalled the SOCKS handshake. Then:

- If the checker fails, the app restarts under its `restart` policy and the
  waiting client is served by the new instance.
- If the checker passes, a stalled upstream is not retried.

An app that hangs but still accepts connections keeps receiving clients.

Each upstream has a `connect_timeout` (default 30000 ms). A lower value fails
over faster.

### Protocols

| `protocol` | Behavior |
| --- | --- |
| `tcp` (default) | Forwards bytes as-is. |
| `http+socks` | Serves HTTP proxy clients (CONNECT and `http://` requests) over SOCKS5 upstreams without authentication, such as `ssh -D` or Tor. |

With `http+socks`:

- An upstream that refuses the handshake, or stalls it for its
  `connect_timeout`, is skipped.
- A client that sends no request within 10 s is disconnected.
- SOCKS clients are passed through, so the upstream must speak their version
  (`ssh -D` speaks 4, 4a and 5).
- A forwarded `http://` connection carries one request. Anything sent after it
  is dropped.

### Example: two SSH tunnels with failover

```json
{
  "apps": [
    {
      "name": "tunnel-a",
      "command": { "file": "ssh", "args": ["-N", "-D", "127.0.0.1:1080",
        "-o", "BatchMode=yes", "-o", "ExitOnForwardFailure=yes",
        "-o", "ServerAliveInterval=5", "-o", "ServerAliveCountMax=2",
        "user@host-a"] },
      "checker": { "file": "nc", "args": ["-z", "127.0.0.1", "1080"] },
      "auto_start": true,
      "restart": { "policy": "on_failure", "max_retries": 10 }
    },
    {
      "name": "tunnel-b",
      "command": { "file": "ssh", "args": ["-N", "-D", "127.0.0.1:1081",
        "-o", "BatchMode=yes", "-o", "ExitOnForwardFailure=yes",
        "-o", "ServerAliveInterval=5", "-o", "ServerAliveCountMax=2",
        "user@host-b"] },
      "checker": { "file": "nc", "args": ["-z", "127.0.0.1", "1081"] },
      "auto_start": true,
      "restart": { "policy": "on_failure", "max_retries": 10 }
    }
  ],
  "proxies": [
    {
      "listen": 9080,
      "protocol": "http+socks",
      "upstreams": [
        { "host": "127.0.0.1", "port": 1080, "app": "tunnel-a" },
        { "host": "127.0.0.1", "port": 1081, "app": "tunnel-b" }
      ]
    }
  ]
}
```

Run it with `nexer -d` and point clients at it, for example
`HTTPS_PROXY=http://127.0.0.1:9080` or
`curl --socks5-hostname 127.0.0.1:9080`.

### Example: Tor

Use a `tor` app as the upstream. Tor opens its SOCKS port before it can build
circuits, so check it with a real request rather than `nc -z`:

```json
{
  "name": "tor",
  "command": { "file": "tor", "args": ["--SocksPort", "127.0.0.1:9050"] },
  "checker": { "file": "curl", "args": ["-sf", "-o", "/dev/null",
    "--max-time", "10", "--socks5-hostname", "127.0.0.1:9050",
    "https://check.torproject.org/api/ip"], "timeout": 15000 },
  "auto_start": true,
  "max_start_time": 60000,
  "restart": { "policy": "on_failure" }
}
```

## HTTP API and security

The admin listener serves the console at `/admin/ui` and a JSON API that the
console and the CLI both use. The
[OpenAPI specification](docs/admin_openapi.yaml) describes the API, operation
tracking, and the SSE log streams.

- **Token.** Admin access requires a nonempty token, read from
  `NEXER_ADMIN_TOKEN` by default. `admin.auth_token_env` or
  `admin.auth_token_file` selects another source.
- **Header.** Requests send the token in `X-Nexer-Admin-Token` by default.
- **What needs no token.** `/admin/healthz` is public liveness unless
  `health_require_auth` is enabled. The console page itself holds no data and
  is served without a token; every request it makes needs one.
- **Readiness.** `/admin/readyz` reports startup and service readiness and
  requires the token.
- **Keep it local.** Keep the plaintext listener on loopback and use a reverse
  proxy for HTTPS. Native TLS is unsupported; `require_tls: true` fails
  startup.
- **Secrets in logs.** App output is captured as-is, so apps must avoid
  printing secrets.

## Install and run at boot

```bash
cmake --install build --prefix /your/prefix
```

To start at login or boot, have launchd or systemd run
`nexer --config /absolute/path/nexer.conf` in the foreground with an explicit
PATH, HOME, and token source. Allow enough stop time for proxy draining and
dependency cleanup; shutdown timing uses `admin.shutdown.default_grace_ms` and
`force_after_ms`.

## Development

```bash
cmake --build build --target run_tests
./build/run_tests
./build/run_tests process-manager   # one test group
```

- Use separate builds for `-DNEXER_ASAN=ON` or `-DNEXER_VALGRIND=ON`; do not
  combine them.
- `-DNEXER_CODE_COVERAGE=ON` enables coverage instrumentation.
- macOS debug signing for `leaks` is controlled by `NEXER_SIGN_FOR_LEAKS`.
- Run `./lint.sh` to format the C++ sources.

The reusable libraries are `nexer_core`, `nexer_http`, and `nexer_runtime`. See
the [runnable HTTP example](examples/http-server/main.cc) for embedding. Libuv
objects belong to their event loop thread; use `EventLoop::post` across threads
and copy callback buffers before retaining data. Initialize and clean up
libcurl when embedding HTTP clients.
