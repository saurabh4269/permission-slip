"use strict";

const $ = id => document.getElementById(id);
const run = window.recordedRun;
const params = new URLSearchParams(location.search);
const bridge = params.get("source") === "bridge" && location.protocol !== "file:";
const checkpoints = Object.keys(run.marks);
let checkpoint = checkpoints.includes(params.get("state")) ? params.get("state") : "refused";
let comparing = params.get("view") === "comparison";
let online = false;
let posting = false;
let state = {};
let poseUrl = "", poseKey = "", loadingPose = false, poseSupported = true;

function escape(value) {
  return String(value ?? "—").replace(/[&<>"']/g, ch => ({"&":"&amp;","<":"&lt;",">":"&gt;",'"':"&quot;","'":"&#39;"}[ch]));
}
document.body.insertAdjacentHTML("afterbegin", '<svg xmlns="http://www.w3.org/2000/svg" width="0" height="0" style="position:absolute" aria-hidden="true"><defs>' + window.lucideSymbols + '</defs></svg>');
function icon(name) {
  return '<svg class="icon" aria-hidden="true" focusable="false" viewBox="0 0 24 24"><use href="#glyph-' + name + '"/></svg>';
}
for (const el of document.querySelectorAll("[data-icon]")) el.outerHTML = icon(el.dataset.icon);
function apply(s, event) {
  switch (event.ev) {
    case "hello": {
      const restarting = event.counts?.proposed === 0 && s.counts?.proposed > 0;
      const previous = s.epoch === event.epoch && !restarting ? s.recent : [];
      const link = event.link || s.link;
      Object.assign(s, { ...event, recent: [...(event.recent || previous || [])], link });
      break;
    }
    case "job": s.job = event.job; break;
    case "request": s.pending = event.pending; break;
    case "counts": s.counts = event; break;
    case "verdict": s.recent = [...(s.recent || []), event].slice(-60); break;
    case "exec": s.exec = event; break;
    case "state": s.q = event.q; s.tcp = event.tcp; break;
    case "link": s.link = event; break;
  }
}
function recordedState(key) {
  const snapshot = {};
  for (const event of run.events.slice(0, run.marks[key] + 1)) apply(snapshot, event);
  return snapshot;
}

function destination(v, s) {
  const named = /(?:^|\s)tray=([^\s]+)/.exec(v.detail || "");
  if (named) return "Tray " + named[1];
  const point = v.path?.at(-1);
  if (!point) return "—";
  function inside(bounds, margin = 0) {
    return bounds && point[0] >= bounds[0] - margin && point[0] <= bounds[1] + margin &&
      point[1] >= bounds[2] - margin && point[1] <= bounds[3] + margin;
  }
  for (const [name, bounds] of Object.entries(s.trays || {})) {
    if (inside(bounds, s.tray_margin)) return "Tray " + name;
  }
  return inside(s.pick) ? "Pick zone" : "Workcell";
}

function project(xyz) {
  const c = run.camera;
  const delta = xyz.map((value, i) => value - c.origin[i]);
  const [x, y, z] = c.rotation.map(row => row.reduce((sum, value, i) => sum + value * delta[i], 0));
  return [c.width / 2 - c.focal * x / z, c.height / 2 + c.focal * y / z];
}
function camera(el, key, live = false, verdict = null) {
  const identity = key + (live ? "-stream" : "");
  if (el.dataset.plate === identity && el.drawnVerdict === verdict) return;
  el.dataset.plate = identity;
  el.drawnVerdict = verdict;
  const plate = run.plates[key];
  const refused = live ? verdict && !verdict.ok : key === "refused";
  const line = refused ? "#9f1f51" : "#1f4436";
  const path = live ? (verdict?.path || []).map(project) : plate.path;
  const endpoint = path.at(-1);
  const recordedVerdict = !live && endpoint ? recordedState(key).recent.at(-1) : verdict;
  const target = recordedVerdict?.path?.at(-1);
  const floor = target ? project([target[0], target[1], .009]) : null;
  const points = path.map(p => p.join(",")).join(" ");
  const route = endpoint ? `<line x1="${endpoint[0]}" y1="${endpoint[1]}" x2="${floor[0]}" y2="${floor[1]}" stroke="${line}" opacity=".60" stroke-width="2" stroke-dasharray="2 6"/>
    <polyline points="${points}" fill="none" stroke="#f5f3e9" stroke-width="7" opacity=".78"/>
    <polyline points="${points}" fill="none" stroke="${line}" stroke-width="4" stroke-linecap="round" stroke-dasharray="8 8"/>
    <circle cx="${endpoint[0]}" cy="${endpoint[1]}" r="7" fill="${line}" stroke="#f8f6ec" stroke-width="3"/>` : "";
  const trayPoints = live && state.trays ? Object.fromEntries(Object.entries(state.trays).map(([name,b]) =>
    [name, project([(b[0]+b[1])/2,(b[2]+b[3])/2,.006])])) : plate.trays;
  const trays = Object.entries(trayPoints).map(([name, [x, y]]) => {
    const dir = x < run.camera.width / 2 ? -1 : 1;
    const start = x + dir*44, labelX = x + dir*172;
    return `<path d="M ${start} ${y+5} l ${dir*66} 18 h ${dir*53}" fill="none" stroke="#565b4e" stroke-width="2"/>
      <text x="${labelX}" y="${y+31}" text-anchor="${dir > 0 ? "start":"end"}" font-family="Plex, monospace" font-size="29" letter-spacing=".65" fill="#30352d">TRAY ${escape(name)}</text>`;
  }).join("");
  const src = live && poseUrl ? poseUrl : "assets/cell/" + key + ".webp";
  el.innerHTML = `<div class="plate-figure"><svg viewBox="${el.id === "cell-camera" ? "-100" : "0"} 0 2048 665" preserveAspectRatio="xMidYMid slice" role="img" aria-label="MuJoCo model of the SO-101 and labelled trays, with the arbiter proposal path when available.">
    <image class="cell-image" href="${src}" width="2048" height="665"/>${route}${trays}</svg></div>
`;
}

// The bridge produces these snapshots from SSE joint feedback. One in-flight render per browser.
async function updatePose() {
  if (!bridge || !online || !poseSupported || loadingPose || !state.q?.length || comparing) return;
  const key = state.q.join(",");
  if (poseKey === key) return;
  loadingPose = true;
  try {
    const response = await fetch("/api/pose?joints=" + encodeURIComponent(key));
    if (response.status === 501 || response.status === 404) { poseSupported = false; return; }
    if (!response.ok) return;
    const nextUrl = URL.createObjectURL(await response.blob());
    const preload = new Image();
    preload.src = nextUrl;
    try { await preload.decode(); } catch { URL.revokeObjectURL(nextUrl); return; }
    const prev = poseUrl;
    poseUrl = nextUrl; poseKey = key;
    $("cell-camera").querySelector(".cell-image")?.setAttribute("href", poseUrl);
    $("camera-mode").textContent = "STREAMED POSE";
    if (prev) URL.revokeObjectURL(prev);
  } catch { /* Stream and bridge status are reported independently in the console. */ }
  finally {
    loadingPose = false;
    if (poseKey === key && state.q?.join(",") !== key) updatePose();
  }
}

function stamp(ok) {
  return `<div class="stamp ${ok ? "allowed" : "refused"}"><b>${ok ? "OK" : "NOPE"}</b><small>${icon(ok ? "check" : "x")}${ok ? "Allowed" : "Refused"}</small></div>`;
}
function physicalButton() {
  return `<div class="press-plate" role="img" aria-label="Physical confirm button at the robot cell"><span class="button-assembly"><span class="button-cap">${icon("hand")}</span></span><b>Cell button</b></div>`;
}
const refusalCopy = {
  NO_JOB: ["Where’s the ticket?", "The operator must grant a job first."],
  JOB_SUSPENDED: ["The ticket is suspended.", "The policy disconnected. The operator must grant another job."],
  JOB_EXPIRED: ["This ticket has expired.", "The arm needs a fresh job ticket."],
  STEP_JUMP: ["That jump is too big.", "The arm would move too far in one step."],
  FIRST_JUMP: ["Too far to start.", "The first step starts too far from the arm."],
  TABLE_KEEPOUT: ["Mind the table.", "The proposed move crosses the table clearance limit."],
  JOINT_LIMIT: ["That joint stops here.", "The move exceeds a joint’s travel limit."],
  OUT_OF_CELL: ["Outside the workcell.", "Part of the move leaves the permitted area."],
  NOT_FINITE: ["Unreadable move.", "The proposal contains an invalid joint value."],
  BAD_FORMAT: ["Unreadable move.", "The arbiter could not read the proposal."]
};
function copyFor(s, v, key, down) {
  if (down) return ["Stream offline.", "Waiting for the arbiter connection."];
  if (s.pending) return ["Press the button to confirm.", "Only the cell button can grant job " + s.pending + "."];
  if (!v) return ["Waiting for a move.", "The policy has yet to propose a move."];
  if (key === "allowed-b") return ["Same move. New ticket.", "Job B lets the arm enter tray B."];
  if (v.ok) {
    const dest = destination(v,s);
    return [dest.startsWith("Tray ") ? "Go to tray " + dest.slice(5) + "." : "Move approved.", "Job " + v.job + " covers this move."];
  }
  if (v.code === "WRONG_TRAY") {
    const tray = s.jobs?.find(j => j.name === v.job)?.tray || v.job;
    return ["Wrong tray.", "Job " + v.job + " only covers tray " + tray + "."];
  }
  return refusalCopy[v.code] || ["Move refused.", "The proposal failed the motion checks."];
}
function technicalLine(s, v, key, down) {
  if (down) return "Connection lost";
  if (s.pending || !v || v.ok) return "";
  return v.code || "";
}
function renderSeal(area, content, key) {
  if (area.dataset.key !== key) {
    area.dataset.key = key;
    area.innerHTML = content;
  }
}
// Code 39 narrow/wide bars encode the real job and permit number.
const bars = {"0":0x034,"1":0x121,"2":0x061,"3":0x160,"4":0x031,"5":0x130,"6":0x070,"7":0x025,"8":0x124,"9":0x064,A:0x109,B:0x049,"*":0x094};
function barcode(value) {
  if (!value || [...value].some(char => !(char in bars))) return "";
  let x = 0, rects = "";
  for (const char of "*" + value + "*") {
    for (let bit=8; bit>=0; bit--) {
      const w = bars[char] & (1 << bit) ? 3 : 1;
      if (bit % 2 === 0) rects += `<rect x="${x}" width="${w}" height="30"/>`;
      x += w;
    }
    x++;
  }
  return `<svg viewBox="0 0 ${x} 30" preserveAspectRatio="none" fill="currentColor">${rects}</svg>`;
}
function renderTicket(s, v, down) {
  const current = s.job;
  const name = s.pending || current?.name;
  const tray = s.pending ? s.jobs?.find(j => j.name === s.pending)?.tray || s.pending : current?.tray;
  $("ticket-type").textContent = s.pending ? "Job request" : current && current.state !== "ACTIVE" ? current.state : "Job ticket";
  $("job-title").textContent = name ? "Job " + name : "No job";
  $("permit-desc").textContent = name ? "Block → tray " + tray : "Awaiting grant";
  const value = name ? name + (s.pending ? "" : current?.id ?? "") : "";
  if ($("barcode").dataset.value !== value) {
    $("barcode").dataset.value = value;
    $("barcode").innerHTML = barcode(value);
  }
  $("stub-label").textContent = s.pending ? "Grant" : "Proposed";
  const dest = down ? "Offline" : s.pending ? "Pending" : v ? destination(v,s) : "—";
  $("stub-value").innerHTML = icon(s.pending ? "circle-pause" : "route") + escape(dest);
}

function renderLog(s) {
  const counts = s.counts;
  const refused = Object.values(counts?.refused || {}).reduce((sum,b) => sum + Number(b), 0);
  $("totals").textContent = counts ? counts.proposed + " total · " + counts.accepted + " allowed · " + refused + " refused" : "—";
  $("coordinates").textContent = s.tcp ? s.tcp.map((v,i) => "XYZ"[i] + " " + Number(v*1000).toFixed(1)).join(" · ") + " mm" : "—";
  $("permit-state").textContent = s.job ? "Job " + s.job.name + " · " + s.job.state : "No active job";
  $("budget").textContent = s.job ? s.job.chunks + " / " + s.job.budget : "—";
  $("ledger-rows").innerHTML = (s.recent || []).slice().reverse().map(v => `<tr><td>${escape(v.sid)} / ${escape(v.seq)}</td><td>${escape(destination(v,s))}</td><td>${v.ok ? "Allowed" : "Refused"}</td><td>${escape(v.code || (v.ok ? "OK" : "REFUSE"))}</td></tr>`).join("") || '<tr><td colspan="4">Awaiting proposal</td></tr>';
}
function mayRequest() {
  return bridge && online && state.link?.state === "up" && !state.link.source?.startsWith("replay");
}
function renderRequests() {
  const area = $("requests");
  area.hidden = !bridge;
  if (area.hidden) return;
  const buttons = (state.jobs || []).map(j => [j.name, "Request job " + j.name]);
  buttons.push(["", "Cancel request"]);
  const group = $("request-keys");
  const key = JSON.stringify(buttons);
  if (group.dataset.key !== key) {
    group.dataset.key = key;
    group.replaceChildren(...buttons.map(([job, label]) => {
      const button = document.createElement("button");
      button.textContent = label;
      button.dataset.job = job;
      button.onclick = () => requestJob(job);
      return button;
    }));
  }
  for (const button of group.children) button.disabled = !mayRequest() || posting || (button.dataset.job ? button.dataset.job === state.pending : !state.pending);
}
async function requestJob(job) {
  if (!mayRequest() || posting) return;
  posting = true;
  renderRequests();
  try {
    const response = await fetch(job ? "/api/request" : "/api/cancel", {
      method:"POST", headers:{"Content-Type":"application/json"}, body: JSON.stringify(job ? {job} : {})
    });
    const reply = await response.json();
    $("request-message").textContent = reply.ok ? (job ? "Request sent for job " + job + "." : "Cancellation sent.") : reply.error || "The bridge refused the request.";
  } catch { $("request-message").textContent = "The request could not reach the bridge."; }
  finally { posting = false; renderRequests(); }
}
function renderConsole() {
  const replayDone = online && state.link?.state === "ended";
  const down = bridge && !replayDone && (!online || state.link?.state !== "up");
  const source = state.link?.source || "";
  $("source-text").textContent = !bridge ? "Recorded" : down ? "Offline" : replayDone ? "Replay ended" : source.startsWith("fake") ? "Scripted feed" : source.startsWith("replay") ? "Replay" : "Live stream";
  const key = bridge ? null : checkpoint;
  const v = state.recent?.at(-1);
  const copy = copyFor(state,v,key,down);
  $("page-title").textContent = copy[0]; $("page-description").textContent = copy[1];
  camera($("cell-camera"), key || "refused", bridge, bridge && !state.pending && !down ? v : null);
  $("camera-mode").textContent = bridge ? (poseUrl ? "STREAMED POSE" : "REFERENCE POSE") : "RECORDED POSE";
  const seal = down ? "" : state.pending ? physicalButton() : v ? stamp(v.ok) : "";
  renderSeal($("seal-area"), seal, down ? "offline" : state.pending ? "button" : v ? v.sid + "/" + v.seq + "/" + v.ok : "waiting");
  const tech = technicalLine(state,v,key,down);
  $("decision-tech").innerHTML = tech ? icon("square-terminal") + escape(tech) : "";
  renderTicket(state,v,down);
  if ($("details").open) renderLog(state);
  renderRequests();
  if (bridge && !down) updatePose();
}
$("details").ontoggle = () => { if ($("details").open) renderLog(state); };

function renderComparison() {
  $("compare-cards").innerHTML = ["refused","allowed-b"].map((key, index) => {
    const v = recordedState(key).recent.at(-1);
    return `<article class="pair-card"><header class="card-head"><h2>${icon("lock-keyhole")}Job ${escape(v.job)}</h2><span class="job-dest">Block → tray ${escape(v.job)}</span></header>
      <div class="cell-camera" id="compare-camera-${index}"></div><div class="seal-area">${stamp(v.ok)}</div></article>`;
  }).join("");
  camera($("compare-camera-0"), "refused");
  camera($("compare-camera-1"), "allowed-b");
  $("proof-line").innerHTML = icon("fingerprint") + escape("Same move, byte for byte") + ' <small class="proof-hash">' + escape(run.fingerprint) + "</small>";
}
function renderPage() {
  $("console-view").hidden = comparing;
  $("comparison-view").hidden = !comparing;
  $("checkpoint-field").hidden = comparing || bridge;
  $("checkpoint").value = checkpoint;
  for (const button of $("checkpoint-keys").children) button.setAttribute("aria-pressed", String(button.value === checkpoint));
  $("console-tab").setAttribute("aria-current", comparing ? "false" : "page");
  $("compare-tab").setAttribute("aria-current", comparing ? "page" : "false");

  if (comparing) {
    $("source-text").textContent = "Recorded";
    $("page-title").textContent = "Same move. Two verdicts.";
    $("page-description").textContent = "A new job ticket lets the arm reach tray B.";
    renderComparison();
  } else renderConsole();
}
function saveView() {
  const url = new URL(location.href);
  if (comparing) url.searchParams.set("view","comparison");
  else url.searchParams.delete("view");
  if (!bridge) url.searchParams.set("state", checkpoint);
  history.replaceState(null, "", url);
}
$("console-tab").onclick = () => { comparing = false; saveView(); renderPage(); };
$("compare-tab").onclick = () => { comparing = true; saveView(); renderPage(); };
function selectCheckpoint(key) {
  checkpoint = key; state = recordedState(key); saveView(); renderPage();
}
$("checkpoint").onchange = e => selectCheckpoint(e.target.value);
for (const [key, label] of [["allowed-a","Job A"],["refused","Wrong tray"],["pending","Button"],["allowed-b","Replay B"]]) {
  const button = document.createElement("button");
  button.value = key; button.textContent = label;
  button.onclick = () => selectCheckpoint(key);
  $("checkpoint-keys").append(button);
}

if (bridge) {
  let scheduled = false;
  const refresh = () => {
    if (!comparing && !scheduled) {
      scheduled = true;
      requestAnimationFrame(() => { scheduled = false; if (!comparing) renderConsole(); });
    }
  };
  const events = new EventSource("/events");
  events.onmessage = e => { online = true; apply(state, JSON.parse(e.data)); refresh(); };
  events.onerror = () => { online = false; refresh(); };
} else state = recordedState(checkpoint);
renderPage();
