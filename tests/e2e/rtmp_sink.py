"""A small RTMP server that takes what OBS publishes and writes it to FLV
files: the stand-in for VocalStack's ingest (the stream the plugin sends) and
for the streaming service OBS itself streams to. Plain RTMP, publishing only,
any number of publishers; enough of the protocol for OBS's own RTMP output
and for ffmpeg. Standard library only.

    sink = RtmpSink(("127.0.0.1", 1935), out_dir)
    sink.start()
    sink.stats()   # what each publisher has sent so far
"""

import os
import socket
import struct
import threading
import time

# ---------------------------------------------------------------- AMF0


def amf_decode(data):
    """Every AMF0 value in `data`, as Python values (objects as dicts)."""
    values = []
    at = 0
    while at < len(data):
        value, at = _amf_value(data, at)
        values.append(value)
    return values


def _amf_string(data, at):
    (n,) = struct.unpack_from(">H", data, at)
    return data[at + 2 : at + 2 + n].decode("utf-8", "replace"), at + 2 + n


def _amf_object(data, at):
    out = {}
    while at + 3 <= len(data):
        if data[at : at + 3] == b"\x00\x00\x09":
            return out, at + 3
        key, at = _amf_string(data, at)
        out[key], at = _amf_value(data, at)
    return out, at


def _amf_value(data, at):
    kind = data[at]
    at += 1
    if kind == 0x00:
        return struct.unpack_from(">d", data, at)[0], at + 8
    if kind == 0x01:
        return data[at] != 0, at + 1
    if kind == 0x02:
        return _amf_string(data, at)
    if kind == 0x03:
        return _amf_object(data, at)
    if kind in (0x05, 0x06):
        return None, at
    if kind == 0x08:
        return _amf_object(data, at + 4)
    if kind == 0x0A:
        (n,) = struct.unpack_from(">I", data, at)
        at += 4
        items = []
        for _ in range(n):
            item, at = _amf_value(data, at)
            items.append(item)
        return items, at
    if kind == 0x0B:
        return struct.unpack_from(">d", data, at)[0], at + 10
    if kind == 0x0C:
        (n,) = struct.unpack_from(">I", data, at)
        return data[at + 4 : at + 4 + n].decode("utf-8", "replace"), at + 4 + n
    raise ValueError("AMF0 type 0x%02x is not read here" % kind)


def amf_encode(*values):
    out = b""
    for v in values:
        if v is None:
            out += b"\x05"
        elif isinstance(v, bool):
            out += b"\x01" + (b"\x01" if v else b"\x00")
        elif isinstance(v, (int, float)):
            out += b"\x00" + struct.pack(">d", float(v))
        elif isinstance(v, str):
            raw = v.encode("utf-8")
            out += b"\x02" + struct.pack(">H", len(raw)) + raw
        elif isinstance(v, dict):
            out += b"\x03"
            for key, item in v.items():
                raw = key.encode("utf-8")
                out += struct.pack(">H", len(raw)) + raw + amf_encode(item)
            out += b"\x00\x00\x09"
        else:
            raise ValueError("cannot encode %r" % (v,))
    return out


# ---------------------------------------------------------------- one publisher

MSG_SET_CHUNK_SIZE = 1
MSG_WINDOW_ACK_SIZE = 5
MSG_SET_PEER_BANDWIDTH = 6
MSG_AUDIO = 8
MSG_VIDEO = 9
MSG_DATA_AMF0 = 18
MSG_COMMAND_AMF0 = 20


class _Publisher(threading.Thread):
    def __init__(self, sink, sock, peer, number):
        super().__init__(daemon=True, name="rtmp-%d" % number)
        self.sink = sink
        self.sock = sock
        self.peer = peer
        self.number = number
        self.reader = sock.makefile("rb")
        self.in_chunk = 128
        self.out_chunk = 128
        self.streams = {}  # chunk stream id -> its last header and the message being read
        self.flv = None
        self.info = {
            "number": number,
            "peer": "%s:%d" % peer,
            "app": "",
            "name": "",
            "publishing": False,
            "closed": False,
            "audioTags": 0,
            "videoTags": 0,
            "audioBytes": 0,
            "videoBytes": 0,
            "metadata": {},
            "file": "",
            "connectedAt": time.time(),
            "lastDataAt": 0.0,
        }

    # -- reading

    def read(self, n):
        data = self.reader.read(n)
        if data is None or len(data) < n:
            raise EOFError
        return data

    def run(self):
        try:
            self.handshake()
            while True:
                self.read_chunk()
        except (EOFError, ConnectionError):
            pass  # the publisher hung up
        except (OSError, ValueError, struct.error) as e:
            self.sink.log("rtmp %d: %s: %s" % (self.number, type(e).__name__, e))
        finally:
            self.finish()

    def finish(self):
        with self.sink.lock:
            self.info["publishing"] = False
            self.info["closed"] = True
            if self.flv:
                self.flv.close()
                self.flv = None
        try:
            self.sock.close()
        except OSError:
            pass
        self.sink.log("rtmp %d: closed (%d audio, %d video tags)" % (self.number, self.info["audioTags"], self.info["videoTags"]))

    def handshake(self):
        c0 = self.read(1)
        if c0 != b"\x03":
            raise ValueError("not plain RTMP (version byte %r)" % c0)
        c1 = self.read(1536)
        s1 = b"\x00" * 8 + os.urandom(1528)
        self.sock.sendall(b"\x03" + s1 + c1)
        self.read(1536)  # C2

    def read_chunk(self):
        first = self.read(1)[0]
        fmt, csid = first >> 6, first & 0x3F
        if csid == 0:
            csid = 64 + self.read(1)[0]
        elif csid == 1:
            low, high = self.read(2)
            csid = 64 + low + high * 256
        st = self.streams.setdefault(
            csid, {"timestamp": 0, "delta": 0, "length": 0, "type": 0, "stream": 0, "extended": False, "data": b""}
        )
        fresh = not st["data"]
        if fmt == 0:
            head = self.read(11)
            ts = int.from_bytes(head[0:3], "big")
            st["length"] = int.from_bytes(head[3:6], "big")
            st["type"] = head[6]
            st["stream"] = int.from_bytes(head[7:11], "little")
            st["extended"] = ts == 0xFFFFFF
            if st["extended"]:
                ts = int.from_bytes(self.read(4), "big")
            st["timestamp"] = ts
            st["delta"] = 0
        elif fmt in (1, 2):
            head = self.read(7 if fmt == 1 else 3)
            delta = int.from_bytes(head[0:3], "big")
            if fmt == 1:
                st["length"] = int.from_bytes(head[3:6], "big")
                st["type"] = head[6]
            st["extended"] = delta == 0xFFFFFF
            if st["extended"]:
                delta = int.from_bytes(self.read(4), "big")
            st["delta"] = delta
            st["timestamp"] = (st["timestamp"] + delta) & 0xFFFFFFFF
        else:
            if st["extended"]:
                self.read(4)
            if fresh:
                # A new message with nothing said: the same step again.
                st["timestamp"] = (st["timestamp"] + st["delta"]) & 0xFFFFFFFF
        want = min(self.in_chunk, st["length"] - len(st["data"]))
        st["data"] += self.read(want)
        if len(st["data"]) >= st["length"]:
            data, st["data"] = st["data"], b""
            self.on_message(st["type"], st["timestamp"], st["stream"], data)

    # -- writing

    def send(self, kind, payload, stream=0, csid=3):
        head = bytes([csid]) + b"\x00\x00\x00" + len(payload).to_bytes(3, "big") + bytes([kind]) + stream.to_bytes(4, "little")
        out = head
        for at in range(0, max(len(payload), 1), self.out_chunk):
            if at:
                out += bytes([0xC0 | csid])
            out += payload[at : at + self.out_chunk]
        self.sock.sendall(out)

    def command(self, *values, stream=0):
        self.send(MSG_COMMAND_AMF0, amf_encode(*values), stream=stream, csid=3 if stream == 0 else 5)

    # -- messages

    def on_message(self, kind, timestamp, stream, data):
        if kind == MSG_SET_CHUNK_SIZE:
            self.in_chunk = struct.unpack(">I", data[:4])[0] & 0x7FFFFFFF
        elif kind == MSG_COMMAND_AMF0:
            self.on_command(amf_decode(data), stream)
        elif kind == MSG_DATA_AMF0:
            self.on_data(data, timestamp)
        elif kind in (MSG_AUDIO, MSG_VIDEO):
            self.on_media(kind, timestamp, data)

    def on_command(self, values, stream):
        name = values[0] if values else ""
        txn = values[1] if len(values) > 1 else 0
        if name == "connect":
            props = values[2] if len(values) > 2 and isinstance(values[2], dict) else {}
            self.info["app"] = str(props.get("app", ""))
            self.send(MSG_WINDOW_ACK_SIZE, struct.pack(">I", 5000000), csid=2)
            self.send(MSG_SET_PEER_BANDWIDTH, struct.pack(">IB", 5000000, 2), csid=2)
            self.send(MSG_SET_CHUNK_SIZE, struct.pack(">I", 4096), csid=2)
            self.out_chunk = 4096
            self.command(
                "_result",
                txn,
                {"fmsVer": "FMS/3,0,1,123", "capabilities": 31},
                {
                    "level": "status",
                    "code": "NetConnection.Connect.Success",
                    "description": "Connection succeeded.",
                    "objectEncoding": 0,
                },
            )
        elif name == "createStream":
            self.command("_result", txn, None, 1)
        elif name in ("releaseStream", "FCPublish", "FCUnpublish", "_checkbw"):
            if name == "FCUnpublish":
                self.unpublish()
            self.command("_result", txn, None, None)
        elif name == "publish":
            stream_name = values[3] if len(values) > 3 and isinstance(values[3], str) else ""
            refused = self.sink.refuse(self.info["app"], stream_name)
            if refused:
                self.sink.log("rtmp %d: refused %s/%s" % (self.number, self.info["app"], stream_name))
                self.command(
                    "onStatus",
                    0,
                    None,
                    {"level": "error", "code": "NetStream.Publish.BadName", "description": refused},
                    stream=stream,
                )
                return
            self.publish(stream_name)
            self.command(
                "onStatus",
                0,
                None,
                {"level": "status", "code": "NetStream.Publish.Start", "description": "Publishing %s." % stream_name},
                stream=stream,
            )
        elif name == "deleteStream":
            self.unpublish()

    def publish(self, name):
        with self.sink.lock:
            self.info["name"] = name
            self.info["publishing"] = True
            safe = "".join(c if c.isalnum() or c in "-_" else "_" for c in name.split("?")[0]) or "stream"
            path = os.path.join(self.sink.out_dir, "%s-%s-%d.flv" % (self.sink.label, safe, self.number))
            self.info["file"] = path
            self.flv = open(path, "wb")
            self.flv.write(b"FLV\x01\x05\x00\x00\x00\x09\x00\x00\x00\x00")
        self.sink.log("rtmp %d: publishing %s/%s to %s" % (self.number, self.info["app"], name, path))

    def unpublish(self):
        with self.sink.lock:
            self.info["publishing"] = False
            if self.flv:
                self.flv.flush()

    def write_tag(self, kind, timestamp, data):
        if not self.flv:
            return
        head = bytes([kind]) + len(data).to_bytes(3, "big") + (timestamp & 0xFFFFFF).to_bytes(3, "big")
        head += bytes([(timestamp >> 24) & 0xFF]) + b"\x00\x00\x00"
        self.flv.write(head + data + (len(data) + 11).to_bytes(4, "big"))
        self.flv.flush()

    def on_data(self, data, timestamp):
        try:
            values = amf_decode(data)
        except (ValueError, IndexError, struct.error):
            values = []
        if values and values[0] == "@setDataFrame":
            # The FLV's own script tag starts at "onMetaData".
            data = data[3 + len("@setDataFrame") :]
            values = values[1:]
        with self.sink.lock:
            if len(values) > 1 and values[0] == "onMetaData" and isinstance(values[1], dict):
                self.info["metadata"] = {k: v for k, v in values[1].items() if isinstance(v, (int, float, str, bool))}
            self.write_tag(MSG_DATA_AMF0, timestamp, data)

    def on_media(self, kind, timestamp, data):
        with self.sink.lock:
            which = "audio" if kind == MSG_AUDIO else "video"
            self.info[which + "Tags"] += 1
            self.info[which + "Bytes"] += len(data)
            self.info["lastDataAt"] = time.time()
            self.write_tag(kind, timestamp, data)


# ---------------------------------------------------------------- the server


class RtmpSink:
    """Listens on `address`; each publisher's stream goes to
    <out_dir>/<label>-<stream name>-<n>.flv."""

    def __init__(self, address, out_dir, label="rtmp", log=None, accept=None):
        self.address = address
        self.out_dir = out_dir
        self.label = label
        self.lock = threading.RLock()
        self.publishers = []
        self.listener = None
        self._log = log
        # accept(app, stream name) -> "" to take it, or why it is refused.
        self.accept = accept
        os.makedirs(out_dir, exist_ok=True)

    def log(self, text):
        if self._log:
            self._log("%s: %s" % (self.label, text))

    def refuse(self, app, name):
        return self.accept(app, name) if self.accept else ""

    def start(self):
        self.listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.listener.bind(self.address)
        self.listener.listen(8)
        self.address = self.listener.getsockname()
        threading.Thread(target=self._accept, daemon=True, name="rtmp-accept").start()
        return self.address

    def _accept(self):
        while True:
            try:
                sock, peer = self.listener.accept()
            except OSError:
                return
            sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            with self.lock:
                publisher = _Publisher(self, sock, peer, len(self.publishers) + 1)
                self.publishers.append(publisher)
            publisher.start()

    def stats(self):
        with self.lock:
            return [dict(p.info) for p in self.publishers]

    def stop(self):
        if self.listener:
            self.listener.close()
        with self.lock:
            for p in self.publishers:
                try:
                    p.sock.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass


if __name__ == "__main__":
    import sys

    port = int(sys.argv[1]) if len(sys.argv) > 1 else 1935
    out = sys.argv[2] if len(sys.argv) > 2 else "."
    sink = RtmpSink(("127.0.0.1", port), out, log=lambda t: print(t, flush=True))
    sink.start()
    print("rtmp sink on %s:%d, writing to %s" % (sink.address[0], sink.address[1], out), flush=True)
    try:
        while True:
            time.sleep(3600)
    except KeyboardInterrupt:
        pass
