"""WebSocket framing (RFC 6455) for both ends of a connection: what the fake
VocalStack API serves and what the obs-websocket client speaks. Text frames,
pings answered, no extensions. Standard library only."""

import base64
import hashlib
import os
import socket
import struct
import threading

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"

OP_TEXT = 0x1
OP_BINARY = 0x2
OP_CLOSE = 0x8
OP_PING = 0x9
OP_PONG = 0xA


def accept_key(key):
    return base64.b64encode(hashlib.sha1((key + GUID).encode("ascii")).digest()).decode("ascii")


class Closed(Exception):
    """The other end closed the socket: `code` is its close code, 0 when it just went away."""

    def __init__(self, code=0, reason=""):
        super().__init__("closed (%d) %s" % (code, reason))
        self.code = code
        self.reason = reason


class Connection:
    """One open WebSocket over a connected socket. `client`: frames sent are masked."""

    def __init__(self, sock, client, already=b""):
        self.sock = sock
        self.client = client
        self.buffer = already
        self.send_lock = threading.Lock()
        self.closed = False

    def _send(self, opcode, payload):
        head = bytes([0x80 | opcode])
        n = len(payload)
        mask_bit = 0x80 if self.client else 0
        if n < 126:
            head += bytes([mask_bit | n])
        elif n < 65536:
            head += bytes([mask_bit | 126]) + struct.pack(">H", n)
        else:
            head += bytes([mask_bit | 127]) + struct.pack(">Q", n)
        if self.client:
            mask = os.urandom(4)
            payload = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
            head += mask
        with self.send_lock:
            self.sock.sendall(head + payload)

    def send_text(self, text):
        self._send(OP_TEXT, text.encode("utf-8"))

    def close(self, code=1000, reason=""):
        if self.closed:
            return
        self.closed = True
        try:
            self._send(OP_CLOSE, struct.pack(">H", code) + reason.encode("utf-8"))
        except OSError:
            pass
        try:
            self.sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self.sock.close()

    def _fill(self, n):
        while len(self.buffer) < n:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise Closed()
            self.buffer += chunk

    def _take(self, n):
        self._fill(n)
        out, self.buffer = self.buffer[:n], self.buffer[n:]
        return out

    def recv_text(self, timeout=None):
        """The next text message; raises Closed when the socket closes and
        socket.timeout when nothing came in `timeout` seconds."""
        self.sock.settimeout(timeout)
        message = b""
        while True:
            b0, b1 = self._take(2)
            fin, opcode = b0 & 0x80, b0 & 0x0F
            n = b1 & 0x7F
            if n == 126:
                (n,) = struct.unpack(">H", self._take(2))
            elif n == 127:
                (n,) = struct.unpack(">Q", self._take(8))
            mask = self._take(4) if b1 & 0x80 else None
            payload = self._take(n)
            if mask:
                payload = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
            if opcode == OP_CLOSE:
                code = struct.unpack(">H", payload[:2])[0] if len(payload) >= 2 else 1005
                reason = payload[2:].decode("utf-8", "replace")
                if not self.closed:
                    self.closed = True
                    try:
                        self._send(OP_CLOSE, payload[:2])
                    except OSError:
                        pass
                raise Closed(code, reason)
            if opcode == OP_PING:
                self._send(OP_PONG, payload)
                continue
            if opcode == OP_PONG:
                continue
            message += payload
            if fin:
                return message.decode("utf-8", "replace")


def connect(host, port, path="/", headers=None, timeout=10):
    """Opens a client connection: the HTTP upgrade, then a Connection."""
    sock = socket.create_connection((host, port), timeout=timeout)
    key = base64.b64encode(os.urandom(16)).decode("ascii")
    request = "GET %s HTTP/1.1\r\nHost: %s:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n" % (path, host, port)
    request += "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: %s\r\n" % key
    for name, value in (headers or {}).items():
        request += "%s: %s\r\n" % (name, value)
    sock.sendall((request + "\r\n").encode("ascii"))
    data = b""
    while b"\r\n\r\n" not in data:
        chunk = sock.recv(4096)
        if not chunk:
            raise Closed(0, "closed during the handshake")
        data += chunk
    head, rest = data.split(b"\r\n\r\n", 1)
    lines = head.decode("latin-1").split("\r\n")
    status = lines[0].split(" ")
    if len(status) < 2 or status[1] != "101":
        sock.close()
        raise Closed(0, "the server refused the upgrade: %s" % lines[0])
    got = ""
    for line in lines[1:]:
        name, _, value = line.partition(":")
        if name.strip().lower() == "sec-websocket-accept":
            got = value.strip()
    if got != accept_key(key):
        sock.close()
        raise Closed(0, "the server's Sec-WebSocket-Accept does not match")
    return Connection(sock, client=True, already=rest)
