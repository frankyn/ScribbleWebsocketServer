# Chat test client

A static web page that connects to a Scribble channel from the browser, for
trying the server end to end. No build step and no dependencies.

- **Chat**: connect, send messages, and watch what other users on the channel
  send. Buttons send a 70,000-character message and a burst of 20 messages.
- **Self-test**: opens two more connections and checks, one by one, that the
  server relays messages between them correctly.

## Run it

1. Load the sample channel and start the server (it listens on port 1035 by
   default):
   ```bash
   mysql <database> < src/config/scribble.sql
   cd src && ./Scribble
   ```
2. Open `examples/chat/index.html` in a browser. Opening the file directly
   works. To serve it over HTTP instead:
   ```bash
   python3 -m http.server 8000 --directory examples/chat
   ```
   then browse to <http://localhost:8000>.
3. Click **Connect**, or **Run self-test**. Open a second tab to chat between
   two users.

The server address and channel can be set in the page or in the URL:
`index.html?server=ws://localhost:1035&channel=scribblechat_channel`. Add
`&autotest=1` to run the self-test as soon as the page loads.

## Run the self-test headlessly

```bash
node examples/chat/run-selftest.mjs ws://localhost:1035 scribblechat_channel [screenshot.png]
```

It opens the page in headless Chrome, prints each check, and exits non-zero
if any fail. It needs Node 22+ and Chrome or Chromium (set `CHROME_PATH` if
it isn't found), and no npm packages. The `End-to-end tests` GitHub Actions
workflow (`.github/workflows/e2e.yml`) runs it on every pull request against
a freshly built server, after `tests/e2e.py`. Unit tests run separately, in
the `Unit tests` workflow (`.github/workflows/unit-tests.yml`).

## What the self-test checks

It expects the sample channel script from `src/config/scribble.sql`: every
message goes to every other user, leaving sends `User disconnected`, and
`/beats` gets a private reply, `beats N`, with the number of heartbeats so
far. The script's `onBeat()` runs on every heartbeat: each time a client
connects, and at least every 25 seconds otherwise.

1. Two clients connect to the channel.
2. A message from A reaches B unchanged.
3. The sender does not get its own message back.
4. A message from B reaches A.
5. UTF-8 text (accents, CJK, emoji) survives the round trip.
6. A 70,000-character message arrives whole (needs the 64-bit length header).
7. A burst of 20 messages arrives complete and in order.
8. `onBeat()` runs on each heartbeat: A asks for `/beats`, a third client
   connects (which triggers a heartbeat), and the count A gets back is
   higher. B never sees `/beats`.
9. Closing A sends `User disconnected` to B.
10. A connection to an unknown channel is refused.

Browsers don't expose WebSocket ping frames or let a page split a handshake,
so those cases are covered by the server's own tests, not this page.

## Files

| File | Purpose |
|---|---|
| `index.html` | Page layout |
| `style.css` | Styles, with light and dark themes |
| `scribble.js` | Shared helpers: channel URLs and a promise-based test client |
| `chat.js` | Manual chat |
| `selftest.js` | Self-test checks and runner |
| `run-selftest.mjs` | Runs the self-test in headless Chrome (used by CI) |
