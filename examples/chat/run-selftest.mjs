// Runs the page's self-test in headless Chrome and exits 0 if every check passes.
//
// Usage: node examples/chat/run-selftest.mjs [SERVER] [CHANNEL] [SCREENSHOT.png]
//   SERVER   default ws://localhost:1035
//   CHANNEL  default scribblechat_channel
// Needs Node 22+ (built-in WebSocket) and Chrome or Chromium; set CHROME_PATH
// if it is not in a standard location. No npm packages.
import { spawn } from "node:child_process";
import { existsSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const [server = "ws://localhost:1035", channel = "scribblechat_channel", screenshot] =
  process.argv.slice(2);
const debugPort = 9222 + Math.floor(Math.random() * 1000);
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

function findChrome() {
  const candidates = [
    process.env.CHROME_PATH,
    "/usr/bin/google-chrome",
    "/usr/bin/google-chrome-stable",
    "/usr/bin/chromium",
    "/usr/bin/chromium-browser",
    "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
    "C:/Program Files/Google/Chrome/Application/chrome.exe",
    "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe",
  ];
  const found = candidates.find((path) => path && existsSync(path));
  if (!found) throw new Error("Chrome not found; set CHROME_PATH");
  return found;
}

// Minimal Chrome DevTools Protocol client over the built-in WebSocket.
async function connectToPage() {
  for (let attempt = 0; attempt < 150; attempt += 1) {
    if (chrome.exitCode !== null) throw new Error(`Chrome exited with code ${chrome.exitCode}`);
    try {
      const targets = await (await fetch(`http://127.0.0.1:${debugPort}/json/list`)).json();
      const page = targets.find((t) => t.type === "page");
      if (page) {
        const ws = new WebSocket(page.webSocketDebuggerUrl);
        await new Promise((resolve, reject) => { ws.onopen = resolve; ws.onerror = reject; });
        return ws;
      }
    } catch { /* Chrome still starting */ }
    await sleep(200);
  }
  throw new Error("could not reach Chrome's debugging port");
}

function protocol(ws) {
  let nextId = 0;
  const pending = new Map();
  ws.onmessage = (event) => {
    const message = JSON.parse(event.data);
    const settle = pending.get(message.id);
    if (!settle) return;
    pending.delete(message.id);
    if (message.error) settle.reject(new Error(message.error.message));
    else settle.resolve(message.result);
  };
  const send = (method, params = {}) => new Promise((resolve, reject) => {
    nextId += 1;
    pending.set(nextId, { resolve, reject });
    ws.send(JSON.stringify({ id: nextId, method, params }));
  });
  const evaluate = async (expression) =>
    (await send("Runtime.evaluate", { expression, returnByValue: true })).result.value;
  return { send, evaluate };
}

const profile = mkdtempSync(join(tmpdir(), "scribble-selftest-"));
const chrome = spawn(findChrome(), [
  "--headless=new",
  `--remote-debugging-port=${debugPort}`,
  `--user-data-dir=${profile}`,
  "--window-size=1100,1500",
  // CI runners (Ubuntu 24.04) block the namespaces Chrome's sandbox needs,
  // and have no GPU and a small /dev/shm.
  ...(process.env.CI ? ["--no-sandbox", "--disable-gpu", "--disable-dev-shm-usage"] : []),
  "about:blank",
], { stdio: ["ignore", "ignore", "pipe"] });
let chromeLog = "";
chrome.stderr.on("data", (chunk) => { chromeLog = (chromeLog + chunk).slice(-4000); });

let exitCode = 1;
try {
  const ws = await connectToPage();
  const { send, evaluate } = protocol(ws);
  const page = new URL("index.html", import.meta.url);
  page.search = new URLSearchParams({ server, channel, autotest: "1" }).toString();
  console.log(`Self-test: ${server}, channel ${channel}`);
  await send("Page.navigate", { url: page.href });

  let status = "idle";
  const deadline = Date.now() + 60_000;
  while (Date.now() < deadline) {
    await sleep(250);
    status = await evaluate("document.getElementById('summary')?.dataset.status").catch(() => "idle");
    if (status === "pass" || status === "fail") break;
  }

  const results = await evaluate(`[...document.querySelectorAll("#results li")].map((li) =>
    (li.dataset.status === "pass" ? "PASS  " : "FAIL  ") + li.firstChild.textContent +
    "  (" + li.querySelector(".detail").textContent + ")").join("\\n")`);
  console.log(results);
  console.log(`--- ${await evaluate("document.getElementById('summary').textContent")}`);

  if (screenshot) {
    const { data } = await send("Page.captureScreenshot", { format: "png", captureBeyondViewport: true });
    writeFileSync(screenshot, Buffer.from(data, "base64"));
  }
  if (status !== "pass" && status !== "fail") console.log("Self-test did not finish within 60 s");
  exitCode = status === "pass" ? 0 : 1;
  ws.close();
} catch (error) {
  console.error(`Self-test runner failed: ${error.message}`);
  if (chromeLog) console.error(`Chrome output (last 4 KB):\n${chromeLog}`);
} finally {
  chrome.kill();
  await sleep(300);
  rmSync(profile, { recursive: true, force: true, maxRetries: 3 });
}
process.exit(exitCode);
