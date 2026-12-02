"""End-to-end WebSocket checks against a running Scribble server.

Usage: python3 tests/e2e.py [PORT] [CHANNEL]
Defaults: port 1035 and the sample channel from src/config/scribble.sql,
whose script broadcasts messages and "User disconnected", and answers
"/beats" with the number of heartbeats (onBeat calls) so far.
Each check prints PASS/FAIL; the exit status is non-zero if any fail.
Uses only the standard library and nothing about server internals.
"""
import base64
import hashlib
import os
import socket
import struct
import sys
import time

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 1035
CHANNEL = sys.argv[2] if len(sys.argv) > 2 else "scribblechat_channel"
GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
results = []


def report(name, ok, detail=""):
    tag = "PASS" if ok else "FAIL"
    results.append((tag, name))
    print(f"{tag:4}  {name}" + (f"  ({detail})" if detail else ""))


def request(channel, key):
    # Header order as Chrome sends it: Version before Key.
    return (f"GET /{channel} HTTP/1.1\r\nHost: localhost\r\nConnection: Upgrade\r\n"
            f"Upgrade: websocket\r\nSec-WebSocket-Version: 13\r\n"
            f"Sec-WebSocket-Key: {key}\r\n\r\n").encode()


def read_http(s):
    data = b""
    while b"\r\n\r\n" not in data:
        chunk = s.recv(4096)
        if not chunk:
            break
        data += chunk
    head, _, rest = data.partition(b"\r\n\r\n")
    return head.decode(errors="replace"), rest


def accept_for(key):
    return base64.b64encode(hashlib.sha1((key + GUID).encode()).digest()).decode()


def connect(channel=CHANNEL, timeout=5):
    s = socket.create_connection(("127.0.0.1", PORT), timeout=timeout)
    key = base64.b64encode(os.urandom(16)).decode()
    s.sendall(request(channel, key))
    head, rest = read_http(s)
    return s, head, rest, key


def frame(payload, opcode=0x1, fin=True, mask=True):
    b0 = (0x80 if fin else 0) | opcode
    n = len(payload)
    if n < 126:
        hdr = bytes([b0, (0x80 if mask else 0) | n])
    elif n < 65536:
        hdr = bytes([b0, (0x80 if mask else 0) | 126]) + struct.pack(">H", n)
    else:
        hdr = bytes([b0, (0x80 if mask else 0) | 127]) + struct.pack(">Q", n)
    if not mask:
        return hdr + payload
    m = os.urandom(4)
    return hdr + m + bytes(c ^ m[i % 4] for i, c in enumerate(payload))


class Reader:
    def __init__(self, s, buf=b""):
        self.s, self.buf = s, buf

    def _need(self, n):
        while len(self.buf) < n:
            chunk = self.s.recv(65536)
            if not chunk:
                raise ConnectionError("closed")
            self.buf += chunk

    def frame(self):
        self._need(2)
        opcode, n, off = self.buf[0] & 0x0F, self.buf[1] & 0x7F, 2
        if n == 126:
            self._need(4); n = struct.unpack(">H", self.buf[2:4])[0]; off = 4
        elif n == 127:
            self._need(10); n = struct.unpack(">Q", self.buf[2:10])[0]; off = 10
        self._need(off + n)
        payload, self.buf = self.buf[off:off + n], self.buf[off + n:]
        return opcode, payload


def closed_by_server(s, wait=3):
    s.settimeout(wait)
    try:
        while True:
            if not s.recv(65536):
                return True
    except socket.timeout:
        return False
    except OSError:
        return True


def run():
    # 1. Handshake: correct accept key
    a, head, rest, key = connect()
    ok = head.startswith("HTTP/1.1 101") and f"Sec-WebSocket-Accept: {accept_for(key)}" in head
    report("handshake 101 with correct Sec-WebSocket-Accept", ok)
    ra = Reader(a, rest)
    b, _, rest_b, _ = connect()
    rb = Reader(b, rest_b)
    time.sleep(0.3)

    # 2. Small broadcast
    a.sendall(frame(b"hello"))
    op, p = rb.frame()
    report("small message broadcast", p == b"hello")

    # 3. 16-bit and 64-bit lengths
    for size in (300, 70000, 200000):
        msg = os.urandom(size // 2).hex().encode()[:size]
        a.sendall(frame(msg))
        try:
            op, p = rb.frame()
            report(f"{size}-byte message broadcast", p == msg, f"got {len(p)} bytes")
        except Exception as e:
            report(f"{size}-byte message broadcast", False, repr(e))

    # 4. Burst: several messages in one write
    burst = b"".join(frame(bytes([65 + i]) * 5000) for i in range(3))
    a.sendall(burst)
    got = []
    try:
        for _ in range(3):
            got.append(rb.frame()[1])
        report("3x5000-byte burst in one write", got == [bytes([65 + i]) * 5000 for i in range(3)])
    except Exception as e:
        report("3x5000-byte burst in one write", False, f"{len(got)}/3 then {e!r}")

    # 5. Fragmented message (text + continuation + final)
    a.sendall(frame(b"Hel", opcode=0x1, fin=False) + frame(b"l", opcode=0x0, fin=False) + frame(b"o", opcode=0x0))
    try:
        op, p = rb.frame()
        report("fragmented message reassembled", p == b"Hello", repr(p))
    except Exception as e:
        report("fragmented message reassembled", False, repr(e))

    # 6. Fragments arriving with a delay must not be delivered early
    a.sendall(frame(b"part1-", opcode=0x1, fin=False))
    time.sleep(0.4)
    a.sendall(frame(b"part2", opcode=0x0))
    try:
        op, p = rb.frame()
        report("delayed final fragment: one message", p == b"part1-part2", repr(p))
    except Exception as e:
        report("delayed final fragment: one message", False, repr(e))

    # 7. Ping -> Pong
    a.sendall(frame(b"ping!", opcode=0x9))
    a.settimeout(2)
    try:
        op, p = ra.frame()
        report("ping answered with pong", op == 0xA and p == b"ping!", f"opcode {op:#x}")
    except Exception as e:
        report("ping answered with pong", False, repr(e))
    a.settimeout(5)

    # 8. Close frame: peer gets disconnect notice, not the close payload as text
    a.sendall(frame(struct.pack(">H", 1000), opcode=0x8))
    try:
        b.settimeout(3)
        op, p = rb.frame()
        report("close frame -> others get 'User disconnected' (not garbage)", p == b"User disconnected", repr(p[:40]))
    except Exception as e:
        report("close frame -> others get 'User disconnected' (not garbage)", False, repr(e))
    a.close()
    b.close()

    # 9. Unknown channel
    s, head, _, _ = connect("no_such_channel")
    status = head.split("\r\n")[0] if head else "(no response)"
    closed = closed_by_server(s)
    report("unknown channel gets 404 and is closed", status.startswith("HTTP/1.1 404") and closed,
           status + ("; then closed" if closed else "; left open"))
    s.close()

    # 10. Handshake split mid-key (Version header already sent)
    s = socket.create_connection(("127.0.0.1", PORT), timeout=5)
    key = base64.b64encode(os.urandom(16)).decode()
    req = request(CHANNEL, key)
    cut = req.index(b"Sec-WebSocket-Key: ") + len("Sec-WebSocket-Key: ") + 8
    s.sendall(req[:cut]); time.sleep(0.3); s.sendall(req[cut:])
    head, _ = read_http(s)
    report("handshake split mid-key gets correct accept",
           f"Sec-WebSocket-Accept: {accept_for(key)}" in head, head.split("\r\n")[0] if head else "no response")
    s.close()

    # 11. Silent client is dropped (selector not held forever)
    silent = [socket.create_connection(("127.0.0.1", PORT), timeout=30) for _ in range(6)]
    t0 = time.time()
    dropped = all(closed_by_server(x, wait=15) for x in silent)
    report("6 silent clients dropped by server", dropped, f"after {time.time() - t0:.1f}s")
    c, head, _, _ = connect(timeout=5)
    report("server still accepts after silent clients", head.startswith("HTTP/1.1 101"))
    c.close()

    # 12. Peer vanishes mid-broadcast (SIGPIPE check)
    x, _, rest_x, _ = connect(); y, _, _, _ = connect()
    time.sleep(0.2)
    y.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
    y.close()  # RST
    for _ in range(20):
        x.sendall(frame(b"anyone?"))
    time.sleep(0.5)
    z, head, _, _ = connect()
    report("server survives sending to a reset peer", head.startswith("HTTP/1.1 101"))
    x.close(); z.close()

    # 13. onBeat runs on each heartbeat. A new connection makes the listener
    #     run one, so the count the script reports for "/beats" must go up.
    h, _, rest_h, _ = connect(); rh = Reader(h, rest_h)
    time.sleep(0.3)

    def beats():
        h.sendall(frame(b"/beats"))
        while True:  # skip "User disconnected" notices from earlier checks
            _, p = rh.frame()
            if p.startswith(b"beats "):
                return int(p.split()[1])

    try:
        first = beats()
        extra, _, _, _ = connect()
        time.sleep(0.3)
        second = beats()
        extra.close()
        report("onBeat runs on each heartbeat", second > first, f"beats {first} -> {second}")
    except Exception as e:
        report("onBeat runs on each heartbeat", False, repr(e))
    h.close()

    fails = sum(1 for t, _ in results if t == "FAIL")
    print(f"--- {sum(1 for t, _ in results if t == 'PASS')} passed, {fails} failed")
    return 1 if fails else 0


try:
    sys.exit(run())
except OSError as e:  # server down, wrong port or channel: stop with one line
    print(f"FAIL  aborted after {len(results)} checks: {e!r}")
    sys.exit(1)
