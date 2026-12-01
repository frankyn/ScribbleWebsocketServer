"use strict";

// Manual chat: one connection, a message log and a few canned sends.
(() => {
  const $ = (id) => document.getElementById(id);
  const sendControls = ["message", "send", "send-large", "send-burst"].map($);
  let socket = null;

  // Settings can come from the URL: ?server=ws://host:port&channel=name
  const params = new URLSearchParams(location.search);
  if (params.has("server")) $("server").value = params.get("server");
  if (params.has("channel")) $("channel").value = params.get("channel");

  function log(kind, text) {
    const item = document.createElement("li");
    item.className = kind;
    const time = document.createElement("time");
    time.textContent = new Date().toLocaleTimeString();
    const label = document.createElement("span");
    label.className = "who";
    label.textContent = { sent: "You", received: "Peer", system: "Info" }[kind];
    const body = document.createElement("span");
    body.className = "text";
    body.textContent = Scribble.preview(text);
    item.append(time, label, body);
    $("log").append(item);
    item.scrollIntoView({ block: "nearest" });
  }

  function setState(state, text) {
    $("status").dataset.state = state;
    $("status").textContent = text;
    $("connect").textContent = state === "closed" ? "Connect" : "Disconnect";
    sendControls.forEach((el) => { el.disabled = state !== "open"; });
  }

  function connect() {
    const url = Scribble.channelUrl($("server").value, $("channel").value);
    setState("connecting", "Connecting…");
    log("system", `Connecting to ${url}`);
    const ws = new WebSocket(url);
    socket = ws;
    let opened = false;
    ws.onopen = () => {
      opened = true;
      setState("open", "Connected");
      log("system", "Connected");
      $("message").focus();
    };
    ws.onmessage = (event) => log("received", String(event.data));
    ws.onclose = (event) => {
      if (socket === ws) socket = null;
      setState("closed", "Disconnected");
      log("system", opened
        ? `Connection closed (code ${event.code})`
        : "Could not connect. Check that the server is running and the channel exists.");
    };
  }

  function send(text) {
    if (!socket || socket.readyState !== WebSocket.OPEN) return;
    socket.send(text);
    log("sent", text);
  }

  $("connect-form").addEventListener("submit", (event) => {
    event.preventDefault();
    if (socket) socket.close(1000);
    else connect();
  });

  $("send-form").addEventListener("submit", (event) => {
    event.preventDefault();
    const text = $("message").value;
    if (!text) return;
    send(text);
    $("message").value = "";
  });

  $("send-large").addEventListener("click", () => {
    send(`large:${"x".repeat(70000 - 6)}`);
  });

  $("send-burst").addEventListener("click", () => {
    for (let i = 1; i <= 20; i += 1) send(`burst ${i} of 20`);
  });
})();
