// Record the operator UI as timestamped JPEG frames (Chrome DevTools screencast; no deps, Node 22+).
//   node ui/tools/rec.mjs URL OUT_DIR        stops on SIGTERM/SIGINT
// Each frame is OUT_DIR/<epoch_ms>.jpg; Chrome only sends a frame when the page changes, so a
// compositor should hold the latest frame at or before a given time.
import { spawn } from "node:child_process";
import { writeFileSync, mkdirSync, mkdtempSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
const [url, out] = process.argv.slice(2);
mkdirSync(out, { recursive: true });
const CHROME = process.env.CHROME || "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome";
const port = 9300 + Math.floor(Math.random() * 500);
const chrome = spawn(CHROME, ["--headless=new", "--disable-gpu", "--hide-scrollbars", `--remote-debugging-port=${port}`,
  `--user-data-dir=${mkdtempSync(join(tmpdir(), "sa-rec-"))}`, "--window-size=1920,1080", "about:blank"], { stdio: "ignore" });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let target;
for (let i = 0; i < 80 && !target; i++) {
  try { target = (await (await fetch(`http://127.0.0.1:${port}/json`)).json()).find((t) => t.type === "page"); } catch { await sleep(200); }
}
const ws = new WebSocket(target.webSocketDebuggerUrl);
await new Promise((r) => (ws.onopen = r));
let id = 0, n = 0; const pending = new Map();
const cmd = (method, params = {}) => new Promise((r) => { pending.set(++id, r); ws.send(JSON.stringify({ id, method, params })); });
ws.onmessage = (m) => {
  const d = JSON.parse(m.data);
  if (d.id && pending.has(d.id)) { pending.get(d.id)(d.result); pending.delete(d.id); return; }
  if (d.method === "Page.screencastFrame") {
    const { data, metadata, sessionId } = d.params;
    const ms = Math.round((metadata.timestamp || Date.now() / 1000) * 1000);
    writeFileSync(join(out, `${ms}.jpg`), Buffer.from(data, "base64"));
    n++;
    cmd("Page.screencastFrameAck", { sessionId });
  }
};
await cmd("Emulation.setDeviceMetricsOverride", { width: 1920, height: 1080, deviceScaleFactor: 1, mobile: false });
await cmd("Page.navigate", { url });
await sleep(1500);
await cmd("Page.startScreencast", { format: "jpeg", quality: 88, maxWidth: 1920, maxHeight: 1080, everyNthFrame: 1 });
console.log("recording", url, "->", out);
const stop = async () => {
  try { await cmd("Page.stopScreencast"); } catch {}
  console.log("frames", n);
  ws.close(); chrome.kill(); process.exit(0);
};
process.on("SIGTERM", stop); process.on("SIGINT", stop);
setInterval(() => {}, 1000);
