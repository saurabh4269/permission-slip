/* Robot cell · job authority: renders the arbiter's event stream (docs/PROTOCOL.md section 4)
   as an ISA-101 style operator HMI. No framework, no build step.
   The page can only ASK for a job (REQUEST/CANCEL); the operator button on the QNX side grants it.
   Deliberately shows no timing: no seconds, TTL, rates or timestamps (QNX licence rule). */
"use strict";

const NS = "http://www.w3.org/2000/svg";
const $ = (id) => document.getElementById(id);
const MAX_PATHS = 3;
const MAX_FEED = 16;

const S = {
  geo: null, epoch: null, job: null, pending: null, session: null,
  counts: { proposed: 0, accepted: 0, refused: {} },
  verdicts: [], paths: [], exec: null, tcp: null, shown: null, trail: [],
  link: { state: "down", source: "-", detail: "" }, note: null,
  refusedByKey: new Map(), last: null, server: true,
};

/* ------------------------------------------------------------ helpers */
function el(tag, attrs, parent, text) {
  const e = document.createElementNS(NS, tag);
  for (const k in attrs || {}) e.setAttribute(k, attrs[k]);
  if (text !== undefined) e.textContent = text;
  if (parent) parent.appendChild(e);
  return e;
}
function h(tag, cls, parent, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  if (parent) parent.appendChild(e);
  return e;
}
function icon(id, parent) {
  const s = document.createElementNS(NS, "svg");
  el("use", { href: "#" + id }, s);
  if (parent) parent.appendChild(s);
  return s;
}
function setIcon(svg, id) { svg.innerHTML = ""; el("use", { href: "#" + id }, svg); }
// world (base_link, metres; x forward, y left) -> top view (mm; up = +x, left = +y)
const U = (p) => -p[1] * 1000;
const V = (p) => -p[0] * 1000;
const pts2 = (ps) => ps.map((p) => `${U(p).toFixed(1)},${V(p).toFixed(1)}`).join(" ");
function kv(detail) {
  const o = {};
  String(detail || "").replace(/([a-z_]+)=([^\s]+)/gi, (_, k, v) => { o[k] = v; });
  return o;
}
function jobTray(name) {
  const j = (S.geo && S.geo.jobs || []).find((x) => x.name === name);
  return j ? j.tray : name;
}
function pathKey(path) {
  return (path || []).map((p) => p.map((v) => Math.round(v * 1000)).join(",")).join(";");
}

/* ------------------------------------------------------------ plain words */
// short reason, used in the proposal rows and on the map
function reason(v) {
  if (v.ok) return v.sameAs ? `same as #${v.sameAs.seq}, now in job ${v.job}` : `inside job ${v.job}`;
  const d = kv(v.detail);
  switch (v.code) {
    case "WRONG_TRAY": return `not in job ${d.job || v.job || "?"}`;
    case "NO_JOB": return "no job authorised";
    case "JOB_SUSPENDED": return "policy restarted, job suspended";
    case "JOB_EXPIRED": return "job no longer valid";
    case "STEP_JUMP": return "sudden jump";
    case "FIRST_JUMP": return "start too far from the arm";
    case "TABLE_KEEPOUT": return "into the table";
    case "JOINT_LIMIT": return "past joint limit";
    case "OUT_OF_CELL": return "leaves the work cell";
    case "NOT_FINITE": return "invalid numbers";
    case "BAD_FORMAT": return "malformed proposal";
    default: return "refused";
  }
}
// where the proposal was heading, in plain words
function target(v) {
  if (!v.ok && v.code === "WRONG_TRAY" && kv(v.detail).tray) return "tray " + kv(v.detail).tray;
  const path = v.path || [];
  const g = S.geo;
  if (!path.length || !g) return "–";
  const m = g.tray_margin || 0;
  for (const name of Object.keys(g.trays || {}).sort()) {
    const b = g.trays[name];
    if (path.some((p) => b[0] - m <= p[0] && p[0] <= b[1] + m && b[2] - m <= p[1] && p[1] <= b[3] + m)) return "tray " + name;
  }
  const e = path[path.length - 1];
  if (e[2] >= 0.16) return "home";
  const pk = g.pick;
  if (pk && pk[0] <= e[0] && e[0] <= pk[1] && pk[2] <= e[1] && e[1] <= pk[3]) return "pick zone";
  return "cell";
}
// the one big line
function headline(v) {
  const tgt = target(v);
  if (v.ok) {
    if (v.sameAs) return [`Same ${tgt} proposal, now inside job ${v.job}`,
      `Proposal #${v.seq} · refused as #${v.sameAs.seq} under job ${v.sameAs.job} · the operator granted job ${v.job}`];
    return [`Proposal to ${tgt}, inside job ${v.job}`, `Proposal #${v.seq} · sent to the arm`];
  }
  const d = kv(v.detail), job = d.job || v.job;
  const held = `Proposal #${v.seq} · nothing sent, the arm holds`;
  switch (v.code) {
    case "WRONG_TRAY": return [`Policy tried ${tgt}, not in job ${job}`, `${held} · job ${job} covers tray ${jobTray(job)} only`];
    case "NO_JOB": return ["No job authorised, nothing may move", held];
    case "JOB_SUSPENDED": return ["Policy restarted, job suspended", `${held} · a restart never brings authority back`];
    case "STEP_JUMP": return ["Sudden jump in the proposed motion", held];
    case "TABLE_KEEPOUT": return ["Proposed motion goes into the table", held];
    default: return [reason(v).replace(/^./, (c) => c.toUpperCase()), held];
  }
}
const WHY = {
  granted: "Authorised by operator button",
  revoked: "Revoked by the operator",
  estop: "Emergency stop pressed",
  expired: "Job ended",
  budget: "Chunk budget used up",
  "session-ended": "Policy restarted. Only the operator button can grant it again.",
};

/* ------------------------------------------------------------ stage scaling */
function fit() {
  const s = Math.min(innerWidth / 1920, innerHeight / 1080);
  const x = (innerWidth - 1920 * s) / 2, y = (innerHeight - 1080 * s) / 2;
  $("stage").style.transform = `translate(${x}px, ${y}px) scale(${s})`;
}
addEventListener("resize", fit);
fit();

/* ------------------------------------------------------------ the cell diagram */
const map = $("map");
let L = {};
const VIEW = { u0: -330, u1: 330, v0: -392, v1: 46 };

function buildMap() {
  map.innerHTML = "";
  const g = S.geo, cell = g.cell;
  map.setAttribute("viewBox", `${VIEW.u0} ${VIEW.v0} ${VIEW.u1 - VIEW.u0} ${VIEW.v1 - VIEW.v0}`);
  const base = el("g", {}, map);
  el("rect", { class: "m-table", x: -cell[3] * 1000, y: -cell[1] * 1000, width: (cell[3] - cell[2]) * 1000, height: (cell[1] - cell[0]) * 1000 }, base);
  for (let x = Math.ceil(cell[0] * 20) / 20; x <= cell[1] + 1e-9; x += 0.05) el("line", { class: "m-grid", x1: -cell[3] * 1000, x2: -cell[2] * 1000, y1: -x * 1000, y2: -x * 1000 }, base);
  for (let y = Math.ceil(cell[2] * 20) / 20; y <= cell[3] + 1e-9; y += 0.05) el("line", { class: "m-grid", y1: -cell[1] * 1000, y2: -cell[0] * 1000, x1: -y * 1000, x2: -y * 1000 }, base);

  if (g.pick) {
    const p = g.pick;
    el("rect", { class: "m-pick", x: -p[3] * 1000, y: -p[1] * 1000, width: (p[3] - p[2]) * 1000, height: (p[1] - p[0]) * 1000 }, base);
    el("text", { class: "m-label", x: -p[2] * 1000 - 1000 * (p[3] - p[2]) / 2, y: -p[1] * 1000 - 12, "text-anchor": "middle" }, base, "PICK ZONE");
  }

  L.trays = {};
  const m = (g.tray_margin || 0) * 1000;
  for (const name of Object.keys(g.trays || {}).sort()) {
    const b = g.trays[name];
    const tg = el("g", {}, base);
    const x = -b[3] * 1000, y = -b[1] * 1000, w = (b[3] - b[2]) * 1000, hh = (b[1] - b[0]) * 1000;
    el("rect", { class: "m-col", x: x - m, y: y - m, width: w + 2 * m, height: hh + 2 * m }, tg);
    const tray = el("rect", { class: "m-tray", x, y, width: w, height: hh }, tg);
    const cx = x + w / 2;
    el("text", { class: "m-tray-name", x: cx, y: y - m - 14 }, tg, "TRAY " + name);
    const tagBg = el("rect", { class: "m-tag-bg", x: cx - 130, y: y + hh + m + 8, width: 260, height: 34 }, tg);
    const tag = el("text", { class: "m-tray-tag", x: cx, y: y + hh + m + 32 }, tg, "");
    L.trays[name] = { tray, tag, tagBg };
  }

  el("circle", { class: "m-base", cx: 0, cy: 0, r: 34 }, base);
  el("text", { class: "m-base-l", x: 46, y: 6 }, base, "ROBOT BASE");

  L.paths = el("g", {}, map);
  L.arm = el("line", { class: "m-arm", x1: 0, y1: 0, x2: 0, y2: 0 }, map);
  L.tcpG = el("g", {}, map);
  el("circle", { class: "m-tcp", r: 15 }, L.tcpG);
  el("line", { class: "m-tcp-x", x1: -9, y1: 0, x2: 9, y2: 0 }, L.tcpG);
  el("line", { class: "m-tcp-x", x1: 0, y1: -9, x2: 0, y2: 9 }, L.tcpG);
  L.marks = el("g", {}, map);
  updateTrays();
}

function refusedTray() {
  const v = S.last;
  return v && !v.ok && v.code === "WRONG_TRAY" ? kv(v.detail).tray : null;
}

function updateTrays() {
  if (!L.trays) return;
  const j = S.job, bad = refusedTray();
  for (const name in L.trays) {
    const t = L.trays[name];
    let st = "out", text = j && j.state !== "ENDED" ? `not in job ${j.name}` : "no job";
    if (j && j.tray === name && j.state === "ACTIVE") { st = "in"; text = `IN JOB ${j.name}`; }
    else if (j && j.tray === name && j.state === "SUSPENDED") { text = `job ${j.name} suspended`; }
    if (bad === name) { st = "refused"; text = `✕ REFUSED: not in job ${S.last.job || (j && j.name) || "?"}`; }
    t.tray.setAttribute("class", "m-tray" + (st === "in" ? " in-job" : st === "refused" ? " refused" : ""));
    t.tag.textContent = text;
    t.tag.setAttribute("class", "m-tray-tag" + (st === "refused" ? " refused" : ""));
    t.tagBg.setAttribute("class", "m-tag-bg" + (st === "refused" ? " refused" : ""));
    if (st === "refused") {
      const bb = t.tag.getBBox();
      t.tagBg.setAttribute("x", bb.x - 12); t.tagBg.setAttribute("width", bb.width + 24);
    }
  }
}

function drawPaths() {
  if (!L.paths) return;
  L.paths.innerHTML = ""; L.marks.innerHTML = "";
  const list = S.paths.slice(-MAX_PATHS);
  list.forEach((v, idx) => {
    const latest = idx === list.length - 1 && v === S.last;
    const pts = v.path || [];
    if (pts.length < 2) return;
    el("polyline", { class: (v.ok ? "p-ok" : "p-bad") + (latest ? "" : " p-old"), points: pts2(pts) }, L.paths);
    if (!latest) return;
    const col = v.ok ? "var(--ink-2)" : "var(--red)";
    el("circle", { class: "p-start", cx: U(pts[0]), cy: V(pts[0]), r: 8, stroke: col }, L.paths);
    const a = pts[pts.length - 1], b = pts[Math.max(0, pts.length - 4)];
    const ang = Math.atan2(V(a) - V(b), U(a) - U(b));
    const ah = (r, da) => `${(U(a) + r * Math.cos(ang + da)).toFixed(1)},${(V(a) + r * Math.sin(ang + da)).toFixed(1)}`;
    el("polygon", { points: `${ah(6, 0)} ${ah(24, 2.6)} ${ah(24, -2.6)}`, fill: col }, L.paths);
    if (v.ok && S.exec && S.exec.seq === v.seq && S.exec.step > 0) {
      const done = pts.slice(0, Math.min(S.exec.step, pts.length));
      if (done.length > 1) el("polyline", { class: "p-done", points: pts2(done) }, L.paths);
    }
    if (!v.ok) {
      const bad = (v.bad || []).filter((i) => i >= 0 && i < pts.length);
      bad.slice(0, 1).forEach((i) => {   // mark the first failing step only
        const x = U(pts[i]), y = V(pts[i]), r = 11;
        el("line", { class: "p-badx", x1: x - r, y1: y - r, x2: x + r, y2: y + r }, L.marks);
        el("line", { class: "p-badx", x1: x + r, y1: y - r, x2: x - r, y2: y + r }, L.marks);
      });
      if (v.code !== "WRONG_TRAY") {   // WRONG_TRAY is labelled on the tray itself
        const txt = `✕ REFUSED: ${reason(v)}`;
        const lg = el("g", {}, L.marks);
        const bg = el("rect", { class: "p-lbl-bg", x: 0, y: 0, width: 10, height: 36 }, lg);
        const t = el("text", { class: "p-lbl", x: 0, y: 0 }, lg, txt);
        const w = t.getBBox().width + 28, lx = -w / 2, ly = VIEW.v0 + 8;
        bg.setAttribute("x", lx); bg.setAttribute("y", ly); bg.setAttribute("width", w);
        t.setAttribute("x", lx + 14); t.setAttribute("y", ly + 25);
      }
    }
  });
}

let lastFrame = performance.now();
function frame(now) {
  const dt = Math.min(0.1, (now - lastFrame) / 1000);
  lastFrame = now;
  if (S.tcp && L.tcpG) {
    if (!S.shown) S.shown = S.tcp.slice();
    const k = 1 - Math.exp(-dt * 10);
    for (let i = 0; i < 3; i++) S.shown[i] += (S.tcp[i] - S.shown[i]) * k;
    const x = U(S.shown), y = V(S.shown);
    L.tcpG.setAttribute("transform", `translate(${x.toFixed(1)},${y.toFixed(1)})`);
    L.arm.setAttribute("x2", x); L.arm.setAttribute("y2", y);
  }
  requestAnimationFrame(frame);
}

/* ------------------------------------------------------------ panels */
function stBox(id, cls, text) {
  $("st-" + id).className = "st" + (cls ? " " + cls : "");
  $(id).textContent = text;
}

function renderHeader() {
  const lk = S.link;
  stBox("arbiter", S.epoch == null ? "warn" : "", S.epoch == null ? "no contact" : "running");
  const ss = S.session;
  const live = ss && (ss.state === "open" || ss.state === "hello");   /* arbiterd sends open, hello, closed */
  stBox("policy", ss && !live ? "warn" : "", !ss ? "not connected" : live ? "connected" : "restarting");
  let txt, cls = "";
  if (!S.server) { txt = "UI server down"; cls = "bad"; }
  else if (lk.state === "up") txt = lk.source.startsWith("link") ? "live" : lk.source.startsWith("replay") ? "replay" : lk.source;
  else if (lk.state === "ended") txt = "replay finished";
  else { txt = "down, reconnecting"; cls = "bad"; }
  stBox("link", cls, txt);
  const off = !S.server || (lk.state !== "up" && lk.state !== "ended");
  $("offline").classList.toggle("hidden", !off);
  $("offline-detail").textContent = S.server ? `${lk.source} · ${lk.detail || ""}` : "ui/server.py is not reachable";
  const readOnly = lk.source.startsWith("replay") || lk.state !== "up" || !S.server;
  for (const id of ["btn-a", "btn-b", "btn-cancel"]) {
    $(id).disabled = readOnly;
    $(id).title = lk.source.startsWith("replay") ? "replay is read-only" : "";
  }
}

function renderBand() {
  const v = S.last, band = $("band");
  if (!v) {
    band.className = "band idle";
    setIcon($("band-icon"), "i-none");
    $("band-word").textContent = "WAITING";
    $("band-main").textContent = "Waiting for the first proposal";
    $("band-sub").textContent = "The policy has not proposed a move yet.";
    $("band-tag").textContent = "";
    return;
  }
  const [main, sub] = headline(v);
  band.className = "band " + (v.ok ? "allowed" : "refused");
  setIcon($("band-icon"), v.ok ? "i-check" : "i-x");
  $("band-word").textContent = v.ok ? "ALLOWED" : "REFUSED";
  $("band-main").textContent = main;
  $("band-sub").textContent = sub;
  renderArm();
}
function renderArm() {
  const moving = S.exec && !S.exec.done && S.last && S.last.ok && S.exec.seq === S.last.seq;
  $("band-tag").textContent = moving ? "Arm: moving" : "Arm: holding";
}

function renderJob() {
  const j = S.job, card = $("permit");
  const st = j ? j.state : "NONE";
  card.className = "panel permit st-" + st;
  $("permit-id").textContent = j ? `No. ${j.id}` : "";
  $("permit-job").textContent = j && st !== "ENDED" ? `JOB ${j.name}` : "NO JOB";
  $("permit-task").textContent = j && st !== "ENDED" ? `block → tray ${j.tray}` : j ? `Job ${j.name} ended` : "No job authorised";
  $("permit-auth").textContent = !j ? "Nothing may move until the operator button grants a job." :
    st === "ACTIVE" ? `${WHY[j.why] || "Authorised by operator button"} · only tray ${j.tray} may be entered` :
    st === "SUSPENDED" ? WHY["session-ended"] :
    `${WHY[j.why] || "Ended"}. Nothing may move.`;
  const label = { ACTIVE: "ACTIVE", SUSPENDED: "SUSPENDED", ENDED: "ENDED", NONE: "NO JOB" }[st] || st;
  const ic = { ACTIVE: "i-check", SUSPENDED: "i-pause", ENDED: "i-stop", NONE: "i-none" }[st] || "i-none";
  const ps = $("permit-state");
  ps.innerHTML = ""; icon(ic, ps); h("span", "", ps, label);
  ps.classList.toggle("hidden", st === "NONE");
  const used = j ? j.chunks || 0 : 0, bud = j ? j.budget || 0 : 0;
  $("budget-txt").textContent = j && bud ? `${used} of ${bud} chunks` : "–";
  $("budget-bar").style.width = bud ? `${Math.min(100, (100 * used) / bud)}%` : "0";
  updateTrays();
}

function renderPending() {
  const p = S.pending;
  $("pending").classList.toggle("hidden", !p);
  if (p) $("pend-job").textContent = `Job ${p}`;
  $("btn-a").classList.toggle("is-pending", p === "A");
  $("btn-b").classList.toggle("is-pending", p === "B");
}

function renderCounts() {
  const c = S.counts || {};
  const refused = Object.values(c.refused || {}).reduce((a, b) => a + (+b || 0), 0);
  $("counts").textContent = `${c.proposed || 0} proposed · ${c.accepted || 0} allowed · ${refused} refused`;
}

function feedRow(v, latest) {
  const li = document.createElement("li");
  li.className = "srow " + (v.ok ? "ok" : "bad") + (latest ? " latest" : "");
  h("span", "seq", li, `#${v.seq}`);
  h("span", "tgt", li, target(v));
  const cell = h("span", "", li);
  const vd = h("span", "vd " + (v.ok ? "ok" : "bad"), cell);
  icon(v.ok ? "i-check" : "i-x", vd); h("span", "", vd, v.ok ? "ALLOWED" : "REFUSED");
  h("span", "why", li, reason(v));
  return li;
}
function renderFeed() {
  const f = $("feed");
  f.innerHTML = "";
  if (!S.verdicts.length) { h("li", "feed-empty", f, "No proposals yet."); return; }
  S.verdicts.slice().reverse().slice(0, MAX_FEED).forEach((v, i) => f.appendChild(feedRow(v, i === 0)));
  const limit = f.offsetHeight;
  while (f.lastChild && f.lastChild.offsetTop + f.lastChild.offsetHeight > limit + 1) f.lastChild.remove();
}

function setNote(n) {
  S.note = n;
  const c = $("note");
  if (!n || !n.text) { c.classList.add("hidden"); return; }
  c.classList.remove("hidden");
  $("note-text").textContent = n.text;
}

/* ------------------------------------------------------------ events */
function addVerdict(v) {
  const key = pathKey(v.path);
  // "same proposal" cue: refused under one job (WRONG_TRAY / JOB_SUSPENDED), later allowed,
  // byte for byte, under a different job. The first WRONG_TRAY refusal wins.
  if (!v.ok && key && v.job && (v.code === "WRONG_TRAY" || v.code === "JOB_SUSPENDED")) {
    const prev = S.refusedByKey.get(key);
    if (!prev || (prev.code !== "WRONG_TRAY" && v.code === "WRONG_TRAY")) S.refusedByKey.set(key, { seq: v.seq, job: v.job, code: v.code });
  }
  if (v.ok && key && S.refusedByKey.has(key)) {
    const r = S.refusedByKey.get(key);
    if (r.job && r.job !== v.job) v.sameAs = r;
  }
  S.verdicts.push(v);
  if (S.verdicts.length > 200) S.verdicts.shift();
  if (v.path && v.path.length) { S.paths.push(v); if (S.paths.length > MAX_PATHS) S.paths.shift(); }
  S.last = v;
}

function onHello(e) {
  const geoChanged = JSON.stringify([e.cell, e.trays, e.pick]) !== JSON.stringify(S.geo && [S.geo.cell, S.geo.trays, S.geo.pick]);
  const epochChanged = S.epoch !== null && e.epoch !== S.epoch;
  S.geo = { cell: e.cell, pick: e.pick, trays: e.trays || {}, jobs: e.jobs || [], tray_margin: e.tray_margin || 0 };
  S.epoch = e.epoch; S.job = e.job || null; S.pending = e.pending || null;
  if (e.counts) S.counts = e.counts;
  if (e.tcp) { S.tcp = e.tcp.slice(); if (!S.shown || epochChanged) S.shown = e.tcp.slice(); }
  if ("session" in e) S.session = e.session;
  if (e.link) S.link = e.link;
  if (geoChanged || !L.trays) buildMap();
  if (e.recent || epochChanged) {
    S.verdicts = []; S.paths = []; S.refusedByKey = new Map(); S.trail = []; S.last = null;
    for (const v of e.recent || []) addVerdict(v);
  }
  if ("exec" in e) S.exec = e.exec;
  if ("note" in e) setNote(e.note);
  else if (epochChanged) setNote(null);
  renderAll();
}

function renderAll() { renderHeader(); renderJob(); renderPending(); renderCounts(); renderFeed(); renderBand(); drawPaths(); }

function handle(e) {
  switch (e.ev) {
    case "hello": onHello(e); break;
    case "job": S.job = e.job; renderJob(); break;
    case "request": S.pending = e.pending || null; renderPending(); break;
    case "session": S.session = { sid: e.sid, state: e.state, name: e.name }; renderHeader(); break;
    case "verdict": addVerdict(e); renderFeed(); renderBand(); updateTrays(); drawPaths(); break;
    case "exec": {
      const prev = S.exec; S.exec = e;
      if (!prev || prev.seq !== e.seq || prev.step !== e.step) drawPaths();
      renderArm();
      break;
    }
    case "state":
      if (e.tcp) {
        S.tcp = e.tcp.slice();
        S.trail.push(e.tcp); if (S.trail.length > 60) S.trail.shift();
      }
      break;
    case "counts": S.counts = { proposed: e.proposed, accepted: e.accepted, refused: e.refused || {} }; renderCounts(); break;
    case "link": S.link = e; renderHeader(); break;
    case "note": setNote(e); break;
    default: break; // unknown events are ignored (forward compatible)
  }
}

/* ------------------------------------------------------------ transport */
function connect() {
  const es = new EventSource("/events");
  es.onopen = () => { S.server = true; renderHeader(); };
  es.onmessage = (m) => {
    let e;
    try { e = JSON.parse(m.data); } catch (_) { return; }
    try { handle(e); } catch (err) { console.warn("event handling failed", e && e.ev, err); }
  };
  es.onerror = () => { S.server = false; renderHeader(); };
}

async function post(url, body, label) {
  const st = $("act-status");
  st.className = "act-note";
  try {
    const r = await fetch(url, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) });
    const j = await r.json().catch(() => ({}));
    if (!r.ok || !j.ok) throw new Error(j.error || r.statusText);
    st.textContent = `Sent ${j.sent}. ${label}`;
  } catch (err) {
    st.className = "act-note err";
    st.textContent = `Not sent: ${err.message}`;
  }
}
$("btn-a").onclick = () => post("/api/request", { job: "A" }, "Waiting for the operator button.");
$("btn-b").onclick = () => post("/api/request", { job: "B" }, "Waiting for the operator button.");
$("btn-cancel").onclick = () => post("/api/cancel", {}, "Request withdrawn.");

renderAll();
connect();
requestAnimationFrame(frame);
