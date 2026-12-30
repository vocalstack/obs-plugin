#!/usr/bin/env python3
"""The end-to-end test's own tools, checked against each other without OBS:
the stand-in VocalStack (API, sockets, RTMP ingest), the obs-websocket client,
the picture reader and the closed-captions reader. A failure here is the
tools', not the plugin's. Needs ffmpeg for the RTMP part (skipped without).

    python3 tests/e2e/selftest.py
"""

import base64
import hashlib
import json
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import cc_reader  # noqa: E402
import frames  # noqa: E402
import obs_websocket  # noqa: E402
import wsproto  # noqa: E402

failures = 0


def check(what, good, detail=""):
    global failures
    print("%s %s%s" % ("ok  " if good else "FAIL", what, ("  [%s]" % detail) if detail and not good else ""), flush=True)
    if not good:
        failures += 1
    return good


def http(base, path, body=None, key=None, method=None):
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    headers = {"Content-Type": "application/json"}
    if key:
        headers["Authorization"] = "Bearer " + key
    data = json.dumps(body).encode() if body is not None else None
    request = urllib.request.Request(base + path, data=data, headers=headers, method=method)
    try:
        with opener.open(request, timeout=10) as answer:
            return answer.status, json.loads(answer.read().decode())
    except urllib.error.HTTPError as e:
        return e.code, json.loads(e.read().decode() or "{}")


def wait(probe, timeout=10):
    deadline = time.time() + timeout
    while time.time() < deadline:
        got = probe()
        if got:
            return got
        time.sleep(0.1)
    return probe()


# ---------------------------------------------------------------- the stand-in API


def test_fake(work):
    ready_file = os.path.join(work, "ready.json")
    process = subprocess.Popen(
        [sys.executable, os.path.join(HERE, "fake_vocalstack.py"), "--key", "k_self", "--out", work, "--ready-file", ready_file],
        stdout=subprocess.DEVNULL,
    )
    try:
        if not check("the stand-in starts and says where it listens", bool(wait(lambda: os.path.exists(ready_file)))):
            return
        with open(ready_file) as f:
            ready = json.load(f)
        base = ready["api"]
        port = int(base.rsplit(":", 1)[1])
        check("a call without the key is refused (401)", http(base, "/v1/me")[0] == 401)
        status, me = http(base, "/v1/me", key="k_self")
        check("GET /v1/me answers the account and workspace", status == 200 and me["workspace"]["id"] == "w_fake")
        status, languages = http(base, "/v1/languages", key="k_self")
        check("GET /v1/languages lists languages to transcribe and translate", status == 200 and "en" in languages["translation"])
        check("an unknown path is a 404 with the API's error body", http(base, "/v1/nothing", key="k_self") == (404, {"code": "not_found", "status": 404, "message": "Not found"}))
        status, keys = http(base, "/v1/rtmp/keys", body={"name": "x"}, key="k_self")
        check("POST /v1/rtmp/keys gives a stream key and the ingest's address", status == 200 and keys["serverUrl"] == ready["ingest"] and keys["streamKey"])
        status, made = http(base, "/v1/transcriptions/live", body={"name": "t", "settings": {"spokenLanguage": "en"}}, key="k_self")
        tid = made.get("id", "")
        check("POST /v1/transcriptions/live makes an idle transcription", status == 200 and made["state"] == "idle")
        check("a caption before any transcription is live is refused", http(base, "/_test/caption", body={"text": "early"})[0] == 409)
        status, started = http(base, "/v1/transcriptions/%s/start" % tid, body={}, key="k_self")
        check("POST .../start makes it live", status == 200 and started["transcription"]["state"] == "live")

        auth = {"Authorization": "Bearer k_self"}
        try:
            wsproto.connect("127.0.0.1", port, "/v1/transcriptions/%s/subscribe" % tid)
            refused = False
        except wsproto.Closed:
            refused = True
        check("a caption socket without the key is refused", refused)
        spoken = wsproto.connect("127.0.0.1", port, "/v1/transcriptions/%s/subscribe" % tid, auth)
        spanish = wsproto.connect("127.0.0.1", port, "/v1/transcriptions/%s/subscribe?lang=es" % tid, auth)
        events = wsproto.connect("127.0.0.1", port, "/v1/transcriptions/%s/events" % tid, auth)
        first = json.loads(spoken.recv_text(5))
        json.loads(spanish.recv_text(5))
        check("a caption socket opens with subscribe.ready", first["type"] == "subscribe.ready" and first["state"] == "live")
        check("the event socket says the transcription started", json.loads(events.recv_text(5))["type"] == "transcription.started")
        status, sent = http(base, "/_test/caption", body={"text": "hello there", "translations": {"es": "hola"}})
        check("a caption goes to both caption sockets", status == 200 and len(sent["sentTo"]) == 2)
        a = json.loads(spoken.recv_text(5))
        b = json.loads(spanish.recv_text(5))
        check("the socket as spoken gets the words, past the ready cursor", a["type"] == "transcript.committed" and a["segment"]["text"] == "hello there" and a["cursor"] > first["lastSeq"] and "translations" not in a["segment"])
        check("the socket in Spanish gets the translation", b["segment"]["translations"] == {"es": "hola"})
        http(base, "/_test/caption", body={"text": "buenos días", "language": "es", "translations": {"es": "buenos días"}})
        own = json.loads(spanish.recv_text(5))["segment"]
        check("a line said in the socket's own language comes with no translation", "translations" not in own and own["text"] == "buenos días" and own["language"] == "es")
        spanish.send_text(json.dumps({"type": "subscribe.update", "lang": "fr"}))
        check("a socket's language follows subscribe.update", bool(wait(lambda: any(s["lang"] == "fr" for s in http(base, "/_test/state")[1]["sockets"]))))

        if shutil.which("ffmpeg"):
            publish = subprocess.run(
                ["ffmpeg", "-hide_banner", "-loglevel", "error", "-re", "-f", "lavfi", "-i", "testsrc2=size=320x180:rate=15", "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=44100",
                 "-t", "2", "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", "-c:a", "aac", "-f", "flv", "%s/%s?video=0" % (ready["ingest"], keys["streamKey"])],
                capture_output=True, text=True, timeout=60,
            )
            got = http(base, "/_test/state")[1]["ingestPublishers"]
            check("the ingest takes a stream published with the stream key (ffmpeg)", publish.returncode == 0 and got and got[0]["audioTags"] > 20 and got[0]["videoTags"] > 10, publish.stderr[-200:])
            check("the event socket says audio arrived (stream.ingest)", json.loads(events.recv_text(5)) == {"type": "stream.ingest", "transcriptionId": tid, "state": "streaming", "detected": "English"})
            flv = got[0]["file"] if got else ""
            probe = subprocess.run(["ffmpeg", "-hide_banner", "-i", flv, "-f", "null", "-"], capture_output=True, text=True, timeout=60)
            check("what the ingest wrote is an FLV ffmpeg reads, with video and audio", probe.returncode == 0 and "Video: h264" in probe.stderr and "Audio: aac" in probe.stderr)
            refused = subprocess.run(
                ["ffmpeg", "-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i", "sine=frequency=440", "-t", "1", "-c:a", "aac", "-f", "flv", ready["ingest"] + "/not-the-key"],
                capture_output=True, text=True, timeout=60,
            )
            check("the ingest refuses a stream key it did not give", refused.returncode != 0)
        else:
            print("skip the RTMP ingest: no ffmpeg here", flush=True)

        http(base, "/v1/transcriptions/%s/pause" % tid, body={}, key="k_self")
        status, stopped = http(base, "/v1/transcriptions/%s/stop" % tid, body={}, key="k_self")
        check("pause then stop ends the transcription", status == 200 and stopped["state"] == "ended")
        check("an ended transcription does not start again (409 invalid_state)", http(base, "/v1/transcriptions/%s/start" % tid, body={}, key="k_self")[0] == 409)
        spoken.close()
        check("a closed socket is seen as closed", bool(wait(lambda: sum(1 for s in http(base, "/_test/state")[1]["sockets"] if s["open"]) == 2)))
        http(base, "/_test/routes", body={"GET /v1/billing": {"status": 403, "body": {"code": "forbidden"}}})
        check("an answer can be replaced for a test (/_test/routes)", http(base, "/v1/billing", key="k_self") == (403, {"code": "forbidden"}))
        state = http(base, "/_test/state")[1]
        check("the state lists what was asked, and what was not known", any(r["path"] == "/v1/me" for r in state["requests"]) and state["unknown"] == ["GET /v1/nothing"] and state["refused"] == 1)
    finally:
        process.terminate()
        process.wait(timeout=10)


# ---------------------------------------------------------------- obs-websocket client


def test_obs_client():
    """Against a server that speaks the protocol as its documentation gives it,
    with a password."""
    password, salt, challenge = "secret", "lM1GncleQOaCu9lT1yeUZhFYnqhsLLP1G5lAGo3ixaI=", "+IxH4CnCiqpX1rM9scsNynZzbOe4KhDeYcTNS3PDaeY="
    # The documentation's own steps, spelled out.
    secret = base64.b64encode(hashlib.sha256((password + salt).encode()).digest()).decode()
    expected = base64.b64encode(hashlib.sha256((secret + challenge).encode()).digest()).decode()
    seen = {}
    listener = socket.socket()
    listener.bind(("127.0.0.1", 0))
    listener.listen(1)
    port = listener.getsockname()[1]

    def serve():
        sock, _ = listener.accept()
        data = b""
        while b"\r\n\r\n" not in data:
            data += sock.recv(4096)
        key = [line.split(":", 1)[1].strip() for line in data.decode().split("\r\n") if line.lower().startswith("sec-websocket-key")][0]
        sock.sendall(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n" % wsproto.accept_key(key)).encode())
        conn = wsproto.Connection(sock, client=False)
        conn.send_text(json.dumps({"op": 0, "d": {"obsWebSocketVersion": "5.5.2", "rpcVersion": 1, "authentication": {"challenge": challenge, "salt": salt}}}))
        seen["identify"] = json.loads(conn.recv_text(5))
        conn.send_text(json.dumps({"op": 2, "d": {"negotiatedRpcVersion": 1}}))
        try:
            while True:
                message = json.loads(conn.recv_text(5))
                d = message["d"]
                seen.setdefault("requests", []).append(d)
                conn.send_text(json.dumps({"op": 5, "d": {"eventType": "SomethingHappened", "eventIntent": 1}}))
                if d["requestType"] == "GetVersion":
                    status, data = {"result": True, "code": 100}, {"obsVersion": "30.0.0"}
                else:
                    status, data = {"result": False, "code": 604, "comment": "nothing by that name"}, None
                conn.send_text(json.dumps({"op": 7, "d": {"requestType": d["requestType"], "requestId": d["requestId"], "requestStatus": status, "responseData": data}}))
        except (wsproto.Closed, OSError):
            pass

    threading.Thread(target=serve, daemon=True).start()
    obs = obs_websocket.Obs("127.0.0.1", port, password)
    check("the client identifies with the password's proof, as the protocol computes it", seen["identify"] == {"op": 1, "d": {"rpcVersion": 1, "authentication": expected}})
    check("a request is answered with its data", obs.call("GetVersion") == {"obsVersion": "30.0.0"})
    check("the request went as op 6 with its type, id and data", seen["requests"][0]["requestType"] == "GetVersion" and seen["requests"][0]["requestData"] == {})
    try:
        obs.call("TriggerHotkeyByName", hotkeyName="none")
        failed = None
    except obs_websocket.RequestFailed as e:
        failed = e
    check("a failed request raises with OBS's code and comment", failed is not None and failed.code == 604 and "nothing by that name" in str(failed))
    check("events that come between are kept", len(obs.events) == 2 and obs.events[0]["eventType"] == "SomethingHappened")
    obs.close()
    listener.close()


# ---------------------------------------------------------------- pictures


def test_frames():
    width, height = 64, 36
    rows = []
    for y in range(height):
        row = b""
        for x in range(width):
            if 24 <= y < 32 and 10 <= x < 50:
                row += b"\xff\xff\xff" if (x % 4 == 0 and 26 <= y < 30) else bytes((10, 12, 41))
            else:
                row += bytes((0, 160, 0))
        rows.append(row)
    picture = frames.Picture(width, height, b"".join(rows))
    look = frames.Look(picture)
    check("a caption drawn on the backdrop is seen as one", look.shows_caption() and not look.shows_nothing() and (look.box_width, look.box_height, look.box_left, look.box_top) == (40, 8, 10, 24), str(look))
    # The box as the source has it by default: navy at 75 % over the backdrop.
    default = frames.Look(frames.Picture(width, height, picture.rgb.replace(bytes((10, 12, 41)), bytes((7, 86, 34)))))
    check("a caption in the source's default, see-through box is seen as one too", default.shows_caption() and default.box_width == 40, str(default))
    plain = frames.Look(frames.Picture(width, height, bytes((0, 160, 0)) * (width * height)))
    check("the backdrop alone is seen as no caption", plain.shows_nothing() and not plain.shows_caption(), str(plain))
    again = frames.read_picture(frames.write_png(picture))
    check("a PNG written is read back the same", (again.width, again.height, again.rgb) == (width, height, picture.rgb))
    ppm = b"P6\n# a comment\n%d %d\n255\n" % (width, height) + picture.rgb
    check("a PPM is read", frames.read_picture(ppm).rgb == picture.rgb)
    # A PNG with every row filter and an alpha channel, as Qt may write one.
    import zlib

    rgba = b"".join(bytes((p[0], p[1], p[2], 255)) for p in (picture.rgb[i : i + 3] for i in range(0, len(picture.rgb), 3)))
    stride = width * 4
    filtered = b""
    previous = bytes(stride)
    for y in range(height):
        row = rgba[y * stride : (y + 1) * stride]
        kind = y % 5
        out = bytearray(stride)
        for i in range(stride):
            a = row[i - 4] if i >= 4 else 0
            b = previous[i]
            c = previous[i - 4] if i >= 4 else 0
            if kind == 0:
                predicted = 0
            elif kind == 1:
                predicted = a
            elif kind == 2:
                predicted = b
            elif kind == 3:
                predicted = (a + b) >> 1
            else:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                predicted = a if pa <= pb and pa <= pc else b if pb <= pc else c
            out[i] = (row[i] - predicted) & 0xFF
        filtered += bytes([kind]) + bytes(out)
        previous = row

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(filtered)) + chunk(b"IEND", b"")
    check("a PNG with alpha and every row filter is read", frames.read_picture(png).rgb == picture.rgb)


# ---------------------------------------------------------------- closed captions


def parity(b):
    return b | 0x80 if bin(b).count("1") % 2 == 0 else b


def caption_sei(pairs):
    """An H.264 SEI NAL unit carrying CEA-608 pairs as ATSC A/53 caption data."""
    payload = b"\xb5\x00\x31GA94\x03" + bytes([0xC0 | len(pairs), 0xFF])
    for one, two in pairs:
        payload += bytes([0xFC, parity(one), parity(two)])
    payload += b"\xff"
    body = bytes([4, len(payload)]) + payload + b"\x80"
    escaped = bytearray()
    zeros = 0
    for b in body:
        if zeros >= 2 and b <= 3:
            escaped.append(3)
            zeros = 0
        escaped.append(b)
        zeros = zeros + 1 if b == 0 else 0
    return b"\x06" + bytes(escaped)


def text_pairs(text):
    raw = text.encode("ascii")
    if len(raw) % 2:
        raw += b"\x00"
    return [(raw[i], raw[i + 1]) for i in range(0, len(raw), 2)]


def flv_with(nals_by_frame):
    out = b"FLV\x01\x05\x00\x00\x00\x09\x00\x00\x00\x00"
    for i, nals in enumerate(nals_by_frame):
        body = b"\x17\x01\x00\x00\x00" + b"".join(struct.pack(">I", len(n)) + n for n in nals)
        timestamp = i * 500
        out += b"\x09" + len(body).to_bytes(3, "big") + timestamp.to_bytes(3, "big") + b"\x00\x00\x00\x00" + body + (len(body) + 11).to_bytes(4, "big")
    return out


def test_cc_reader(work):
    slice_nal = b"\x65\x88\x84\x00\x00\x03\x00\x10"  # stands for the picture
    # As OBS's encoder writes a caption: erase, load, row 15, the words (a
    # second row with a row address), shown at End Of Caption. Then one with
    # an extended letter (it takes the place of the plain one before it) and
    # a special one, their codes sent twice as a decoder expects.
    pop_on = [(0x14, 0x2E), (0x14, 0x20), (0x14, 0x70)] + text_pairs("Hello from") + [(0x13, 0x60)] + text_pairs("the test") + [(0x14, 0x2F), (0x14, 0x2F)]
    accented = [(0x14, 0x20), (0x14, 0x20), (0x11, 0x40)] + text_pairs("Stu") + [(0x12, 0x25)] + [(0x11, 0x37), (0x11, 0x37), (0x14, 0x2F), (0x14, 0x2F)]
    blank = [(0x14, 0x2E), (0x14, 0x20), (0x14, 0x2F), (0x14, 0x2F)]
    path = os.path.join(work, "captions.flv")
    with open(path, "wb") as f:
        # The SEI after the picture's slice, as OBS puts it, and before it.
        f.write(flv_with([[slice_nal], [slice_nal, caption_sei(pop_on)], [slice_nal], [caption_sei(accented), slice_nal], [slice_nal, caption_sei(blank)]]))
    captions, pairs = cc_reader.read_captions(path)
    check("closed captions are read from SEI before or after the picture's slice", [text for _, text in captions] == ["Hello from the test", "Stü♪"], repr(captions))
    check("each caption has its frame's time", [ms for ms, _ in captions] == [500, 1500], repr(captions))
    check("every byte pair is counted", pairs == len(pop_on) + len(accented) + len(blank), str(pairs))
    check("emulation prevention bytes are taken out of a NAL unit", cc_reader.unescape(b"\x00\x00\x03\x01\x00\x00\x03\x00") == b"\x00\x00\x01\x00\x00\x00")


def main():
    work = tempfile.mkdtemp(prefix="vocalstack-obs-selftest-")
    try:
        test_frames()
        test_cc_reader(work)
        test_obs_client()
        test_fake(work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("%d failure(s)" % failures)
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
