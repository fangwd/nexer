#include "admin_ui.h"

namespace nexer {

const char kAdminUi[] = R"nexer_ui(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>nexer</title>
<style>
:root {
  color-scheme: dark light;
  --bg: #1c2230;
  --panel: #232a3b;
  --rule: #333c52;
  --text: #dfe3ec;
  --dim: #8a93a8;
  --hit: #f5b83d;
  --hit-ink: #1c2230;
  --err: #ff9d8f;
  --ok: #6fcf97;
  --lane-s: 62%;
  --lane-l: 72%;
  --mono: "SF Mono", "JetBrains Mono", "Cascadia Mono", ui-monospace, Menlo,
    Consolas, monospace;
  --sans: "Avenir Next", Avenir, "Segoe UI", system-ui, sans-serif;
}
@media (prefers-color-scheme: light) {
  :root {
    --bg: #f4f6fa;
    --panel: #e8ecf3;
    --rule: #d3d9e5;
    --text: #1c2230;
    --dim: #5d6880;
    --hit: #ffd56b;
    --err: #b3261e;
    --ok: #1e8e5a;
    --lane-s: 70%;
    --lane-l: 36%;
  }
}
* { box-sizing: border-box; }
html, body { height: 100%; margin: 0; }
body {
  display: grid;
  grid-template: auto minmax(0, 1fr) / 264px minmax(0, 1fr);
  background: var(--bg);
  color: var(--text);
  font: 13px/1.4 var(--sans);
}
button, input { font: inherit; color: inherit; }
button {
  background: none;
  border: 1px solid transparent;
  border-radius: 4px;
  padding: 3px 8px;
  cursor: pointer;
}
button:hover:enabled { background: var(--panel); }
button:disabled { opacity: 0.45; cursor: default; }
button[aria-pressed="true"] { background: var(--panel); border-color: var(--rule); }
:focus-visible { outline: 2px solid var(--hit); outline-offset: 1px; }

header {
  grid-column: 1 / -1;
  display: flex;
  align-items: center;
  gap: 12px;
  padding: 8px 16px;
  border-bottom: 1px solid var(--rule);
}
h1 { margin: 0; font: 600 14px var(--mono); }
.search {
  display: flex;
  flex: 0 1 460px;
  border: 1px solid var(--rule);
  border-radius: 4px;
  background: var(--panel);
}
.search input {
  flex: 1;
  min-width: 0;
  padding: 5px 8px;
  border: 0;
  background: none;
  font-family: var(--mono);
  font-size: 12.5px;
}
.search input:focus { outline: none; }
.search:focus-within { border-color: var(--hit); }
.search.bad { border-color: var(--err); }
.search button { font-family: var(--mono); border-radius: 0 3px 3px 0; }
#count { color: var(--dim); white-space: nowrap; }
.spacer { flex: 1; }
#status { display: flex; align-items: center; gap: 6px; white-space: nowrap; }
#status::before {
  content: "";
  width: 8px;
  height: 8px;
  border-radius: 50%;
  background: var(--hit);
}
#status[data-state="live"]::before { background: var(--ok); }
#status[data-state="offline"]::before { background: var(--err); }

nav {
  overflow-y: auto;
  padding: 12px 8px;
  border-right: 1px solid var(--rule);
}
nav h2 { margin: 12px 8px 4px; font: 400 12px var(--sans); color: var(--dim); }
nav h2:first-child { margin-top: 0; }
.row { display: flex; align-items: center; border-radius: 4px; }
.row:hover, .row.on { background: var(--panel); }
.pick {
  flex: 1;
  min-width: 0;
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 4px 8px;
  text-align: left;
}
.pick:hover:enabled { background: none; }
.name { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.app .name, .node .name {
  font: 12.5px var(--mono);
  color: hsl(var(--h) var(--lane-s) var(--lane-l));
}
.off .name { opacity: 0.4; }
.note { margin-left: auto; color: var(--dim); font-size: 12px; white-space: nowrap; }
.dot {
  flex: none;
  width: 8px;
  height: 8px;
  border: 1.5px solid var(--dim);
  border-radius: 50%;
}
.dot[data-state="ready"] { border-color: var(--ok); background: var(--ok); }
.dot[data-state="completed"] { background: var(--dim); }
.dot[data-state="starting"], .dot[data-state="stopping"],
.dot[data-state="backoff"] { border-color: var(--hit); background: var(--hit); }
.dot[data-state="failed"] { border-color: var(--err); background: var(--err); }
.acts { display: flex; padding-right: 4px; }
.act { display: flex; padding: 4px; color: var(--dim); }
.act:hover:enabled { background: none; color: var(--text); }
.act svg { width: 14px; height: 14px; fill: currentColor; }
.act .stroke {
  fill: none;
  stroke: currentColor;
  stroke-width: 1.6;
  stroke-linecap: round;
  stroke-linejoin: round;
}
.trouble {
  margin: 0 8px 4px 24px;
  color: var(--err);
  font-size: 12px;
  overflow-wrap: anywhere;
}

main {
  position: relative;
  display: flex;
  flex-direction: column;
  min-width: 0;
  min-height: 0;
}
#deps {
  flex: none;
  max-height: 45%;
  overflow: auto;
  padding: 12px 16px;
  border-bottom: 1px solid var(--rule);
}
#deps p { margin: 10px 0 0; color: var(--dim); font-size: 12px; }
.plot { position: relative; width: max-content; }
.plot svg { position: absolute; top: 0; left: 0; overflow: visible; pointer-events: none; }
.plot path { fill: none; stroke: var(--dim); stroke-width: 1.2; }
.plot path.clash { stroke: var(--err); stroke-dasharray: 4 3; }
.cols { position: relative; display: flex; align-items: center; gap: 56px; }
.col { display: flex; flex-direction: column; gap: 8px; }
.slot { height: 2px; }
.node {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 3px 10px 3px 8px;
  border-color: var(--rule);
  background: var(--bg);
}
.lit .node:not(.hot) { opacity: 0.35; }
.lit path:not(.hot) { opacity: 0.15; }
.plot path.hot { stroke: var(--text); }
.plot path.clash.hot { stroke: var(--err); }
#stage { flex: 1; min-height: 0; }
#stage.panes {
  display: grid;
  grid-auto-flow: column;
  grid-auto-columns: minmax(420px, 1fr);
  grid-template-rows: minmax(0, 1fr);
  overflow-x: auto;
}
.view { display: flex; flex-direction: column; min-width: 0; min-height: 0; height: 100%; }
.panes .view + .view { border-left: 1px solid var(--rule); }
.view h3 {
  margin: 0;
  padding: 5px 12px;
  border-bottom: 1px solid var(--rule);
  border-left: 3px solid hsl(var(--h) var(--lane-s) var(--lane-l));
  font: 600 12.5px var(--mono);
  color: hsl(var(--h) var(--lane-s) var(--lane-l));
}
.scroller { flex: 1; overflow: auto; padding: 6px 0; }
.scroller:focus { outline: none; }
.lines { width: max-content; min-width: 100%; font: 12.5px/1.5 var(--mono); }
.wrap .lines { width: auto; }
.line {
  display: grid;
  grid-template-columns: auto var(--appw, 8ch) minmax(0, 1fr);
  column-gap: 12px;
  padding: 0 16px 0 12px;
}
.line:hover { background: var(--panel); }
.line time { color: var(--dim); }
.line .who {
  padding-left: 8px;
  border-left: 3px solid hsl(var(--h) var(--lane-s) var(--lane-l));
  color: hsl(var(--h) var(--lane-s) var(--lane-l));
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.panes .line { grid-template-columns: auto minmax(0, 1fr); }
.panes .line .who { display: none; }
.line .text { white-space: pre; }
.wrap .line .text { white-space: pre-wrap; overflow-wrap: anywhere; }
.line.err .text { color: var(--err); }
.line.note { display: block; padding: 6px 12px; color: var(--dim); }
mark { background: var(--hit); color: var(--hit-ink); border-radius: 2px; }
.empty { padding: 24px 16px; color: var(--dim); font-family: var(--sans); }

#jump {
  position: absolute;
  left: 50%;
  bottom: 16px;
  transform: translateX(-50%);
  background: var(--hit);
  color: var(--hit-ink);
  font-weight: 600;
  padding: 6px 14px;
}
dialog {
  width: min(420px, calc(100vw - 32px));
  border: 1px solid var(--rule);
  border-radius: 6px;
  background: var(--panel);
  color: var(--text);
  padding: 20px;
}
dialog::backdrop { background: rgb(0 0 0 / 0.5); }
dialog h2 { margin: 0 0 8px; font-size: 15px; }
dialog p { margin: 0 0 12px; color: var(--dim); }
dialog code { font-family: var(--mono); color: var(--text); }
dialog input {
  width: 100%;
  padding: 6px 8px;
  border: 1px solid var(--rule);
  border-radius: 4px;
  background: var(--bg);
  font-family: var(--mono);
}
dialog .row { display: flex; align-items: center; gap: 12px; margin-top: 12px; }
dialog .row span { flex: 1; color: var(--err); }
dialog button { background: var(--hit); color: var(--hit-ink); font-weight: 600; }
dialog button.quiet {
  background: none;
  border-color: var(--rule);
  color: var(--text);
  font-weight: 400;
}
[hidden] { display: none !important; }

@media (max-width: 720px) {
  body { grid-template: auto auto minmax(0, 1fr) / minmax(0, 1fr); }
  header { flex-wrap: wrap; }
  .search { flex-basis: 100%; order: 3; }
  nav {
    max-height: 34vh;
    border-right: 0;
    border-bottom: 1px solid var(--rule);
  }
}
</style>
</head>
<body>
<header>
  <h1>nexer</h1>
  <div class="search" id="searchbox">
    <input id="search" type="search" placeholder="Search logs" spellcheck="false"
           autocomplete="off" aria-label="Search logs" title="Press / to search">
    <button id="regex" aria-pressed="false" title="Search with a regular expression">.*</button>
  </div>
  <span id="count"></span>
  <span class="spacer"></span>
  <button id="wrap" aria-pressed="false">Wrap lines</button>
  <button id="split" aria-pressed="false">Split by app</button>
  <button id="map" aria-pressed="false">Map</button>
  <button id="shutdown">Shut down</button>
  <span id="status" data-state="connecting" role="status">Connecting</span>
</header>
<nav id="rail" aria-label="Apps"></nav>
<main>
  <section id="deps" aria-label="What each app depends on" hidden></section>
  <div id="stage"></div>
  <button id="jump" hidden>Jump to latest</button>
</main>
<dialog id="signin">
  <form method="dialog">
    <h2>Admin token needed</h2>
    <p>Run <code>nexer --web</code> to open this page signed in, or paste
       the admin token here. It stays in this tab only.</p>
    <input id="token" type="password" autocomplete="off" aria-label="Admin token">
    <div class="row"><span id="rejected"></span><button>Sign in</button></div>
  </form>
</dialog>
<dialog id="down">
  <form method="dialog">
    <h2>Shut down nexer?</h2>
    <p>Every app it runs is stopped. To start it again, run
       <code>nexer --web</code>.</p>
    <div class="row">
      <span></span>
      <button class="quiet" value="keep">Keep running</button>
      <button value="shutdown">Shut down</button>
    </div>
  </form>
</dialog>
<script>
"use strict";
const AUTH_HEADER = "{{auth_header}}";
const MAX_LINES = 50000;
const HUES = [205, 35, 150, 330, 265, 180, 15, 90];
const ANSI = /\x1b\[[0-9;?]*[ -\/]*[@-~]/g;
const SVG = "http://www.w3.org/2000/svg";
const $ = (id) => document.getElementById(id);
const flag = (key) => localStorage.getItem("nexer." + key) === "1";

const state = {
  token: sessionStorage.getItem("nexer.token") || "",
  show: "",
  boot: "",
  lastSeq: 0,
  lines: [],
  apps: new Map(),
  groups: [],
  matcher: null,
  down: false,
  paint: 0,
  shown: 0,
  regex: flag("regex"),
  wrap: flag("wrap"),
  split: flag("split"),
  map: flag("map"),
};
const views = new Map();
let pending = [];

// The opener passes the token after the #, which is never sent to a server.
{
  const hash = new URLSearchParams(location.hash.slice(1));
  if (hash.get("token")) {
    state.token = hash.get("token");
    sessionStorage.setItem("nexer.token", state.token);
  }
  state.show = hash.get("show") || "";
  history.replaceState(null, "", location.pathname);
}

function app(name) {
  let found = state.apps.get(name);
  if (!found) {
    found = {name, hue: HUES[state.apps.size % HUES.length], visible: true,
             info: null, needs: [], clashes: [], busy: false, trouble: "",
             row: null, node: null};
    state.apps.set(name, found);
  }
  return found;
}

function visible(line) {
  if (!line.app) {
    return !state.split && !state.matcher;
  }
  if (!line.app.visible) {
    return false;
  }
  if (!state.matcher) {
    return true;
  }
  state.matcher.lastIndex = 0;
  return state.matcher.test(line.text);
}

function clock(date) {
  const two = (n) => String(n).padStart(2, "0");
  return two(date.getHours()) + ":" + two(date.getMinutes()) + ":" +
         two(date.getSeconds()) + "." +
         String(date.getMilliseconds()).padStart(3, "0");
}

// Log text is untrusted: it only ever becomes text nodes.
function paint(line) {
  const text = line.textEl;
  text.textContent = "";
  let at = 0;
  if (state.matcher) {
    state.matcher.lastIndex = 0;
    for (const match of line.text.matchAll(state.matcher)) {
      if (!match[0]) {
        continue;
      }
      const mark = document.createElement("mark");
      mark.textContent = match[0];
      text.append(line.text.slice(at, match.index), mark);
      at = match.index + match[0].length;
    }
  }
  text.append(line.text.slice(at));
  line.painted = state.paint;
}

function element(line) {
  if (!line.el) {
    const el = document.createElement("div");
    if (!line.app) {
      el.className = "line note";
      el.textContent = line.text;
      line.el = el;
      return el;
    }
    el.className = line.err ? "line err" : "line";
    el.style.setProperty("--h", line.app.hue);
    const time = document.createElement("time");
    time.textContent = clock(line.ts);
    time.title = line.ts.toLocaleString();
    const who = document.createElement("span");
    who.className = "who";
    who.textContent = line.app.name;
    line.textEl = document.createElement("span");
    line.textEl.className = "text";
    el.append(time, who, line.textEl);
    line.el = el;
    line.painted = -1;
  }
  if (line.app && line.painted !== state.paint) {
    paint(line);
  }
  return line.el;
}

function atBottom(scroller) {
  return scroller.scrollHeight - scroller.scrollTop - scroller.clientHeight < 24;
}

function addView(key, owner) {
  const view = {follow: true};
  const box = document.createElement("section");
  box.className = "view";
  if (owner) {
    const title = document.createElement("h3");
    title.textContent = owner.name;
    box.style.setProperty("--h", owner.hue);
    box.append(title);
  }
  view.scroller = document.createElement("div");
  view.scroller.className = "scroller";
  view.scroller.tabIndex = 0;
  view.list = document.createElement("div");
  view.list.className = "lines";
  view.scroller.append(view.list);
  view.scroller.addEventListener("scroll", () => {
    view.follow = atBottom(view.scroller);
    updateJump();
  }, {passive: true});
  box.append(view.scroller);
  $("stage").append(box);
  views.set(key, view);
}

function viewOf(line) {
  return views.get(state.split ? line.app.name : "*");
}

function follow() {
  for (const view of views.values()) {
    if (view.follow) {
      view.scroller.scrollTop = view.scroller.scrollHeight;
    }
  }
}

function updateJump() {
  $("jump").hidden = [...views.values()].every((view) => view.follow);
}

function updateCount() {
  const total = state.lines.length.toLocaleString();
  const filtered = state.matcher ||
                   [...state.apps.values()].some((each) => !each.visible);
  $("count").textContent = filtered
      ? state.shown.toLocaleString() + " of " + total + " lines"
      : total + " lines";
  let empty = $("stage").querySelector(".empty");
  if (state.shown === 0 && !state.split) {
    if (!empty) {
      empty = document.createElement("p");
      empty.className = "empty";
      views.get("*").list.before(empty);
    }
    empty.textContent = state.lines.length === 0
        ? "No log lines yet. Output from your apps appears here as they " +
          "write it."
        : "No lines match the search and the apps shown.";
  } else if (empty) {
    empty.remove();
  }
}

// Lays the kept lines out again after the search, the apps shown or the
// layout changed.
function rebuild() {
  const stage = $("stage");
  const focused = document.activeElement === $("search");
  stage.textContent = "";
  stage.className = (state.split ? "panes" : "merged") +
                    (state.wrap ? " wrap" : "");
  let widest = 4;
  for (const each of state.apps.values()) {
    widest = Math.max(widest, each.name.length);
  }
  stage.style.setProperty("--appw",
                          "calc(" + Math.min(widest, 24) + "ch + 12px)");
  views.clear();
  if (state.split) {
    for (const each of state.apps.values()) {
      if (each.visible) {
        addView(each.name, each);
      }
    }
  } else {
    addView("*");
  }
  const batches = new Map();
  state.shown = 0;
  for (const line of state.lines) {
    if (!visible(line)) {
      continue;
    }
    state.shown++;
    const view = viewOf(line);
    if (!batches.has(view)) {
      batches.set(view, document.createDocumentFragment());
    }
    batches.get(view).append(element(line));
  }
  for (const [view, batch] of batches) {
    view.list.append(batch);
  }
  follow();
  updateJump();
  updateCount();
  if (!focused && views.size) {
    views.values().next().value.scroller.focus();
  }
}

function flush() {
  const batch = pending;
  pending = [];
  const batches = new Map();
  for (const line of batch) {
    state.lines.push(line);
    if (!visible(line)) {
      continue;
    }
    const view = viewOf(line);
    if (!view) {
      continue;
    }
    state.shown++;
    if (!batches.has(view)) {
      batches.set(view, document.createDocumentFragment());
    }
    batches.get(view).append(element(line));
  }
  for (const [view, fragment] of batches) {
    view.list.append(fragment);
  }
  if (state.lines.length > MAX_LINES) {
    for (const old of state.lines.splice(0, state.lines.length - MAX_LINES + 5000)) {
      if (old.el && old.el.isConnected) {
        old.el.remove();
        state.shown--;
      }
    }
  }
  follow();
  updateCount();
}

function add(line) {
  if (pending.push(line) === 1) {
    requestAnimationFrame(flush);
  }
}

const WORDING = {backoff: "waiting to restart"};
const UP = ["starting", "ready", "backoff", "stopping"];
const ICONS = {
  start: "M5 3l8 5-8 5z",
  stop: "M4 4h8v8H4z",
  restart: "M12.5 8a4.5 4.5 0 1 1-1.3-3.2M11.6 1.8v3.2H8.4",
};

function svg(tag, attributes, parent) {
  const el = document.createElementNS(SVG, tag);
  for (const [key, value] of Object.entries(attributes)) {
    el.setAttribute(key, value);
  }
  parent.append(el);
  return el;
}

function action(verb, names, what, busy) {
  const button = document.createElement("button");
  button.className = "act";
  button.title = verb[0].toUpperCase() + verb.slice(1) + " " + what;
  button.setAttribute("aria-label", button.title);
  button.disabled = busy;
  button.onclick = () => act(verb, names);
  svg("path", {d: ICONS[verb], class: verb === "restart" ? "stroke" : ""},
      svg("svg", {viewBox: "0 0 16 16", "aria-hidden": "true"}, button));
  return button;
}

// An app's state, what can be done about it, and what went wrong last.
function paintApp(each) {
  const kind = each.info ? each.info.state : "";
  if (each.node) {
    each.node.dot.dataset.state = kind;
  }
  const row = each.row;
  if (!row) {
    return;
  }
  row.dot.dataset.state = kind;
  row.note.textContent = kind === "ready" || kind === "stopped"
      ? "" : WORDING[kind] || kind;
  row.pick.title = each.name + (kind ? " is " + (WORDING[kind] || kind) : "") +
      (kind && each.info.pid > 0 ? ", pid " + each.info.pid : "") + PICK_HINT;
  const verbs = !kind ? [] : UP.includes(kind) ? ["restart", "stop"] : ["start"];
  const busy = each.busy || kind === "stopping";
  const drawn = verbs.join() + busy;
  if (row.drawn !== drawn) {
    row.acts.replaceChildren(
        ...verbs.map((verb) => action(verb, [each.name], each.name, busy)));
    row.drawn = drawn;
  }
  const failure = kind === "failed" && each.info.last_error
      ? each.info.last_error.message : "";
  row.trouble.textContent = each.trouble || failure;
  row.trouble.hidden = !row.trouble.textContent;
}

async function settle(each, verb, operation) {
  try {
    for (;;) {
      const result = await (await request("/admin/operations/" + operation)).json();
      if (result.state === "failed") {
        each.trouble = verb + " failed: " + result.error.message;
      }
      if (result.state !== "pending") {
        break;
      }
      await new Promise((resolve) => setTimeout(resolve, 300));
    }
  } catch (error) {
    each.trouble = verb + " failed: " + error.message;
  }
  each.busy = false;
  paintApp(each);
}

// Asks for `verb` on every app before waiting, in the order given, so they
// proceed together.
async function act(verb, names) {
  const targets = names.filter((name) => state.apps.has(name)).map(app);
  for (const each of targets) {
    each.busy = true;
    each.trouble = "";
    paintApp(each);
  }
  const waits = [];
  for (const each of targets) {
    try {
      const path = "/admin/processes/" + encodeURIComponent(each.name) + "/" + verb;
      const reply = await (await request(path, "POST")).json();
      waits.push(settle(each, verb, reply.operation.id));
    } catch (error) {
      each.trouble = verb + " failed: " + error.message;
      each.busy = false;
      paintApp(each);
    }
  }
  await Promise.all(waits);
}

const PICK_HINT = ". Click to show only these logs; with Shift, Ctrl or " +
                  "Command, to add or remove them.";

function choose(names, event) {
  const known = names.filter((name) => state.apps.has(name)).map(app);
  if (event.shiftKey || event.ctrlKey || event.metaKey) {
    const show = !known.every((each) => each.visible);
    for (const each of known) {
      each.visible = show;
    }
  } else {
    for (const each of state.apps.values()) {
      each.visible = known.includes(each);
    }
  }
  refresh();
}

function dot() {
  const el = document.createElement("span");
  el.className = "dot";
  return el;
}

function named(name, parent) {
  const el = document.createElement("span");
  el.className = "name";
  el.textContent = name;
  parent.append(el);
}

function renderRail() {
  const rail = $("rail");
  rail.textContent = "";
  const heading = (text) => {
    const h = document.createElement("h2");
    h.textContent = text;
    rail.append(h);
  };
  const all = [...state.apps.values()];
  const shown = all.filter((each) => each.visible).map((each) => each.name);
  const row = (kind, label, names) => {
    const el = document.createElement("div");
    const same = names.length === shown.length &&
                 names.every((name) => shown.includes(name));
    el.className = "row " + kind + (same ? " on" : "");
    const pick = document.createElement("button");
    pick.className = "pick";
    pick.title = label + PICK_HINT;
    pick.onclick = (event) => choose(names, event);
    named(label, pick);
    const acts = document.createElement("span");
    acts.className = "acts";
    el.append(pick, acts);
    rail.append(el);
    return {el, pick, acts};
  };
  row("all", "All apps", all.map((each) => each.name));
  if (state.groups.length) {
    heading("Groups");
    for (const group of state.groups) {
      const {el, acts} = row("group", group.name, group.apps);
      const what = "the apps of " + group.name;
      // A group lists dependencies first: they start first and stop last.
      acts.append(action("start", group.apps, what, false),
                  action("restart", group.apps, what, false),
                  action("stop", [...group.apps].reverse(), what, false));
      el.onmouseenter = () => light(group.apps);
      el.onmouseleave = () => light(null);
    }
  }
  heading("Apps");
  for (const each of all) {
    const made = row("app" + (each.visible ? "" : " off"), each.name, [each.name]);
    made.el.style.setProperty("--h", each.hue);
    each.row = {...made, dot: dot(), note: document.createElement("span"),
                trouble: document.createElement("div"), drawn: null};
    each.row.note.className = "note";
    each.row.trouble.className = "trouble";
    made.pick.prepend(each.row.dot);
    made.pick.append(each.row.note);
    made.el.onmouseenter = () => light(chain(each));
    made.el.onmouseleave = () => light(null);
    rail.append(each.row.trouble);
    paintApp(each);
  }
}

// An app, everything it needs and everything that needs it.
function chain(each) {
  const seen = new Set([each.name]);
  const walk = (name, next) => {
    for (const other of next(app(name))) {
      if (!seen.has(other)) {
        seen.add(other);
        walk(other, next);
      }
    }
  };
  walk(each.name, (one) => one.needs.filter((name) => state.apps.has(name)));
  walk(each.name, (one) => [...state.apps.values()]
      .filter((other) => other.needs.includes(one.name))
      .map((other) => other.name));
  return [...seen];
}

// Picks out some apps in the map; null picks out none.
function light(names) {
  $("deps").classList.toggle("lit", !!names);
  for (const el of $("deps").querySelectorAll("[data-apps]")) {
    el.classList.toggle("hot", !!names && el.dataset.apps.split(" ")
        .every((name) => names.includes(name)));
  }
}

// The apps in columns, each to the right of everything it needs. A wire that
// crosses a column gets a slot of its own there, so it passes between apps.
function drawMap() {
  const box = $("deps");
  box.textContent = "";
  box.classList.remove("lit");
  box.hidden = !state.map || !state.apps.size;
  if (box.hidden) {
    return;
  }
  const all = [...state.apps.values()];
  const needs = (each) => each.needs.filter((name) => state.apps.has(name)).map(app);
  const early = new Map();
  const level = (each) => {
    if (!early.has(each)) {
      early.set(each, 0);
      early.set(each, Math.max(-1, ...needs(each).map(level)) + 1);
    }
    return early.get(each);
  };
  // As far right as what needs it allows, which keeps wires short.
  const late = new Map();
  const column = (each) => {
    if (!late.has(each)) {
      const users = all.filter((other) => needs(other).includes(each));
      late.set(each, users.length ? Math.min(...users.map(column)) - 1 : level(each));
    }
    return late.get(each);
  };

  const columns = [];
  const spot = new Map();
  for (const each of all) {
    spot.set(each, {app: each, from: []});
    (columns[column(each)] ||= []).push(spot.get(each));
  }
  const wires = [];
  const wire = (from, to, kind) => {
    const path = [spot.get(from)];
    for (let at = column(from) + 1; at < column(to); at++) {
      const slot = {from: [path[path.length - 1]]};
      columns[at].push(slot);
      path.push(slot);
    }
    if (!kind) {
      spot.get(to).from.push(path[path.length - 1]);
    }
    path.push(spot.get(to));
    wires.push({kind, apps: from.name + " " + to.name, path});
  };
  for (const each of all) {
    for (const needed of needs(each)) {
      wire(needed, each, "");
    }
    for (const name of each.clashes) {
      if (state.apps.has(name) && each.name < name) {
        const pair = [each, app(name)].sort((a, b) => column(a) - column(b));
        wire(pair[0], pair[1], "clash");
      }
    }
  }
  // Keeps each spot near the height of what leads to it, so wires cross less.
  for (const spots of columns) {
    const mean = (one) => one.from.reduce((sum, other) => sum + other.place, 0) /
                          (one.from.length || 1);
    spots.sort((a, b) => mean(a) - mean(b));
    spots.forEach((one, index) => { one.place = index - spots.length / 2; });
  }

  const plot = document.createElement("div");
  plot.className = "plot";
  const drawing = svg("svg", {"aria-hidden": "true"}, plot);
  const cols = document.createElement("div");
  cols.className = "cols";
  plot.append(cols);
  for (const spots of columns) {
    const col = document.createElement("div");
    col.className = "col";
    for (const one of spots) {
      const each = one.app;
      one.el = document.createElement(each ? "button" : "div");
      col.append(one.el);
      if (!each) {
        one.el.className = "slot";
        continue;
      }
      one.el.className = "node" + (each.visible ? "" : " off");
      one.el.style.setProperty("--h", each.hue);
      one.el.dataset.apps = each.name;
      one.el.title = each.name + PICK_HINT;
      one.el.onclick = (event) => choose([each.name], event);
      one.el.onmouseenter = () => light(chain(each));
      one.el.onmouseleave = () => light(null);
      each.node = {dot: dot()};
      one.el.append(each.node.dot);
      named(each.name, one.el);
      paintApp(each);
    }
    cols.append(col);
  }
  box.append(plot);

  for (const {kind, apps, path} of wires) {
    const ends = path.map((one) => ({
      left: one.el.offsetLeft,
      right: one.el.offsetLeft + one.el.offsetWidth,
      y: one.el.offsetTop + one.el.offsetHeight / 2,
    }));
    let d = `M${ends[0].right} ${ends[0].y}`;
    if (ends[1].left <= ends[0].left) {
      // Two apps in one column: round their right side.
      const out = ends[0].right + 28;
      d += `C${out} ${ends[0].y} ${out} ${ends[1].y} ${ends[1].right} ${ends[1].y}`;
    } else {
      for (let at = 1; at < ends.length; at++) {
        const middle = (ends[at - 1].right + ends[at].left) / 2;
        d += `C${middle} ${ends[at - 1].y} ${middle} ${ends[at].y} ` +
             `${ends[at].left} ${ends[at].y}`;
        if (at < ends.length - 1) {
          d += `H${ends[at].right}`;
        }
      }
    }
    svg("path", {class: kind, "data-apps": apps, d}, drawing);
  }
  drawing.setAttribute("width", plot.offsetWidth);
  drawing.setAttribute("height", plot.offsetHeight);
  const legend = document.createElement("p");
  legend.textContent = "An app starts after the apps wired to it from the left." +
      (wires.some((one) => one.kind)
          ? " A dashed wire joins two apps that cannot run together." : "");
  box.append(legend);
}

function refresh() {
  renderRail();
  drawMap();
  rebuild();
}

function search() {
  const text = $("search").value;
  let matcher = null;
  let bad = false;
  if (text) {
    try {
      matcher = new RegExp(
          state.regex ? text : text.replace(/[.*+?^${}()|[\]\\]/g, "\\$&"),
          "gi");
    } catch (error) {
      bad = true;
    }
  }
  $("searchbox").classList.toggle("bad", bad);
  if (bad) {
    return;
  }
  state.matcher = matcher;
  state.paint++;
  rebuild();
}

function setStatus(kind, text) {
  $("status").dataset.state = kind;
  $("status").textContent = text;
}

function askToken(problem) {
  setStatus("offline", "Signed out");
  $("rejected").textContent = problem;
  $("token").value = "";
  $("signin").showModal();
  return new Promise((resolve) => {
    $("signin").addEventListener("close", () => {
      state.token = $("token").value.trim();
      sessionStorage.setItem("nexer.token", state.token);
      resolve();
    }, {once: true});
  });
}

async function request(path, method = "GET", body) {
  const response = await fetch(path, {
    method,
    body,
    headers: {[AUTH_HEADER]: state.token},
    cache: "no-store",
  });
  if (!response.ok) {
    let message = "the request was refused (" + response.status + ")";
    try {
      message = (await response.json()).message || message;
    } catch (error) {
      // Not a JSON error body.
    }
    throw Object.assign(new Error(message), {status: response.status});
  }
  return response;
}

function learn(summary) {
  const each = app(summary.name);
  each.info = summary;
  each.needs = summary.depends_on || [];
  each.clashes = summary.conflicts || [];
  return each;
}

function adopt(list) {
  [...list.processes].sort((a, b) => a.name < b.name ? -1 : 1).forEach(learn);
  state.groups = list.groups || [];
  if (state.show) {
    const group = state.groups.find((each) => each.name === state.show);
    const names = group ? group.apps : [state.show];
    if (names.some((name) => state.apps.has(name))) {
      for (const each of state.apps.values()) {
        each.visible = names.includes(each.name);
      }
    }
    state.show = "";
  }
  refresh();
}

function frame(text) {
  let id = 0;
  let kind = "";
  let data = "";
  for (const row of text.split("\n")) {
    if (row.startsWith("id:")) {
      id = Number(row.slice(3));
    } else if (row.startsWith("event:")) {
      kind = row.slice(6).trim();
    } else if (row.startsWith("data:")) {
      data += row.slice(5);
    }
  }
  if (!data) {
    return;
  }
  const event = JSON.parse(data);
  if (kind === "state") {
    const fresh = !state.apps.has(event.name);
    const each = learn(event);
    if (fresh) {
      refresh();
    } else {
      paintApp(each);
    }
    return;
  }
  state.lastSeq = id;
  const known = state.apps.has(event.process);
  add({
    app: app(event.process),
    err: event.pipe === "stderr",
    ts: new Date(event.ts),
    text: (event.text || "").replace(ANSI, ""),
  });
  if (!known) {
    refresh();
  }
}

async function follow_stream() {
  const response = await request(
      "/admin/logs/stream" + (state.lastSeq ? "?token=" + state.lastSeq : ""));
  setStatus("live", "Live");
  const reader = response.body.getReader();
  const decoder = new TextDecoder();
  let buffer = "";
  for (;;) {
    const {done, value} = await reader.read();
    if (done) {
      return;
    }
    buffer += decoder.decode(value, {stream: true});
    const frames = buffer.split("\n\n");
    buffer = frames.pop();
    frames.forEach(frame);
  }
}

async function run() {
  let delay = 1000;
  for (;;) {
    if (!state.token) {
      await askToken("");
    }
    try {
      setStatus("connecting", "Connecting");
      const info = await (await request("/admin/info")).json();
      if (state.boot && state.boot !== info.started_at) {
        state.lastSeq = 0;
        add({app: null, text: "nexer restarted " +
                              new Date(info.started_at).toLocaleString()});
      }
      state.boot = info.started_at;
      state.down = false;
      $("shutdown").disabled = false;
      adopt(await (await request("/admin/processes")).json());
      delay = 1000;
      await follow_stream();
    } catch (error) {
      if (error.status === 401 || error.status === 403) {
        await askToken(error.status === 403 ? "That token was rejected." : "");
        continue;
      }
    }
    // What the apps are doing is unknown until nexer answers again.
    for (const each of state.apps.values()) {
      each.info = null;
      each.busy = false;
      paintApp(each);
    }
    $("shutdown").disabled = true;
    setStatus("offline", state.down ? "Shut down" : "Not connected, retrying");
    await new Promise((resolve) => setTimeout(resolve, delay));
    delay = Math.min(delay * 2, 5000);
  }
}

function toggle(key) {
  state[key] = !state[key];
  localStorage.setItem("nexer." + key, state[key] ? "1" : "0");
  $(key).setAttribute("aria-pressed", state[key]);
}

for (const key of ["regex", "wrap", "split", "map"]) {
  $(key).setAttribute("aria-pressed", state[key]);
}
$("regex").onclick = () => { toggle("regex"); search(); };
$("wrap").onclick = () => { toggle("wrap"); rebuild(); };
$("split").onclick = () => { toggle("split"); rebuild(); };
$("map").onclick = () => { toggle("map"); drawMap(); };
$("shutdown").onclick = () => {
  // Escape closes the dialog without choosing; an earlier choice must not
  // stand in.
  $("down").returnValue = "";
  $("down").showModal();
};
$("down").addEventListener("close", async () => {
  if ($("down").returnValue !== "shutdown") {
    return;
  }
  try {
    await request("/admin/shutdown", "POST",
                  JSON.stringify({reason: "nexer console"}));
    state.down = true;
    setStatus("connecting", "Shutting down");
  } catch (error) {
    setStatus("live", "Shut down failed: " + error.message);
  }
});
$("jump").onclick = () => {
  for (const view of views.values()) {
    view.follow = true;
  }
  follow();
  updateJump();
};
let typing = 0;
$("search").addEventListener("input", () => {
  clearTimeout(typing);
  typing = setTimeout(search, 120);
});
document.addEventListener("keydown", (event) => {
  const field = event.target === $("search");
  const scroller = views.size ? views.values().next().value.scroller : null;
  if (event.key === "/" && !field && !$("signin").open) {
    event.preventDefault();
    $("search").focus();
    $("search").select();
  } else if (event.key === "Escape" && field) {
    $("search").value = "";
    search();
    if (scroller) {
      scroller.focus();
    }
  } else if (scroller && (event.key === "PageUp" || event.key === "PageDown") &&
             !(event.target instanceof Element &&
               event.target.closest(".scroller"))) {
    // The log scrolls from anywhere, the search field included.
    event.preventDefault();
    scroller.scrollBy(0, (event.key === "PageUp" ? -0.9 : 0.9) *
                         scroller.clientHeight);
  }
});

rebuild();
run();
</script>
</body>
</html>
)nexer_ui";

} // namespace nexer
