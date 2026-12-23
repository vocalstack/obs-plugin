"""A client for obs-websocket 5 (the remote control OBS Studio ships with):
connect, identify (with a password when the server asks for one), then
requests answered in turn. Events are kept, newest last, for the test to look
through. Standard library only.

Protocol: https://github.com/obsproject/obs-websocket/blob/master/docs/generated/protocol.md
"""

import base64
import hashlib
import json
import socket
import time

import wsproto

OP_HELLO = 0
OP_IDENTIFY = 1
OP_IDENTIFIED = 2
OP_EVENT = 5
OP_REQUEST = 6
OP_RESPONSE = 7


class RequestFailed(Exception):
    def __init__(self, request, code, comment):
        super().__init__("%s failed (%s): %s" % (request, code, comment))
        self.request = request
        self.code = code
        self.comment = comment


def auth_string(password, salt, challenge):
    """base64(sha256(base64(sha256(password + salt)) + challenge)), as the protocol asks."""
    secret = base64.b64encode(hashlib.sha256((password + salt).encode("utf-8")).digest()).decode("ascii")
    return base64.b64encode(hashlib.sha256((secret + challenge).encode("utf-8")).digest()).decode("ascii")


class Obs:
    def __init__(self, host="127.0.0.1", port=4455, password="", timeout=10):
        self.events = []
        self.next_id = 0
        self.conn = wsproto.connect(host, port, "/", timeout=timeout)
        hello = self._read(timeout)
        if hello.get("op") != OP_HELLO:
            raise RuntimeError("obs-websocket did not say hello: %r" % (hello,))
        self.hello = hello["d"]
        identify = {"rpcVersion": 1}
        auth = self.hello.get("authentication")
        if auth:
            identify["authentication"] = auth_string(password, auth["salt"], auth["challenge"])
        self._write(OP_IDENTIFY, identify)
        identified = self._read(timeout)
        if identified.get("op") != OP_IDENTIFIED:
            raise RuntimeError("obs-websocket did not accept the identify: %r" % (identified,))

    def _write(self, op, data):
        self.conn.send_text(json.dumps({"op": op, "d": data}))

    def _read(self, timeout):
        return json.loads(self.conn.recv_text(timeout=timeout))

    def call(self, request, timeout=20, **data):
        """One request; its responseData, or RequestFailed."""
        self.next_id += 1
        request_id = "r%d" % self.next_id
        self._write(OP_REQUEST, {"requestType": request, "requestId": request_id, "requestData": data})
        deadline = time.time() + timeout
        while True:
            left = deadline - time.time()
            if left <= 0:
                raise TimeoutError("%s: no answer from OBS in %d s" % (request, timeout))
            try:
                message = self._read(left)
            except socket.timeout:
                raise TimeoutError("%s: no answer from OBS in %d s" % (request, timeout)) from None
            if message.get("op") == OP_EVENT:
                self.events.append(message["d"])
                continue
            if message.get("op") != OP_RESPONSE or message["d"].get("requestId") != request_id:
                continue
            status = message["d"].get("requestStatus", {})
            if not status.get("result"):
                raise RequestFailed(request, status.get("code"), status.get("comment", ""))
            return message["d"].get("responseData") or {}

    def close(self):
        self.conn.close()


NOT_READY = 207  # OBS is still loading: asked again


def wait_for_obs(host, port, password="", timeout=120):
    """Connects once OBS answers and has finished loading: OBS opens the port a
    while after it starts, and refuses requests until its scenes are loaded."""
    deadline = time.time() + timeout
    last = None
    while time.time() < deadline:
        try:
            obs = Obs(host, port, password)
        except (OSError, wsproto.Closed, RuntimeError, ValueError) as e:
            last = e
            time.sleep(1)
            continue
        while time.time() < deadline:
            try:
                obs.call("GetVersion")
                return obs
            except RequestFailed as e:
                if e.code != NOT_READY:
                    raise
                last = e
                time.sleep(0.5)
            except (OSError, wsproto.Closed, TimeoutError) as e:
                last = e
                break
        obs.close()
    raise TimeoutError("obs-websocket on %s:%d was not ready in %d s (last: %s)" % (host, port, timeout, last))
