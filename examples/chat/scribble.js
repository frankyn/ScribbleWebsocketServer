"use strict";

// Shared helpers for the chat page and the self-test.
const Scribble = (() => {
  // ws://host:port + channel -> ws://host:port/channel
  function channelUrl(server, channel) {
    return `${server.trim().replace(/\/+$/, "")}/${encodeURIComponent(channel.trim())}`;
  }

  // Short text for the log: long messages are cut and their length shown.
  function preview(text, max = 200) {
    if (text.length <= max) return text;
    return `${text.slice(0, max)}… (${text.length.toLocaleString()} characters)`;
  }

  function randomToken() {
    return Math.random().toString(36).slice(2, 10);
  }

  // A WebSocket wrapper with promise-based waits, for scripted tests.
  class Client {
    constructor(url) {
      this.url = url;
      this.received = [];
      this.waiters = [];
      this.closed = false;
    }

    // Resolves when the connection opens; rejects if it closes first.
    open(timeoutMs = 3000) {
      return new Promise((resolve, reject) => {
        const ws = new WebSocket(this.url);
        this.ws = ws;
        const timer = setTimeout(() => reject(new Error("timed out opening")), timeoutMs);
        ws.onopen = () => { clearTimeout(timer); resolve(); };
        ws.onclose = (event) => {
          clearTimeout(timer);
          this.closed = true;
          reject(new Error(`closed before opening (code ${event.code})`));
        };
        ws.onmessage = (event) => this.deliver(String(event.data));
      }).then(() => {
        this.ws.onclose = () => { this.closed = true; };
      });
    }

    deliver(text) {
      this.received.push(text);
      this.waiters = this.waiters.filter((waiter) => {
        if (!waiter.match(text)) return true;
        waiter.resolve(text);
        return false;
      });
    }

    // Resolves with the first message from index `from` on (already received
    // or arriving within timeoutMs) for which match(text) is true.
    next(match, timeoutMs = 3000, from = 0) {
      const earlier = this.received.slice(from).find((text) => match(text));
      if (earlier !== undefined) return Promise.resolve(earlier);
      return new Promise((resolve, reject) => {
        const waiter = { match, resolve };
        this.waiters.push(waiter);
        setTimeout(() => {
          this.waiters = this.waiters.filter((w) => w !== waiter);
          reject(new Error(`no matching message within ${timeoutMs} ms`));
        }, timeoutMs);
      });
    }

    send(text) {
      this.ws.send(text);
    }

    close() {
      if (this.ws && this.ws.readyState <= WebSocket.OPEN) this.ws.close(1000);
    }
  }

  return { channelUrl, preview, randomToken, Client };
})();
