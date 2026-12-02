"use strict";

// Self-test: two scripted clients exercise the sample channel end to end.
// Add ?autotest=1 to the URL to run it on page load (used for headless runs).
(() => {
  const $ = (id) => document.getElementById(id);
  const { Client, channelUrl, randomToken } = Scribble;

  const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

  // Each check gets fresh state from the previous ones through `ctx`.
  const checks = [
    ["Two clients connect to the channel", async (ctx) => {
      ctx.a = new Client(ctx.url);
      ctx.b = new Client(ctx.url);
      await Promise.all([ctx.a.open(), ctx.b.open()]);
      await sleep(200); // let the channel register both before sending
      ctx.connected = true;
    }],
    ["A message from A reaches B unchanged", async (ctx) => {
      const text = `hello from A ${ctx.token}`;
      ctx.a.send(text);
      await ctx.b.next((m) => m === text);
    }],
    ["The sender does not get its own message back", async (ctx) => {
      await sleep(300);
      if (ctx.a.received.includes(`hello from A ${ctx.token}`)) {
        throw new Error("A received its own message");
      }
    }],
    ["A message from B reaches A", async (ctx) => {
      const text = `hello from B ${ctx.token}`;
      ctx.b.send(text);
      await ctx.a.next((m) => m === text);
    }],
    ["UTF-8 text survives the round trip", async (ctx) => {
      const text = `héllo – 你好 – 👋 ${ctx.token}`;
      ctx.a.send(text);
      await ctx.b.next((m) => m === text);
    }],
    ["A 70,000-character message arrives whole (64-bit length)", async (ctx) => {
      const head = `large ${ctx.token} `;
      const text = head + "x".repeat(70000 - head.length);
      ctx.a.send(text);
      const got = await ctx.b.next((m) => m.startsWith(head), 5000);
      if (got !== text) throw new Error(`got ${got.length} characters`);
    }],
    ["A burst of 20 messages arrives complete and in order", async (ctx) => {
      const prefix = `burst ${ctx.token} `;
      for (let i = 0; i < 20; i += 1) ctx.a.send(prefix + i);
      await ctx.b.next((m) => m === `${prefix}19`);
      const got = ctx.b.received.filter((m) => m.startsWith(prefix));
      const expected = Array.from({ length: 20 }, (_, i) => prefix + i);
      if (got.join("|") !== expected.join("|")) {
        throw new Error(`got ${got.length} messages: ${got.map((m) => m.slice(prefix.length)).join(",")}`);
      }
    }],
    ["onBeat runs on each heartbeat (a new connection triggers one)", async (ctx) => {
      const beats = async () => {
        const from = ctx.a.received.length;
        ctx.a.send("/beats");
        const reply = await ctx.a.next((m) => /^beats \d+$/.test(m), 3000, from);
        return Number(reply.split(" ")[1]);
      };
      const before = await beats();
      // Stays open until the end so its "User disconnected" can't reach
      // B before the next check.
      ctx.extra = new Client(ctx.url);
      await ctx.extra.open();
      await sleep(300);
      const after = await beats();
      if (!(after > before)) throw new Error(`beat count went from ${before} to ${after}`);
      if (ctx.b.received.includes("/beats")) throw new Error("\"/beats\" was broadcast to B");
    }],
    ["Closing A tells B \"User disconnected\"", async (ctx) => {
      const from = ctx.b.received.length;
      ctx.a.close();
      await ctx.b.next((m) => m === "User disconnected", 3000, from);
    }],
    ["An unknown channel is refused", async (ctx) => {
      const url = channelUrl(ctx.server, `no_such_channel_${ctx.token}`);
      const probe = new Client(url);
      try {
        await probe.open();
      } catch {
        return; // refused before opening: expected
      } finally {
        probe.close();
      }
      throw new Error("connection to an unknown channel was accepted");
    }],
  ];

  function addResult(name) {
    const item = document.createElement("li");
    item.dataset.status = "running";
    item.textContent = name;
    const detail = document.createElement("span");
    detail.className = "detail";
    item.append(detail);
    $("results").append(item);
    return { item, detail };
  }

  async function run() {
    const server = $("server").value;
    const ctx = {
      server,
      url: channelUrl(server, $("channel").value),
      token: randomToken(),
    };
    $("results").replaceChildren();
    $("run-selftest").disabled = true;
    $("summary").dataset.status = "running";
    $("summary").textContent = "Running…";

    let passed = 0;
    let failed = 0;
    for (const [name, check] of checks) {
      const { item, detail } = addResult(name);
      const started = performance.now();
      try {
        await check(ctx);
        passed += 1;
        item.dataset.status = "pass";
        detail.textContent = `${Math.round(performance.now() - started)} ms`;
      } catch (error) {
        failed += 1;
        item.dataset.status = "fail";
        detail.textContent = error.message;
        if (!ctx.connected) break; // nothing else can run without a connection
      }
    }
    [ctx.a, ctx.b, ctx.extra].forEach((client) => client && client.close());

    const skipped = checks.length - passed - failed;
    $("summary").dataset.status = failed ? "fail" : "pass";
    $("summary").textContent = `${passed} passed, ${failed} failed` +
      (skipped ? `, ${skipped} not run` : "");
    $("run-selftest").disabled = false;
  }

  $("run-selftest").addEventListener("click", run);
  if (new URLSearchParams(location.search).get("autotest") === "1") run();
})();
