#!/usr/bin/env python3
"""A stand-in for VocalStack, for the tests: the API the plugin calls
(/v1/...), the caption and event sockets, and two RTMP servers (the ingest
the plugin streams to, and a "streaming service" OBS itself can stream to).
Everything is made up and stays on this computer; nothing here knows a real
account. Standard library only.

The plugin is pointed here with VOCALSTACK_API=http://127.0.0.1:<port> (and
VOCALSTACK_APP the same), and is signed in by a settings.json whose apiKey is
the --key given here.

A test drives it through /_test/ (no key needed):
  GET  /_test/state     everything seen so far, as JSON
  POST /_test/caption   {"text": ..., "translations": {"es": ...}}: a
                        committed line on every caption socket of the live
                        transcription
  POST /_test/frame     {"feed": "subscribe"|"events", "frame": {...}}: any
                        frame, as given
  POST /_test/routes    {"GET /v1/billing": {"status": 200, "body": {...}}}:
                        answers to give from now on instead of the built-in
  POST /_test/quit      stop
"""

import argparse
import json
import os
import sys
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rtmp_sink  # noqa: E402
import wsproto  # noqa: E402

LANGUAGES = [
    ("en", "English", "\U0001F1EC\U0001F1E7"),
    ("es", "Spanish", "\U0001F1EA\U0001F1F8"),
    ("fr", "French", "\U0001F1EB\U0001F1F7"),
    ("de", "German", "\U0001F1E9\U0001F1EA"),
    ("pt-BR", "Portuguese (Brazil)", "\U0001F1E7\U0001F1F7"),
    ("pl", "Polish", "\U0001F1F5\U0001F1F1"),
    ("ja", "Japanese", "\U0001F1EF\U0001F1F5"),
    ("ru", "Russian", "\U0001F1F7\U0001F1FA"),
    ("it", "Italian", "\U0001F1EE\U0001F1F9"),
    ("nl", "Dutch", "\U0001F1F3\U0001F1F1"),
]

# Spoken only, so that a dock in any language it has starts on that one.
SPOKEN_TOO = [
    ("af", "Afrikaans", "\U0001F1FF\U0001F1E6"),
    ("ar", "Arabic", "\U0001F1F8\U0001F1E6"),
    ("az", "Azerbaijani", "\U0001F1E6\U0001F1FF"),
    ("be", "Belarusian", "\U0001F1E7\U0001F1FE"),
    ("bg", "Bulgarian", "\U0001F1E7\U0001F1EC"),
    ("bn", "Bengali", "\U0001F1E7\U0001F1E9"),
    ("bs", "Bosnian", "\U0001F1E7\U0001F1E6"),
    ("ca", "Catalan", "\U0001F1EA\U0001F1F8"),
    ("cs", "Czech", "\U0001F1E8\U0001F1FF"),
    ("cy", "Welsh", "\U0001F3F4\U000E0067\U000E0062\U000E0077\U000E006C\U000E0073\U000E007F"),
    ("da", "Danish", "\U0001F1E9\U0001F1F0"),
    ("el", "Greek", "\U0001F1EC\U0001F1F7"),
    ("et", "Estonian", "\U0001F1EA\U0001F1EA"),
    ("eu", "Basque", "\U0001F1EA\U0001F1F8"),
    ("fa", "Persian", "\U0001F1EE\U0001F1F7"),
    ("fi", "Finnish", "\U0001F1EB\U0001F1EE"),
    ("gl", "Galician", "\U0001F1EA\U0001F1F8"),
    ("he", "Hebrew", "\U0001F1EE\U0001F1F1"),
    ("hi", "Hindi", "\U0001F1EE\U0001F1F3"),
    ("hr", "Croatian", "\U0001F1ED\U0001F1F7"),
    ("hu", "Hungarian", "\U0001F1ED\U0001F1FA"),
    ("hy", "Armenian", "\U0001F1E6\U0001F1F2"),
    ("id", "Indonesian", "\U0001F1EE\U0001F1E9"),
    ("is", "Icelandic", "\U0001F1EE\U0001F1F8"),
    ("kk", "Kazakh", "\U0001F1F0\U0001F1FF"),
    ("kn", "Kannada", "\U0001F1EE\U0001F1F3"),
    ("ko", "Korean", "\U0001F1F0\U0001F1F7"),
    ("lt", "Lithuanian", "\U0001F1F1\U0001F1F9"),
    ("lv", "Latvian", "\U0001F1F1\U0001F1FB"),
    ("mk", "Macedonian", "\U0001F1F2\U0001F1F0"),
    ("mr", "Marathi", "\U0001F1EE\U0001F1F3"),
    ("ms", "Malay", "\U0001F1F2\U0001F1FE"),
    ("no", "Norwegian", "\U0001F1F3\U0001F1F4"),
    ("ne", "Nepali", "\U0001F1F3\U0001F1F5"),
    ("pt", "Portuguese", "\U0001F1F5\U0001F1F9"),
    ("ro", "Romanian", "\U0001F1F7\U0001F1F4"),
    ("sk", "Slovak", "\U0001F1F8\U0001F1F0"),
    ("sl", "Slovenian", "\U0001F1F8\U0001F1EE"),
    ("sr", "Serbian", "\U0001F1F7\U0001F1F8"),
    ("sv", "Swedish", "\U0001F1F8\U0001F1EA"),
    ("sw", "Swahili", "\U0001F1F0\U0001F1EA"),
    ("ta", "Tamil", "\U0001F1EE\U0001F1F3"),
    ("th", "Thai", "\U0001F1F9\U0001F1ED"),
    ("tl", "Tagalog", "\U0001F1F5\U0001F1ED"),
    ("tr", "Turkish", "\U0001F1F9\U0001F1F7"),
    ("uk", "Ukrainian", "\U0001F1FA\U0001F1E6"),
    ("ur", "Urdu", "\U0001F1F5\U0001F1F0"),
    ("vi", "Vietnamese", "\U0001F1FB\U0001F1F3"),
    ("zh", "Chinese", "\U0001F1E8\U0001F1F3"),
]

STREAM_KEY = "fake-ingest-key"
STREAM_KEY_ID = "rk_fake"


def billing(balance, kind="prepaid", name="Pay as you go", below=False):
    can = balance > 0.01
    return {
        "enabled": True,
        "plan": {"id": kind, "name": name, "kind": kind},
        "rates": {"filePerHour": 3, "livePerHour": 6, "minimumSeconds": 60},
        "balance": balance,
        "belowZeroLimitOn": below,
        "inBelowZero": below and balance < 0,
        "canStart": can,
        "canStartLive": can,
        "startBlock": None if can else "no_credit",
        "startBlockLive": None if can else "no_credit",
        "limitsUsage": {"running": 0},
        "autoTopUp": {"enabled": False, "available": False, "threshold": None, "last": None},
        "card": None,
        "pendingPayment": None,
        "topUpUrl": "http://127.0.0.1/billing",
    }


class Fake:
    def __init__(self, key, out_dir, verbose=False):
        self.key = key
        self.out_dir = out_dir
        self.verbose = verbose
        self.lock = threading.RLock()
        self.started = time.time()
        self.requests = []
        self.unknown = []
        self.refused = 0
        self.transcriptions = {}
        self.sockets = []
        self.captions = []
        self.overrides = {}
        self.broadcasts = []
        self.share_links = {}
        self.next_id = 0
        self.api_base = ""
        self.ingest = None
        self.sink = None
        self.log_file = open(os.path.join(out_dir, "fake-vocalstack.log"), "a", buffering=1)
        self.quit = threading.Event()

    # -- log

    def log(self, text):
        line = "%8.3f %s" % (time.time() - self.started, text)
        with self.lock:
            self.log_file.write(line + "\n")
        if self.verbose:
            print(line, flush=True)

    # -- transcriptions

    def live_transcription(self):
        for t in self.transcriptions.values():
            if t["state"] == "live":
                return t
        return None

    def public(self, t):
        return {k: v for k, v in t.items() if not k.startswith("_")}

    def create_transcription(self, body):
        with self.lock:
            self.next_id += 1
            tid = "tr_fake_%d" % self.next_id
            t = {
                "id": tid,
                "name": body.get("name", ""),
                "state": "idle",
                "locked": False,
                "settings": body.get("settings", {}),
                "source": body.get("source", {}),
                "broadcasts": body.get("broadcasts", []),
                "metadata": body.get("metadata", {}),
                "endReason": None,
                "_seq": 0,
                "_ingestSaid": False,
                "_starts": 0,
                "_stops": 0,
            }
            self.transcriptions[tid] = t
            return t

    # -- sockets

    def add_socket(self, kind, tid, lang, conn):
        entry = {"kind": kind, "transcription": tid, "lang": lang, "conn": conn, "open": True, "openedAt": time.time()}
        with self.lock:
            self.sockets.append(entry)
        return entry

    def send_to(self, kind, tid, make):
        """`make(lang)` -> the frame for a socket subscribed in `lang`."""
        sent = []
        with self.lock:
            targets = [s for s in self.sockets if s["open"] and s["kind"] == kind and s["transcription"] == tid]
        for s in targets:
            try:
                s["conn"].send_text(json.dumps(make(s["lang"])))
                sent.append({"kind": kind, "lang": s["lang"]})
            except OSError:
                s["open"] = False
        return sent

    def caption(self, body):
        with self.lock:
            t = self.transcriptions.get(body.get("transcription", "")) or self.live_transcription()
            if not t:
                return 409, {"code": "invalid_state", "message": "no live transcription to caption"}
            t["_seq"] += 1
            seq = t["_seq"]
        text = body.get("text", "")
        translations = body.get("translations", {})
        spoken = body.get("language") or t["settings"].get("spokenLanguage") or "en"

        def frame(lang):
            segment = {
                "seq": seq,
                "text": text,
                "start": round(time.time() - self.started, 2),
                "language": spoken,
            }
            if "speaker" in body:
                segment["speaker"] = body["speaker"]
            # A socket in a language gets the translation given. As at
            # VocalStack, a line said in that language (or a regional variant
            # of it) has none: only its own words and `language`.
            if lang in translations and lang.split("-")[0] != spoken.split("-")[0]:
                segment["translations"] = {lang: translations[lang]}
            return {"type": "transcript.committed", "cursor": seq, "segment": segment}

        sent = self.send_to("subscribe", t["id"], frame)
        entry = {"seq": seq, "text": text, "translations": translations, "sentTo": sent, "at": time.time()}
        with self.lock:
            self.captions.append(entry)
        self.log("caption %d %r to %s" % (seq, text, ", ".join(s["lang"] or "spoken" for s in sent) or "nobody"))
        return 200, entry

    # -- the ingest watcher: says on the event socket when audio arrives

    def watch_ingest(self):
        while not self.quit.is_set():
            time.sleep(0.25)
            hearing = any(p["publishing"] and p["audioTags"] > 0 for p in self.ingest.stats()) if self.ingest else False
            with self.lock:
                t = self.live_transcription()
                if not t or t["_ingestSaid"] or not hearing:
                    continue
                t["_ingestSaid"] = True
                tid = t["id"]
            self.send_to(
                "events",
                tid,
                lambda _lang: {"type": "stream.ingest", "transcriptionId": tid, "state": "streaming", "detected": "English"},
            )
            self.log("ingest: audio is arriving for %s" % tid)

    # -- state for the test

    def state(self):
        with self.lock:
            return {
                "api": self.api_base,
                "ingest": "rtmp://127.0.0.1:%d/live" % self.ingest.address[1] if self.ingest else "",
                "sink": "rtmp://127.0.0.1:%d/live" % self.sink.address[1] if self.sink else "",
                "streamKey": STREAM_KEY,
                "requests": list(self.requests),
                "unknown": list(self.unknown),
                "refused": self.refused,
                "transcriptions": {
                    tid: dict(self.public(t), starts=t["_starts"], stops=t["_stops"]) for tid, t in self.transcriptions.items()
                },
                "sockets": [{k: v for k, v in s.items() if k != "conn"} for s in self.sockets],
                "captions": list(self.captions),
                "ingestPublishers": self.ingest.stats() if self.ingest else [],
                "sinkPublishers": self.sink.stats() if self.sink else [],
            }


def make_handler(fake):
    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"
        server_version = "FakeVocalStack/1"

        def log_message(self, fmt, *args):
            pass

        # -- plumbing

        def body(self):
            n = int(self.headers.get("Content-Length") or 0)
            raw = self.rfile.read(n) if n else b""
            if not raw:
                return {}
            try:
                parsed = json.loads(raw.decode("utf-8"))
                return parsed if isinstance(parsed, dict) else {"_": parsed}
            except ValueError:
                return {"_raw": raw.decode("utf-8", "replace")}

        def answer(self, status, body):
            data = json.dumps(body).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(data)))
            self.send_header("X-Request-Id", "req_fake_%d" % len(fake.requests))
            self.end_headers()
            self.wfile.write(data)

        def authorized(self):
            return self.headers.get("Authorization", "") == "Bearer " + fake.key

        def do_GET(self):
            self.handle_any("GET")

        def do_POST(self):
            self.handle_any("POST")

        def do_PUT(self):
            self.handle_any("PUT")

        def do_PATCH(self):
            self.handle_any("PATCH")

        def do_DELETE(self):
            self.handle_any("DELETE")

        def handle_any(self, method):
            url = urllib.parse.urlsplit(self.path)
            path = url.path
            query = dict(urllib.parse.parse_qsl(url.query))
            if path.startswith("/_test/"):
                self.control(method, path)
                return
            if self.headers.get("Upgrade", "").lower() == "websocket":
                self.socket(path, query)
                return
            body = self.body() if method != "GET" else {}
            status, answer = self.route(method, path, query, body)
            with fake.lock:
                fake.requests.append(
                    {
                        "method": method,
                        "path": self.path,
                        "status": status,
                        "authorized": self.authorized(),
                        "userAgent": self.headers.get("User-Agent", ""),
                        "at": time.time(),
                    }
                )
            fake.log("%s %s -> %d" % (method, self.path, status))
            self.answer(status, answer)

        # -- the API

        def route(self, method, path, query, body):
            with fake.lock:
                override = fake.overrides.get("%s %s" % (method, path))
            if override is not None:
                return int(override.get("status", 200)), override.get("body", {})
            if path.startswith("/app/"):
                return 404, {"code": "not_found", "status": 404, "message": "Not found"}
            if not self.authorized():
                with fake.lock:
                    fake.refused += 1
                return 401, {"code": "unauthorized", "status": 401, "message": "The fake API does not know this key"}
            parts = [p for p in path.split("/") if p]
            if parts[:1] != ["v1"]:
                return self.not_found(method, path)
            parts = parts[1:]
            key = (method, "/".join(parts))
            if key == ("GET", "me"):
                return 200, {
                    "displayName": "Test Person",
                    "scopes": ["*"],
                    "workspace": {"id": "w_fake", "name": "Test Workspace", "personal": False},
                }
            if key == ("GET", "languages"):
                codes = [c for c, _, _ in LANGUAGES]
                return 200, {
                    "languages": [{"code": c, "name": n, "flag": f} for c, n, f in LANGUAGES + SPOKEN_TOO],
                    "transcription": codes + [c for c, _, _ in SPOKEN_TOO],
                    "translation": codes,
                }
            if key == ("GET", "broadcasts"):
                return 200, {"broadcasts": fake.broadcasts}
            if key == ("GET", "billing"):
                return 200, billing(50)
            if key == ("GET", "realtime/capabilities"):
                return 200, {"limits": {"recordingMaxDurationS": 7200}}
            if key == ("POST", "realtime/warm"):
                return 200, {}
            if key == ("GET", "support/tickets"):
                return 200, {"tickets": []}
            if key == ("POST", "rtmp/keys"):
                return 200, {"id": STREAM_KEY_ID, "streamKey": STREAM_KEY, "serverUrl": fake.state()["ingest"]}
            if key == ("GET", "rtmp/keys"):
                live = any(p["publishing"] for p in fake.ingest.stats()) if fake.ingest else False
                return 200, {"keys": [{"id": STREAM_KEY_ID, "name": "OBS", "live": live, "audio": "English" if live else ""}]}
            if method == "DELETE" and parts[:2] == ["rtmp", "keys"]:
                return 200, {}
            if parts[:1] == ["broadcasts"] and len(parts) == 2 and method == "GET":
                for b in fake.broadcasts:
                    if b.get("id") == parts[1]:
                        return 200, dict(b, listenersNow=0)
                return self.not_found(method, path)
            if parts[:1] == ["transcriptions"]:
                return self.transcriptions(method, parts[1:], path, body)
            return self.not_found(method, path)

        def not_found(self, method, path):
            with fake.lock:
                fake.unknown.append("%s %s" % (method, path))
            return 404, {"code": "not_found", "status": 404, "message": "Not found"}

        def transcriptions(self, method, parts, path, body):
            if method == "GET" and not parts:
                return 200, {"transcriptions": []}
            if method == "POST" and parts == ["live"]:
                return 200, fake.public(fake.create_transcription(body))
            with fake.lock:
                t = fake.transcriptions.get(parts[0]) if parts else None
                if not t:
                    return self.not_found(method, path)
                rest = parts[1:]
                if not rest and method == "GET":
                    return 200, fake.public(t)
                if not rest and method == "PATCH":
                    for name in ("name", "locked"):
                        if name in body:
                            t[name] = body[name]
                    t["settings"].update(body.get("settings", {}))
                    t["metadata"].update(body.get("metadata", {}))
                    return 200, fake.public(t)
                if rest == ["start"] and method == "POST":
                    if t["state"] in ("ended", "finalized"):
                        return 409, {"code": "invalid_state", "status": 409, "message": "This transcription has ended"}
                    t["state"] = "live"
                    t["_starts"] += 1
                    t["_ingestSaid"] = False
                    return 200, {"transcription": fake.public(t)}
                if rest == ["pause"] and method == "POST":
                    if t["state"] == "live":
                        t["state"] = "paused"
                    return 200, fake.public(t)
                if rest == ["resume"] and method == "POST":
                    if t["state"] == "paused":
                        t["state"] = "live"
                    return 200, fake.public(t)
                if rest == ["stop"] and method == "POST":
                    t["state"] = "ended"
                    t["endReason"] = "stopped"
                    t["_stops"] += 1
                    return 200, fake.public(t)
                if rest[:1] == ["broadcasts"] and len(rest) == 2 and method in ("PUT", "DELETE"):
                    if method == "PUT" and rest[1] not in t["broadcasts"]:
                        t["broadcasts"].append(rest[1])
                    if method == "DELETE" and rest[1] in t["broadcasts"]:
                        t["broadcasts"].remove(rest[1])
                    return 200, {}
                if rest == ["share-links"] and method == "GET":
                    return 200, {"links": fake.share_links.get(t["id"], [])}
                if rest == ["share-links"] and method == "POST":
                    link = {
                        "code": "fake%d" % (len(fake.share_links.get(t["id"], [])) + 1),
                        "label": body.get("label", ""),
                        "createdAt": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
                    }
                    link["url"] = "http://127.0.0.1/share/" + link["code"]
                    fake.share_links.setdefault(t["id"], []).append(link)
                    return 200, link
            return self.not_found(method, path)

        # -- sockets

        def socket(self, path, query):
            parts = [p for p in path.split("/") if p]
            kind = tid = None
            if parts == ["v1", "events"]:
                kind, tid = "support", ""
            elif len(parts) == 4 and parts[:2] == ["v1", "transcriptions"] and parts[3] in ("subscribe", "events"):
                kind, tid = parts[3], parts[2]
            refuse = None
            if kind is None:
                refuse = 404
            elif not self.authorized():
                refuse = 401
            elif tid and tid not in fake.transcriptions:
                refuse = 404
            if refuse:
                fake.log("socket %s refused (%d)" % (self.path, refuse))
                with fake.lock:
                    fake.requests.append({"method": "WS", "path": self.path, "status": refuse, "authorized": self.authorized(), "at": time.time()})
                self.answer(refuse, {"code": "not_found" if refuse == 404 else "unauthorized", "status": refuse})
                return
            self.send_response(101, "Switching Protocols")
            self.send_header("Upgrade", "websocket")
            self.send_header("Connection", "Upgrade")
            self.send_header("Sec-WebSocket-Accept", wsproto.accept_key(self.headers.get("Sec-WebSocket-Key", "")))
            self.end_headers()
            self.wfile.flush()
            self.close_connection = True
            conn = wsproto.Connection(self.connection, client=False)
            lang = query.get("lang", "")
            entry = fake.add_socket(kind, tid, lang, conn)
            with fake.lock:
                fake.requests.append({"method": "WS", "path": self.path, "status": 101, "authorized": True, "at": time.time()})
            fake.log("socket %s open" % self.path)
            try:
                if kind == "subscribe":
                    with fake.lock:
                        t = fake.transcriptions[tid]
                        ready = {"type": "subscribe.ready", "lastSeq": t["_seq"], "state": t["state"]}
                    conn.send_text(json.dumps(ready))
                elif kind == "events":
                    with fake.lock:
                        live = fake.transcriptions[tid]["state"] == "live"
                    if live:
                        conn.send_text(json.dumps({"type": "transcription.started", "transcriptionId": tid}))
                else:
                    conn.send_text(json.dumps({"type": "events.ready"}))
                while True:
                    text = conn.recv_text(timeout=None)
                    try:
                        message = json.loads(text)
                    except ValueError:
                        continue
                    if kind == "subscribe" and message.get("type") == "subscribe.update":
                        entry["lang"] = message.get("lang", "")
                        fake.log("socket %s now in %r" % (self.path, entry["lang"]))
            except (wsproto.Closed, OSError):
                pass
            finally:
                entry["open"] = False
                entry["closedAt"] = time.time()
                fake.log("socket %s closed" % self.path)

        # -- the test's own door

        def control(self, method, path):
            body = self.body() if method != "GET" else {}
            if path == "/_test/state":
                self.answer(200, fake.state())
            elif path == "/_test/caption" and method == "POST":
                status, answer = fake.caption(body)
                self.answer(status, answer)
            elif path == "/_test/frame" and method == "POST":
                with fake.lock:
                    t = fake.transcriptions.get(body.get("transcription", "")) or fake.live_transcription()
                if not t:
                    self.answer(409, {"code": "invalid_state", "message": "no live transcription"})
                    return
                frame = body.get("frame", {})
                sent = fake.send_to(body.get("feed", "subscribe"), t["id"], lambda _lang: frame)
                fake.log("frame %s to %d socket(s)" % (frame.get("type"), len(sent)))
                self.answer(200, {"sentTo": sent})
            elif path == "/_test/routes" and method == "POST":
                with fake.lock:
                    for route, answer in body.items():
                        if answer is None:
                            fake.overrides.pop(route, None)
                        else:
                            fake.overrides[route] = answer
                self.answer(200, {"routes": sorted(fake.overrides)})
            elif path == "/_test/broadcasts" and method == "POST":
                with fake.lock:
                    fake.broadcasts = body.get("broadcasts", [])
                self.answer(200, {"broadcasts": fake.broadcasts})
            elif path == "/_test/quit" and method == "POST":
                self.answer(200, {})
                fake.quit.set()
            else:
                self.answer(404, {"code": "not_found"})

    return Handler


class Server(ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, request, client_address):
        # A client that hung up in the middle is no news.
        if isinstance(sys.exc_info()[1], (ConnectionError, TimeoutError)):
            return
        super().handle_error(request, client_address)


def serve(args):
    os.makedirs(args.out, exist_ok=True)
    fake = Fake(args.key, args.out, verbose=args.verbose)
    if args.routes:
        with open(args.routes, encoding="utf-8") as f:
            given = json.load(f)
        fake.overrides.update(given.get("routes", {}))
        fake.broadcasts = given.get("broadcasts", [])
    server = Server(("127.0.0.1", args.port), make_handler(fake))
    fake.api_base = "http://127.0.0.1:%d" % server.server_address[1]
    if not args.no_rtmp:

        def known_key(_app, name):
            return "" if name.split("?")[0] == STREAM_KEY else "The fake ingest does not know this stream key"

        fake.ingest = rtmp_sink.RtmpSink(("127.0.0.1", args.ingest_port), args.out, label="ingest", log=fake.log, accept=known_key)
        fake.ingest.start()
        fake.sink = rtmp_sink.RtmpSink(("127.0.0.1", args.sink_port), args.out, label="sink", log=fake.log)
        fake.sink.start()
        threading.Thread(target=fake.watch_ingest, daemon=True, name="ingest-watch").start()
    threading.Thread(target=server.serve_forever, daemon=True, name="api").start()
    state = fake.state()
    ready = {"api": state["api"], "ingest": state["ingest"], "sink": state["sink"], "key": args.key, "pid": os.getpid()}
    fake.log("listening: %s" % json.dumps(ready))
    if args.ready_file:
        with open(args.ready_file + ".part", "w", encoding="utf-8") as f:
            json.dump(ready, f)
        os.replace(args.ready_file + ".part", args.ready_file)
    print(json.dumps(ready), flush=True)
    try:
        fake.quit.wait()
    except KeyboardInterrupt:
        pass
    server.shutdown()
    if fake.ingest:
        fake.ingest.stop()
        fake.sink.stop()
    fake.log("stopped")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", type=int, default=0, help="the API's port (0: any free one)")
    parser.add_argument("--ingest-port", type=int, default=0, help="the RTMP ingest the plugin streams to")
    parser.add_argument("--sink-port", type=int, default=0, help="the RTMP server OBS itself streams to")
    parser.add_argument("--key", default="vs_key_fake", help="the API key the plugin must send")
    parser.add_argument("--out", default=".", help="where the log and the received streams (FLV) go")
    parser.add_argument("--ready-file", help="written once listening: the addresses, as JSON")
    parser.add_argument("--routes", help="a JSON file of answers to give instead of the built-in ones")
    parser.add_argument("--no-rtmp", action="store_true", help="the API only")
    parser.add_argument("--verbose", action="store_true", help="the log on standard output too")
    serve(parser.parse_args())


if __name__ == "__main__":
    main()
