// Capture the actual standalone console. One Chromium process, no web server or npm packages.
import { spawn } from "node:child_process";
import { mkdtemp, mkdir, rm, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const directory = dirname(dirname(fileURLToPath(import.meta.url)));
const states = ["allowed-a", "refused", "pending", "allowed-b", "comparison"];
const key = process.argv[2] || "all";
if (key !== "all" && !states.includes(key)) throw Error("Choose all or " + states.join(", "));
const profile = await mkdtemp(join(tmpdir(), "sleeper-v2-"));
const chrome = spawn(process.env.CHROME || "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", [
  "--headless=new", "--disable-gpu", "--disable-background-networking", "--no-first-run",
  "--remote-debugging-pipe", "--hide-scrollbars", "--user-data-dir=" + profile, "about:blank"
], { stdio: ["ignore", "ignore", "ignore", "pipe", "pipe"] });
const out = join(directory, "screenshots");
const pending = new Map();
let sequence = 0, buffer = "", sessionId;
function call(method, params = {}, session = sessionId) {
  const id = ++sequence;
  return new Promise((resolve, reject) => {
    pending.set(id, {resolve, reject});
    chrome.stdio[3].write(JSON.stringify({id,method,params,sessionId:session}) + "\0");
  });
}
chrome.stdio[4].setEncoding("utf8");
chrome.stdio[4].on("data", chunk => {
  buffer += chunk;
  for (let end; (end = buffer.indexOf("\0")) !== -1;) {
    const message = JSON.parse(buffer.slice(0,end)); buffer = buffer.slice(end + 1);
    const entry = pending.get(message.id);
    if (!entry) continue;
    pending.delete(message.id);
    if (message.error) entry.reject(Error(message.error.message)); else entry.resolve(message.result);
  }
});
chrome.on("exit", () => { for (const p of pending.values()) p.reject(Error("Chromium exited")); });
chrome.on("error", e => { for (const p of pending.values()) p.reject(e); });
const sleep = ms => new Promise(resolve => setTimeout(resolve,ms));
async function evaluate(expression) {
  const result = await call("Runtime.evaluate", { expression, returnByValue:true, awaitPromise:true });
  if (result.exceptionDetails) throw Error(result.exceptionDetails.exception?.description || result.exceptionDetails.text);
  return result.result.value;
}
try {
  await mkdir(out, {recursive:true});
  const {targetId} = await call("Target.createTarget", {url:"about:blank"});
  ({sessionId} = await call("Target.attachToTarget", {targetId, flatten:true}));
  await call("Emulation.setDeviceMetricsOverride", {width:1920,height:1080,deviceScaleFactor:1,mobile:false});
  for (const state of key === "all" ? states : [key]) {
    const url = pathToFileURL(join(directory,"index.html"));
    url.searchParams.set(state === "comparison" ? "view" : "state", state);
    await call("Page.navigate", {url:url.href});
    const ready = `location.href === ${JSON.stringify(url.href)} && document.readyState === "complete" && (document.querySelector('[aria-current="page"]') !== null)`;
    let attempts = 0;
    while (!await evaluate(ready)) {
      if (++attempts > 120) throw Error("Page did not finish loading");
      await sleep(50);
    }
    await evaluate("document.fonts.ready.then(() => new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve))))");
    await evaluate("Promise.all(document.getAnimations().map(a => a.finished.catch(() => {})))");
    const clipped = await evaluate("document.documentElement.scrollHeight > 1081 || document.documentElement.scrollWidth > 1920");
    if (clipped) throw Error("Console extends past the capture area in " + state);
    const { data } = await call("Page.captureScreenshot", {format:"png",captureBeyondViewport:false});
    const file = join(out,state + ".png");
    await writeFile(file,Buffer.from(data,"base64"));
    console.log(file);
  }
} finally {
  const exited = new Promise(resolve => chrome.once("close", resolve));
  chrome.kill();
  if (chrome.exitCode === null && !chrome.signalCode) await exited;
  await rm(profile,{recursive:true,force:true,maxRetries:3,retryDelay:100});
}
