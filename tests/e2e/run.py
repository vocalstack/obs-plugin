#!/usr/bin/env python3
"""The end-to-end test: a real OBS Studio with the plugin, a made-up VocalStack
(fake_vocalstack.py) and OBS's own remote control (obs-websocket).

Each scenario is one start of OBS with a settings file of its own, as the dock
would have left it, and does what somebody at the dock does:

  english            signed in, VocalStack Captions in the scene, closed
                     captions and those on the video in English, the language
                     spoken: the caption is on the video (in OBS
                     and in the stream as it left OBS), the stream's closed
                     captions (CEA-608) say the same words, and after Stop the
                     caption is gone
  new-install        an install that never had the captions on the video, a
                     scene without them: the first Start puts them there by
                     itself, and the caption shows on the video and in the stream
  stream-first       a new install whose first use is going live: OBS's stream
                     starts no captions and nothing is added to the scene; the
                     first Start by hand puts the captions on the video; from
                     then on captions stop and start with the stream
  starts-with-stream an install in use, set to start with OBS, that never had
                     the captions on the video: the stream starts the captions
                     and nothing is put into the picture going out
  existing-install   an install from before that rule, the same scene: Start
                     adds nothing
  russian            Auto detect with closed captions as spoken: Russian is
                     heard, the caption shows on the video and the closed
                     captions carry nothing at all; then English is heard, and
                     they carry it again

OBS runs with a home folder of its own under --work, so no real OBS settings
are read or written, and with every address but this computer's unreachable.
Each wait polls until a timeout and says what it last saw. What a failure
needs is left in <work>/out/<scenario>: OBS's log, the fake's log, the pictures
taken and the streams received.

    python3 tests/e2e/run.py --plugin-binary .../vocalstack-obs.so --plugin-data data    (Linux)
    python3 tests/e2e/run.py --plugin-bundle .../vocalstack-obs.plugin                   (macOS)
    ... [scenario ...]     only those named
"""

import argparse
import base64
import glob
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import traceback
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import cc_reader  # noqa: E402
import frames  # noqa: E402
import obs_websocket  # noqa: E402
import wsproto  # noqa: E402

API_KEY = "vs_key_e2e_test"
SCENE = "Captions test"
PROFILE = "CaptionsTest"
CAPTIONS_INPUT = "VocalStack Captions"
BACKDROP = 0xFF00A000  # 0xAABBGGRR: plain green
NAVY = 0xFF290C0A  # the captions' own navy, opaque
# A small picture: OBS draws and encodes it without a graphics card, on a CI
# runner's few cores, and keeps up.
CANVAS = (640, 360)
LOOK_AT = CANVAS  # the size pictures are looked at in
CAPTIONS_WIDTH = 500
CAPTIONS_FONT_PX = 20
CAPTIONS_AT = (70.0, 270.0)

# The lines "heard". Plain words CEA-608 carries as they are; each fits its two
# rows of 32 letters.
FIRST = "Hello from the caption test"
SECOND = "This second caption is much longer than the first one was"
THIRD = "Closed captions reach the stream"
# Russian: one that is mostly figures (what CEA-608 could show of it, "3:2, 45
# , 2024 , 100%", is not a caption), then one of words.
RUSSIAN_FIGURES = "\u0421\u0447\u0451\u0442 3:2, 45 \u043c\u0438\u043d\u0443\u0442\u0430, 2024 \u0433\u043e\u0434, 100%"
RUSSIAN_WORDS = "\u041f\u0440\u0438\u0432\u0435\u0442, \u043c\u0438\u0440! \u042d\u0442\u043e \u043f\u0440\u043e\u0432\u0435\u0440\u043a\u0430 \u0441\u0443\u0431\u0442\u0438\u0442\u0440\u043e\u0432."
ENGLISH_AGAIN = ["Now the talk is in English", "Closed captions are back", "And they stay with the stream"]


class Failure(Exception):
    pass


class Report:
    def __init__(self):
        self.passed = 0
        self.failed = 0
        self.started = time.time()

    def _line(self, mark, what, detail):
        print("%s %6.1fs  %s%s" % (mark, time.time() - self.started, what, ("  [" + detail + "]") if detail else ""), flush=True)

    def ok(self, what, detail=""):
        self.passed += 1
        self._line("ok  ", what, detail)

    def fail(self, what, detail=""):
        self.failed += 1
        self._line("FAIL", what, detail)

    def note(self, text):
        print("     %6.1fs  %s" % (time.time() - self.started, text), flush=True)

    def check(self, what, good, detail=""):
        (self.ok if good else self.fail)(what, detail)
        return good


def wait_until(report, what, probe, timeout, every=0.3):
    """Polls `probe()` -> (good, what it saw) until good or `timeout` seconds."""
    deadline = time.time() + timeout
    seen = ""
    while True:
        try:
            good, seen = probe()
        except (OSError, obs_websocket.RequestFailed, TimeoutError, ValueError, IndexError) as e:
            good, seen = False, "%s: %s" % (type(e).__name__, e)
        if good:
            report.ok(what, str(seen))
            return seen
        if time.time() >= deadline:
            raise Failure("%s: not within %d s; last seen: %s" % (what, timeout, seen))
        time.sleep(every)


# ---------------------------------------------------------------- the fake


class FakeClient:
    def __init__(self, base):
        self.base = base
        # Whatever proxy the environment names is not for localhost.
        self.opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))

    def call(self, path, body=None):
        data = json.dumps(body).encode("utf-8") if body is not None else None
        request = urllib.request.Request(self.base + path, data=data, headers={"Content-Type": "application/json"})
        try:
            with self.opener.open(request, timeout=10) as answer:
                return json.loads(answer.read().decode("utf-8"))
        except urllib.error.HTTPError as e:
            raise Failure("the fake API answered %d to %s: %s" % (e.code, path, e.read().decode("utf-8", "replace")))

    def state(self):
        return self.call("/_test/state")

    def caption(self, text, language=None, translations=None):
        body = {"text": text, "translations": translations or {}}
        if language:
            body["language"] = language
        return self.call("/_test/caption", body)


def start_fake(out, python):
    ready_file = os.path.join(out, "fake-ready.json")
    if os.path.exists(ready_file):
        os.remove(ready_file)
    process = subprocess.Popen(
        [python, os.path.join(HERE, "fake_vocalstack.py"), "--key", API_KEY, "--out", out, "--ready-file", ready_file],
        stdout=subprocess.DEVNULL,
        stderr=open(os.path.join(out, "fake-vocalstack.stderr"), "w"),
    )
    deadline = time.time() + 15
    while not os.path.exists(ready_file):
        if process.poll() is not None or time.time() > deadline:
            raise Failure("the fake VocalStack did not start (see fake-vocalstack.stderr)")
        time.sleep(0.1)
    with open(ready_file, encoding="utf-8") as f:
        return process, json.load(f)


# ---------------------------------------------------------------- what OBS is given


def make_speech(ffmpeg, path, report):
    """Something speaking, for the scene: synthesized speech where ffmpeg has a
    voice (libflite), else a tone that comes and goes as speech does."""
    filters = subprocess.run([ffmpeg, "-hide_banner", "-filters"], capture_output=True, text=True).stdout
    said = "This is the caption test speaking. The quick brown fox jumps over the lazy dog. One two three four five."
    attempts = []
    if re.search(r"^\s*\S+\s+flite\s", filters, re.M):
        attempts.append(("synthesized speech", "flite=text='%s':voice=slt" % said, []))
    attempts.append(("a pulsing tone (this ffmpeg has no voice)", "sine=frequency=220:sample_rate=48000:duration=8", ["-af", "tremolo=f=3:d=0.9,volume=4dB"]))
    for name, source, extra in attempts:
        done = subprocess.run(
            [ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i", source, *extra, "-ar", "48000", "-ac", "2", path],
            capture_output=True,
            text=True,
        )
        if done.returncode == 0 and os.path.getsize(path) > 10000:
            report.note("the scene's audio: %s" % name)
            return
        report.note("could not make %s: %s" % (name, done.stderr.strip()[-200:]))
    raise Failure("ffmpeg could not make the scene's audio")


def obs_layout(home):
    """Where OBS keeps things under `home`, and how the plugin is installed there."""
    if sys.platform == "darwin":
        config = os.path.join(home, "Library", "Application Support", "obs-studio")
    else:
        config = os.path.join(home, ".config", "obs-studio")
    return config


def install_plugin(args, config):
    plugins = os.path.join(config, "plugins")
    os.makedirs(plugins, exist_ok=True)
    if args.plugin_bundle:
        target = os.path.join(plugins, os.path.basename(os.path.normpath(args.plugin_bundle)))
        shutil.copytree(args.plugin_bundle, target, symlinks=True)
        return target
    name = os.path.splitext(os.path.basename(args.plugin_binary))[0]
    binary_dir = os.path.join(plugins, name, "bin", "64bit")
    os.makedirs(binary_dir)
    shutil.copy2(args.plugin_binary, binary_dir)
    shutil.copytree(args.plugin_data, os.path.join(plugins, name, "data"))
    return os.path.join(plugins, name)


def write_obs_config(config, ready, websocket_port, plugin_settings, language=None):
    def write(path, text):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)

    # No first-run wizard, no macOS permissions window, no questions on the
    # way out.
    general = (
        "[General]\nFirstRun=true\nConfirmOnExit=false\nEnableAutoUpdates=false\nInfoIncrement=999\n"
        "LastVersion=999999999\nMacOSPermissionsDialogLastShown=99\n"
    )
    # OBS in another language than English, as chosen in its settings.
    if language:
        general += "Language=%s\n" % language
    basic = "[Basic]\nProfile=%s\nProfileDir=%s\nSceneCollection=%s\nSceneCollectionFile=%s\nConfigOnNewProfile=false\n" % (
        PROFILE,
        PROFILE,
        PROFILE,
        PROFILE,
    )
    window = "[BasicWindow]\nSysTrayEnabled=false\nWarnBeforeStartingStream=false\nWarnBeforeStoppingStream=false\nWarnBeforeStoppingRecord=false\n"
    write(os.path.join(config, "global.ini"), general + basic + window)
    write(os.path.join(config, "user.ini"), general + basic + window)

    profile = os.path.join(config, "basic", "profiles", PROFILE)
    write(
        os.path.join(profile, "basic.ini"),
        "[General]\nName=%s\n"
        "[Video]\nBaseCX=%d\nBaseCY=%d\nOutputCX=%d\nOutputCY=%d\nFPSType=0\nFPSCommon=30\n"
        "[Audio]\nSampleRate=48000\nChannelSetup=Stereo\n"
        "[Output]\nMode=Simple\n"
        "[SimpleOutput]\nStreamEncoder=x264\nVBitrate=800\nABitrate=128\nPreset=veryfast\nUseAdvanced=false\n"
        % (PROFILE, CANVAS[0], CANVAS[1], CANVAS[0], CANVAS[1]),
    )
    write(
        os.path.join(profile, "service.json"),
        json.dumps({"type": "rtmp_custom", "settings": {"server": ready["sink"], "key": "obs-stream", "use_auth": False}}),
    )
    # A scene collection of one empty scene: no microphone or desktop audio of
    # this computer's is added, as a first start would.
    write(
        os.path.join(config, "basic", "scenes", PROFILE + ".json"),
        json.dumps(
            {
                "name": PROFILE,
                "current_scene": "Scene",
                "current_program_scene": "Scene",
                "scene_order": [{"name": "Scene"}],
                "sources": [{"id": "scene", "versioned_id": "scene", "name": "Scene", "settings": {"items": [], "id_counter": 0}}],
                "groups": [],
                "transitions": [],
            }
        ),
    )
    write(
        os.path.join(config, "plugin_config", "obs-websocket", "config.json"),
        json.dumps(
            {
                "alerts_enabled": False,
                "auth_required": False,
                "first_load": False,
                "server_enabled": True,
                "server_password": "",
                "server_port": websocket_port,
            }
        ),
    )
    # The plugin's own settings, as the dock leaves them.
    write(os.path.join(config, "plugin_config", "vocalstack-obs", "settings.json"), json.dumps(plugin_settings))


def obs_command(args, websocket_port):
    flags = [
        "--multi",
        "--disable-shutdown-check",
        "--disable-missing-files-check",
        "--disable-updater",
        "--profile",
        PROFILE,
        "--collection",
        PROFILE,
        "--websocket_port",
        str(websocket_port),
    ]
    return [args.obs, *flags]


def obs_environment(home, ready):
    env = dict(os.environ)
    env["HOME"] = home
    env["CFFIXED_USER_HOME"] = home  # macOS: where ~/Library is looked for
    env["XDG_CONFIG_HOME"] = os.path.join(home, ".config")
    env["XDG_DATA_HOME"] = os.path.join(home, ".local", "share")
    env["XDG_CACHE_HOME"] = os.path.join(home, ".cache")
    env["VOCALSTACK_API"] = ready["api"]
    env["VOCALSTACK_APP"] = ready["api"]
    # Only this computer is reachable: anything else dies at a closed port.
    for name in ("http_proxy", "https_proxy", "HTTP_PROXY", "HTTPS_PROXY", "all_proxy", "ALL_PROXY"):
        env[name] = "http://127.0.0.1:9"
    env["no_proxy"] = env["NO_PROXY"] = "127.0.0.1,localhost"
    if sys.platform.startswith("linux"):
        env.setdefault("LIBGL_ALWAYS_SOFTWARE", "1")
        env.setdefault("QT_QPA_PLATFORM", "xcb")
    return env


def wait_for_own_home(process, config, timeout=45):
    """OBS writes its log under the home it was given within seconds. If it
    does not, it is not using that home: stopped at once, before it can touch
    anything of the person's own."""
    deadline = time.time() + timeout
    while time.time() < deadline:
        if glob.glob(os.path.join(config, "logs", "*.txt")):
            return
        if process.poll() is not None:
            raise Failure("OBS exited with code %s before it wrote a log (see obs-stdout.txt)" % process.returncode)
        time.sleep(0.25)
    process.kill()
    raise Failure("OBS wrote no log under %s in %d s: it is not using the test's home folder, so it was stopped" % (config, timeout))


def stop_obs(process, report):
    if process.poll() is not None:
        return process.returncode
    # OBS closes its window on an interrupt, as on its own Exit: only this
    # copy of it, whatever other OBS is running.
    process.send_signal(signal.SIGINT)
    try:
        return process.wait(timeout=20)
    except subprocess.TimeoutExpired:
        report.note("OBS did not quit in 20 s: killed")
        process.kill()
        return process.wait(timeout=10)


def collect_obs_logs(config, out):
    logs = sorted(glob.glob(os.path.join(config, "logs", "*.txt")))
    for i, path in enumerate(logs):
        shutil.copy2(path, os.path.join(out, "obs-log%s.txt" % ("" if i == len(logs) - 1 else "-%d" % i)))
    crashes = sorted(glob.glob(os.path.join(config, "crashes", "*")))
    for path in crashes:
        shutil.copy2(path, os.path.join(out, "obs-crash-" + os.path.basename(path)))
    return logs, crashes


# ---------------------------------------------------------------- looking at OBS


class Camera:
    """Pictures of OBS's scene, looked at small and kept full size."""

    def __init__(self, obs, out, formats):
        self.obs = obs
        self.out = out
        self.fast = "ppm" if "ppm" in formats else "png"
        self.count = 0

    def _shot(self, image_format, size=None):
        data = {"sourceName": SCENE, "imageFormat": image_format}
        if size:
            data["imageWidth"], data["imageHeight"] = size
        answer = self.obs.call("GetSourceScreenshot", **data)
        return base64.b64decode(answer["imageData"].split(",", 1)[1])

    def look(self):
        return frames.Look(frames.read_picture(self._shot(self.fast, LOOK_AT)))

    def keep(self, name):
        self.count += 1
        path = os.path.join(self.out, "obs-%02d-%s.png" % (self.count, name))
        with open(path, "wb") as f:
            f.write(self._shot("png"))
        return path


def normal(text):
    return " ".join(re.sub(r"[^a-z0-9]+", " ", text.lower()).split())


def read_608(flv, out):
    """The closed captions in `flv`'s video, as plain text, one caption a line
    (cc_reader: ffmpeg skips the caption data where OBS puts it)."""
    try:
        captions, pairs = cc_reader.read_captions(flv)
    except (OSError, ValueError, IndexError) as e:
        return "", 0, "%s: %s" % (type(e).__name__, e)
    with open(os.path.join(out, "stream-closed-captions.txt"), "w", encoding="utf-8") as f:
        f.write("%d CEA-608 byte pairs\n" % pairs)
        for ms, text in captions:
            f.write("%8.2f s  %s\n" % (ms / 1000.0, text))
    return "\n".join(text for _, text in captions), pairs, ""


def stream_looks(ffmpeg, flv, out, keep_every=4):
    """What each half second of `flv`'s video holds; some frames kept as PNG."""
    width, height = LOOK_AT
    done = subprocess.run(
        [ffmpeg, "-hide_banner", "-loglevel", "error", "-i", flv, "-vf", "fps=2,scale=%d:%d" % (width, height), "-f", "rawvideo", "-pix_fmt", "rgb24", "-"],
        capture_output=True,
        timeout=300,
    )
    size = width * height * 3
    looks = []
    for i in range(len(done.stdout) // size):
        picture = frames.Picture(width, height, done.stdout[i * size : (i + 1) * size])
        look = frames.Look(picture)
        looks.append(look)
        if i % keep_every == 0 or look.shows_caption() != (looks[-2].shows_caption() if len(looks) > 1 else False):
            with open(os.path.join(out, "stream-%03d.png" % i), "wb") as f:
                f.write(frames.write_png(picture))
    return looks, done.stderr.decode("utf-8", "replace").strip()[-300:]


def loudness(ffmpeg, flv):
    """The loudest sample of `flv`'s audio in dB (None when it has none)."""
    done = subprocess.run(
        [ffmpeg, "-hide_banner", "-nostats", "-i", flv, "-vn", "-af", "volumedetect", "-f", "null", "-"],
        capture_output=True,
        text=True,
        timeout=120,
    )
    found = re.search(r"max_volume:\s*(-?[\d.]+) dB", done.stderr)
    return float(found.group(1)) if found else None


# ---------------------------------------------------------------- one start of OBS


class Stage:
    """One start of OBS under test: its remote control, the stand-in
    VocalStack, and the pictures taken."""

    def __init__(self, args, report, fake, out, speech):
        self.args = args
        self.report = report
        self.fake = fake
        self.out = out
        self.speech = speech
        self.obs = None
        self.camera = None

    # -- OBS and the scene

    def connect(self):
        report = self.report
        self.obs = obs_websocket.wait_for_obs("127.0.0.1", self.args.websocket_port, timeout=self.args.start_timeout)
        version = self.obs.call("GetVersion")
        report.ok("OBS answers its remote control", "OBS %s, obs-websocket %s, %s" % (version.get("obsVersion"), version.get("obsWebSocketVersion"), version.get("platformDescription")))
        self.camera = Camera(self.obs, self.out, version.get("supportedImageFormats", []))
        kinds = self.obs.call("GetInputKindList", unversioned=True)["inputKinds"]
        if not report.check("the plugin is loaded: OBS lists the VocalStack Captions source", "vocalstack_captions" in kinds):
            raise Failure("OBS did not load the plugin (see obs-log.txt)")
        hotkeys = self.obs.call("GetHotkeyList")["hotkeys"]
        for name in ("vocalstack.start", "vocalstack.stop"):
            if not report.check("the %s hotkey is registered" % name, name in hotkeys):
                raise Failure("the plugin's hotkeys are missing")

        def signed_in():
            s = self.fake.state()
            me = [r for r in s["requests"] if r["path"] == "/v1/me"]
            return bool(me) and all(r["authorized"] for r in me) and s["refused"] == 0, "%d reads of /v1/me, %d requests refused" % (len(me), s["refused"])

        wait_until(report, "the plugin is signed in from its settings: it read the account with its key", signed_in, 30)

    def make_scene(self, captions, lang=""):
        """A plain backdrop and something speaking; with `captions`, the
        VocalStack Captions source too, as Sources > + adds it, in `lang`
        ("" as spoken)."""
        obs = self.obs
        obs.call("CreateScene", sceneName=SCENE)
        obs.call("SetCurrentProgramScene", sceneName=SCENE)
        obs.call("CreateInput", sceneName=SCENE, inputName="Backdrop", inputKind="color_source_v3", inputSettings={"color": BACKDROP, "width": CANVAS[0], "height": CANVAS[1]})
        obs.call("CreateInput", sceneName=SCENE, inputName="Speech", inputKind="ffmpeg_source", inputSettings={"is_local_file": True, "local_file": self.speech, "looping": True, "restart_on_activate": False})
        if captions:
            made = obs.call(
                "CreateInput",
                sceneName=SCENE,
                inputName=CAPTIONS_INPUT,
                inputKind="vocalstack_captions",
                inputSettings={
                    "lang": lang,
                    "width": CAPTIONS_WIDTH,
                    "lines": 2,
                    "font": {"face": self.args.font, "size": CAPTIONS_FONT_PX, "flags": 1},
                    "color": 0xFFFFFFFF,
                    "background": NAVY,
                    # Never hidden for silence: only Stop takes the caption away here.
                    "hide_after": 0,
                },
            )
            obs.call("SetSceneItemTransform", sceneName=SCENE, sceneItemId=made["sceneItemId"], sceneItemTransform={"positionX": CAPTIONS_AT[0], "positionY": CAPTIONS_AT[1]})
        self.report.ok("the scene is made: a backdrop, a looping media source that speaks%s" % (", VocalStack Captions" if captions else " (no captions source)"))
        wait_until(self.report, "before captions start, the video shows no caption", self.nothing_shown, 20)
        self.camera.keep("before")

    def captions_in_scene(self):
        """The VocalStack Captions items of the scene, and every such source OBS has."""
        items = [i for i in self.obs.call("GetSceneItemList", sceneName=SCENE)["sceneItems"] if i.get("inputKind") == "vocalstack_captions"]
        inputs = self.obs.call("GetInputList", inputKind="vocalstack_captions")["inputs"]
        return items, inputs

    def nothing_shown(self):
        look = self.camera.look()
        return look.shows_nothing(), str(look)

    def caption_shown(self):
        look = self.camera.look()
        return look.shows_caption(), str(look)

    # -- OBS's own stream

    def sink(self):
        got = [p for p in self.fake.state()["sinkPublishers"] if p["file"]]
        return got[-1] if got else None

    def start_stream(self):
        self.obs.call("StartStream")

        def streaming():
            status = self.obs.call("GetStreamStatus")
            got = self.sink()
            tags = got["videoTags"] if got and got["publishing"] else 0
            return status.get("outputActive") and tags > 15, "OBS says active: %s; the sink has %d video frames" % (status.get("outputActive"), tags)

        wait_until(self.report, "OBS is streaming to the local streaming service", streaming, 45)

    def stream_goes_on(self, frames, what):
        got = self.sink()
        had = got["videoTags"] if got else 0

        def went_on():
            now = self.sink()
            more = (now["videoTags"] if now else 0) - had
            return more >= frames, "%d more video frames reached the streaming service" % more

        wait_until(self.report, what, went_on, 45)

    def stop_stream(self):
        self.obs.call("StopStream")

        def over():
            status = self.obs.call("GetStreamStatus")
            open_now = [p for p in self.fake.state()["sinkPublishers"] if not p["closed"]]
            return not status.get("outputActive") and not open_now, "OBS says active: %s; sink connections open: %d" % (status.get("outputActive"), len(open_now))

        wait_until(self.report, "OBS stopped streaming", over, 45)

    def closed_captions(self):
        """The stream's closed captions as far as the streaming service has
        them: (the reader's Screen, byte pairs), or (None, 0) with no stream."""
        got = self.sink()
        return cc_reader.read_screen(got["file"]) if got else (None, 0)

    def in_closed_captions(self, line):
        def probe():
            screen, pairs = self.closed_captions()
            if screen is None:
                return False, "the streaming service has no stream"
            texts = [text for _, text in screen.shown]
            return normal(line) in normal(" ".join(texts)), "%d byte pairs so far; captions so far: %s" % (pairs, texts[-3:] or "none")

        return probe

    # -- captions

    def start_captions(self, feeds, by_hand=True):
        """Start, as the dock's button and its hotkey do (`by_hand` False:
        nothing is pressed, OBS's stream is to have started them). `feeds`:
        how many caption feeds must open in each language ("" as spoken)."""
        report, fake = self.report, self.fake
        if by_hand:
            self.obs.call("TriggerHotkeyByName", hotkeyName="vocalstack.start")

        def live():
            s = fake.state()
            states = {tid: t["state"] for tid, t in s["transcriptions"].items()}
            return "live" in states.values(), "transcriptions: %s; last requests: %s" % (states or "none", ", ".join("%s %s %d" % (r["method"], r["path"], r["status"]) for r in s["requests"][-4:]))

        wait_until(report, "Start made a live transcription at the API" if by_hand else "OBS streaming started a live transcription at the API, with nothing pressed", live, 45)

        def hearing():
            s = fake.state()
            got = [p for p in s["ingestPublishers"] if p["publishing"]]
            if not got:
                return False, "nothing is published to the ingest"
            return got[0]["audioTags"] > 40 and got[0]["name"].startswith(s["streamKey"]), "%s: %d audio packets" % (got[0]["name"], got[0]["audioTags"])

        wait_until(report, "the plugin streams the scene's audio to VocalStack with its stream key", hearing, 45)

        def open_feeds():
            langs = [s["lang"] for s in fake.state()["sockets"] if s["open"] and s["kind"] == "subscribe"]
            said = ", ".join(sorted(lang or "as spoken" for lang in langs)) or "none"
            return all(langs.count(lang) >= n for lang, n in feeds.items()), "caption feeds open: %s" % said

        wanted = ", ".join("%d %s" % (n, lang or "as spoken") for lang, n in feeds.items())
        wait_until(report, "the caption feeds are open (%s)" % wanted, open_feeds, 30)

    def say(self, text, language=None):
        got = self.fake.caption(text, language)
        if not got["sentTo"]:
            raise Failure("the fake had no caption feed to send %r to" % text)

    def press_stop(self):
        self.obs.call("TriggerHotkeyByName", hotkeyName="vocalstack.stop")

    def captions_running(self):
        """What of a captions session there is at VocalStack right now:
        (live transcriptions, streams to the ingest, caption feeds open)."""
        s = self.fake.state()
        live = [tid for tid, t in s["transcriptions"].items() if t["state"] == "live"]
        publishing = [p for p in s["ingestPublishers"] if p["publishing"]]
        feeds = [x for x in s["sockets"] if x["open"] and x["kind"] in ("subscribe", "events")]
        return live, publishing, feeds

    def stop_captions(self, pressed=False, what="Stop ended the transcription at the API, the stream to VocalStack and the feeds"):
        """Stop, as the dock's Stop and its hotkey do (`pressed`: already done,
        or it is to happen by itself), through to the end of everything
        Start began."""
        if not pressed:
            self.press_stop()

        def ended():
            s = self.fake.state()
            states = {tid: (t["state"], t["stops"]) for tid, t in s["transcriptions"].items()}
            publishing = [p for p in s["ingestPublishers"] if p["publishing"]]
            open_now = [x for x in s["sockets"] if x["open"] and x["kind"] in ("subscribe", "events")]
            good = states and all(state == "ended" for state, _ in states.values()) and not publishing and not open_now
            return good, "transcriptions: %s; ingest publishers: %d; feeds open: %d" % (states, len(publishing), len(open_now))

        wait_until(self.report, what, ended, 60)


def describe(items):
    return ", ".join("%s (%s)" % (i.get("sourceName") or i.get("inputName"), "shown" if i.get("sceneItemEnabled", True) else "hidden") for i in items) or "none"


def stream_received(report, state):
    sink = [p for p in state["sinkPublishers"] if p["file"]]
    if not report.check("the streaming service received OBS's stream", bool(sink) and sink[-1]["videoTags"] > 30, "%d stream(s)" % len(sink)):
        return None
    return sink[-1]["file"]


def in_russian_after(report, args, state, out, config):
    english_after(report, args, state, out, config)
    said = ""
    for path in glob.glob(os.path.join(config, "logs", "*.txt")):
        with open(path, encoding="utf-8", errors="replace") as f:
            said += f.read()
    report.check("the plugin's interface is in Russian (OBS's log says so)", "interface in ru-RU" in said)
    report.check("and its translations were taken away again when the plugin unloaded", "plugin unloaded" in said)


def stream_video(report, args, flv, out, what):
    """The stream's own video: a caption in the middle, none at either end."""
    looks, error = stream_looks(args.ffmpeg, flv, out)
    with_caption = [i for i, look in enumerate(looks) if look.shows_caption()]
    report.check(what, len(with_caption) >= 3, error or "%d of %d half seconds" % (len(with_caption), len(looks)))
    if looks:
        report.check("the stream's video starts without a caption", looks[0].shows_nothing(), str(looks[0]))
        report.check("the stream's video ends without a caption", len(looks) > 2 and looks[-1].shows_nothing() and looks[-2].shows_nothing(), str(looks[-1]))


def saved_settings(config):
    with open(os.path.join(config, "plugin_config", "vocalstack-obs", "settings.json"), encoding="utf-8") as f:
        return json.load(f)


# ---------------------------------------------------------------- the scenarios

SIGNED_IN = {
    "apiKey": API_KEY,
    "account": "Test Person",
    "viaConnect": True,
    "workspaceId": "w_fake",
    "workspaceName": "Test Workspace",
    "dockShown": True,
    "autoUpdate": False,
}


def in_the_language_spoken(stage):
    # The captions on the video set to English too, not As spoken: English is
    # spoken, so no line has a translation, and each shows all the same.
    english(stage, "en")


def english(stage, lang=""):
    report, camera = stage.report, stage.camera
    stage.make_scene(captions=True, lang=lang)
    stage.start_stream()
    stage.start_captions({"": 1 if lang else 2, "en": 1})

    # a. A line is heard: it shows on the video.
    stage.say(FIRST)
    wait_until(report, "a. a line is heard and the video shows a caption", stage.caption_shown, 20)
    first = camera.look()
    camera.keep("first-caption")
    wait_until(report, "b. the line is in the closed captions of the stream leaving OBS", stage.in_closed_captions(FIRST), 30, every=0.5)

    stage.say(SECOND)

    def wider():
        look = camera.look()
        return look.shows_caption() and look.box_width > first.box_width + 30, "the first caption's box was %d wide; now %s" % (first.box_width, look)

    wait_until(report, "a. a longer line is heard and the caption's box grows with it", wider, 20)
    camera.keep("second-caption")
    wait_until(report, "b. the longer line is in the stream's closed captions, on its two rows", stage.in_closed_captions(SECOND), 30, every=0.5)
    stage.say(THIRD)
    wait_until(report, "b. a third line follows it there", stage.in_closed_captions(THIRD), 30, every=0.5)

    # c. Stop: the caption leaves the video.
    still = camera.look()
    report.check("the caption is still on the video just before Stop", still.shows_caption(), str(still))
    stopped_at = time.time()
    stage.press_stop()
    wait_until(report, "c. after Stop, the caption is gone from the video", stage.nothing_shown, 20)
    report.note("gone %.1f s after Stop" % (time.time() - stopped_at))
    camera.keep("after-stop")
    stage.stop_captions(pressed=True)
    stage.stream_goes_on(60, "the stream goes on after Stop (captions and streaming are apart)")
    stage.stop_stream()


def english_after(report, args, state, out, config):
    flv = stream_received(report, state)
    if not flv:
        return
    text, pairs, error = read_608(flv, out)
    got = normal(text)
    report.check("b. the stream carries closed captions (CEA-608)", pairs > 0 and bool(got), error or "%d byte pairs" % pairs)
    for line in (FIRST, SECOND, THIRD):
        report.check("b. the stream's closed captions say %r" % line, normal(line) in got, "read back: %r" % text.replace("\n", " / ")[-300:])
    stream_video(report, args, flv, out, "a. the stream's own video shows the caption")
    ingest = [p for p in state["ingestPublishers"] if p["file"]]
    if report.check("VocalStack's ingest received the plugin's stream", bool(ingest) and ingest[-1]["audioTags"] > 40, "%d stream(s)" % len(ingest)):
        peak = loudness(args.ffmpeg, ingest[-1]["file"])
        report.check("what VocalStack would hear is the scene's audio, not silence", peak is not None and peak > -40, "loudest sample %s dB" % peak)


def new_install(stage):
    report, camera = stage.report, stage.camera
    stage.make_scene(captions=False)
    items, inputs = stage.captions_in_scene()
    report.check("before the first Start there is no VocalStack Captions source", not items and not inputs, "in the scene: %s; in OBS: %s" % (describe(items), describe(inputs)))
    stage.start_captions({"": 2})
    items, inputs = stage.captions_in_scene()
    report.check("a. the first Start put VocalStack Captions in the scene by itself, showing", len(items) == 1 and len(inputs) == 1 and items[0].get("sceneItemEnabled"), "in the scene: %s" % describe(items))
    stage.start_stream()
    stage.say(FIRST)
    wait_until(report, "a. a line is heard and the video shows it, with nothing added by hand", stage.caption_shown, 20)
    camera.keep("first-caption")
    stage.stream_goes_on(75, "the stream carries the caption for a while")
    stage.press_stop()
    wait_until(report, "after Stop, the caption is gone from the video", stage.nothing_shown, 20)
    stage.stop_captions(pressed=True)
    items, _ = stage.captions_in_scene()
    report.check("the captions source stays in the scene for the next stream", len(items) == 1, describe(items))
    stage.stream_goes_on(45, "the stream goes on after Stop")
    stage.stop_stream()


def new_install_after(report, args, state, out, config):
    flv = stream_received(report, state)
    if flv:
        stream_video(report, args, flv, out, "a. the stream's own video shows the caption")
        screen, pairs = cc_reader.read_screen(flv)
        report.check("closed captions are off: the stream carries none", not screen.marks, "%d byte pairs, %d letters and marks" % (pairs, len(screen.marks)))
    sent = [t["settings"].get("spokenLanguage") for t in state["transcriptions"].values()]
    report.check("nobody chose a language: English was sent (OBS is in English), not Auto detect", sent == ["en"], "spokenLanguage sent: %s" % json.dumps(sent))
    saved = saved_settings(config)
    report.check("the install now counts as one that has had the captions on the video", saved.get("captionsPlaced") is True, "captionsPlaced: %r" % saved.get("captionsPlaced"))


def stream_first(stage):
    """A new install whose first use is going live: nothing starts by
    itself; the first Start by hand puts the captions on the video; from
    then on captions stop and start with the stream."""
    report, camera = stage.report, stage.camera
    stage.make_scene(captions=False)
    stage.start_stream()
    stage.stream_goes_on(150, "the stream runs for a few seconds")
    live, publishing, feeds = stage.captions_running()
    transcriptions = stage.fake.state()["transcriptions"]
    report.check("a. on a new install, OBS going live starts no captions by itself", not transcriptions and not publishing and not feeds, "transcriptions: %d; streams to VocalStack: %d; feeds open: %d" % (len(transcriptions), len(publishing), len(feeds)))
    items, inputs = stage.captions_in_scene()
    report.check("a. and nothing was added to the scene", not items and not inputs, "in the scene: %s; in OBS: %s" % (describe(items), describe(inputs)))
    look = camera.look()
    report.check("a. the video going out shows no caption", look.shows_nothing(), str(look))

    stage.start_captions({"": 2})
    items, inputs = stage.captions_in_scene()
    report.check("b. the first Start by hand put VocalStack Captions in the scene, showing", len(items) == 1 and len(inputs) == 1 and items[0].get("sceneItemEnabled"), "in the scene: %s" % describe(items))
    stage.say(FIRST)
    wait_until(report, "b. a line is heard and the video shows it", stage.caption_shown, 20)
    camera.keep("first-caption")

    # c. Started by hand once: captions now stop and start with the stream.
    stage.stop_stream()
    stage.stop_captions(pressed=True, what="c. the stream stopping ended the captions, with nothing pressed")
    wait_until(report, "the caption is gone from the video", stage.nothing_shown, 20)
    stage.start_stream()
    stage.start_captions({"": 2}, by_hand=False)
    items, inputs = stage.captions_in_scene()
    report.check("c. the captions source is in the scene once, as it was left", len(items) == 1 and len(inputs) == 1, describe(items))
    stage.stop_stream()
    stage.stop_captions(pressed=True, what="c. and they ended with that stream too")


def stream_first_after(report, args, state, out, config):
    saved = saved_settings(config)
    report.check("the install now counts as one where captions were started by hand", saved.get("startedByHand") is True, "startedByHand: %r" % saved.get("startedByHand"))
    report.check("and as one that has had the captions on the video", saved.get("captionsPlaced") is True, "captionsPlaced: %r" % saved.get("captionsPlaced"))
    report.check("the mode is as it was: captions start with OBS", saved.get("followObs") is True, "followObs: %r" % saved.get("followObs"))


def starts_with_stream(stage):
    """An install in use, set to start with OBS, that never had the
    captions on the video: the stream starts the captions, and nothing is
    put into the picture going out."""
    report = stage.report
    stage.make_scene(captions=False)
    stage.start_stream()
    stage.start_captions({"": 1}, by_hand=False)
    stage.say(FIRST)
    heard = [p for p in stage.fake.state()["ingestPublishers"] if p["publishing"]][0]["audioTags"]

    def a_while():
        got = [p for p in stage.fake.state()["ingestPublishers"] if p["publishing"]]
        more = (got[0]["audioTags"] if got else 0) - heard
        return more >= 90, "%d more audio packets reached VocalStack" % more

    wait_until(report, "captions run for a couple of seconds", a_while, 30)
    items, inputs = stage.captions_in_scene()
    report.check("d. captions that started with the stream add no VocalStack Captions source", not items and not inputs, "in the scene: %s; in OBS: %s" % (describe(items), describe(inputs)))
    look = stage.camera.look()
    report.check("d. and the video going out shows no caption", look.shows_nothing(), str(look))
    stage.camera.keep("captions-running")
    stage.stop_stream()
    stage.stop_captions(pressed=True, what="the stream stopping ended the captions, with nothing pressed")


def starts_with_stream_after(report, args, state, out, config):
    saved = saved_settings(config)
    report.check("putting the captions on the video is still to come, at a Start by hand", saved.get("captionsPlaced") is False, "captionsPlaced: %r" % saved.get("captionsPlaced"))


def existing_install(stage):
    report = stage.report
    stage.make_scene(captions=False)
    stage.start_captions({"": 1})
    stage.say(FIRST)
    # Long enough for anything Start does to the scene to have happened.
    heard = [p for p in stage.fake.state()["ingestPublishers"] if p["publishing"]][0]["audioTags"]

    def a_while():
        got = [p for p in stage.fake.state()["ingestPublishers"] if p["publishing"]]
        more = (got[0]["audioTags"] if got else 0) - heard
        return more >= 90, "%d more audio packets reached VocalStack" % more

    wait_until(report, "captions run for a couple of seconds", a_while, 30)
    items, inputs = stage.captions_in_scene()
    report.check("b. on an install already in use, Start adds no VocalStack Captions source", not items and not inputs, "in the scene: %s; in OBS: %s" % (describe(items), describe(inputs)))
    look = stage.camera.look()
    report.check("b. and the video shows no caption", look.shows_nothing(), str(look))
    stage.camera.keep("captions-running")
    stage.stop_captions()


def existing_install_after(report, args, state, out, config):
    saved = saved_settings(config)
    report.check("its settings still count it as an install already in use", saved.get("captionsPlaced") is not False, "captionsPlaced: %r" % saved.get("captionsPlaced"))


def russian(stage):
    report, camera = stage.report, stage.camera
    stage.make_scene(captions=True)
    stage.start_stream()
    stage.start_captions({"": 2})

    # c. Russian is heard: on the video, and not in the closed captions.
    stage.say(RUSSIAN_FIGURES, "ru")
    wait_until(report, "c. Russian is heard and the video shows the caption", stage.caption_shown, 20)
    camera.keep("russian-figures")
    stage.stream_goes_on(60, "the stream goes on for two seconds of it")
    stage.say(RUSSIAN_WORDS, "ru")
    stage.stream_goes_on(90, "and for three more seconds of a second Russian line")
    shown = camera.look()
    report.check("c. the Russian caption is still on the video", shown.shows_caption(), str(shown))
    camera.keep("russian-words")
    screen, pairs = stage.closed_captions()
    marks = "".join(mark for _, mark in screen.marks) if screen else "no stream"
    report.check("c. the stream's closed captions carry nothing of the Russian: no letter, figure or mark", screen is not None and not screen.marks, "%d byte pairs; sent: %r" % (pairs, marks[:80]))

    # d. English is heard: the closed captions carry it again.
    carried = None
    for i, line in enumerate(ENGLISH_AGAIN):
        stage.say(line, "en")
        last = i == len(ENGLISH_AGAIN) - 1
        try:
            wait_until(report, "d. English is heard (line %d) and the closed captions carry it" % (i + 1), stage.in_closed_captions(line), 30 if last else 6, every=0.5)
            carried = i
            break
        except Failure as e:
            if last:
                raise
            report.note("English line %d did not reach the closed captions in 6 s (%s)" % (i + 1, str(e).split("last seen: ")[-1]))
    if carried:
        report.note("the closed captions came back with English line %d, not with the first" % (carried + 1))
    wait_until(report, "d. the video shows the English caption too", stage.caption_shown, 20)
    camera.keep("english-again")
    stage.press_stop()
    wait_until(report, "after Stop, the caption is gone from the video", stage.nothing_shown, 20)
    stage.stop_captions(pressed=True)
    stage.stream_goes_on(45, "the stream goes on after Stop")
    stage.stop_stream()


def russian_after(report, args, state, out, config):
    flv = stream_received(report, state)
    if not flv:
        return
    text, pairs, error = read_608(flv, out)
    english = [normal(line) for line in ENGLISH_AGAIN]
    captions = [normal(line) for line in text.splitlines() if normal(line)]
    strangers = [c for c in captions if not any(c in e or e in c for e in english)]
    report.check("c. start to end, the stream's closed captions hold only the English lines", bool(captions) and not strangers, error or "captions: %s" % (captions or "none"))
    stream_video(report, args, flv, out, "c. the stream's own video shows the captions")


SCENARIOS = [
    {
        "name": "english",
        "title": "captions on the video and in the stream's closed captions, gone after Stop",
        # Signed in, closed captions in English, Start by hand.
        "settings": dict(SIGNED_IN, followObs=False, spokenLanguage="en", streamCaptions=True, streamCaptionDefault="en", streamCaptionLanguages=[{"code": "en"}]),
        "run": in_the_language_spoken,
        "after": english_after,
    },
    {
        "name": "in-russian",
        "title": "OBS in Russian: the same with the plugin's interface in Russian, and OBS quits cleanly with it",
        "language": "ru-RU",
        "settings": dict(SIGNED_IN, followObs=False, spokenLanguage="en", streamCaptions=True, streamCaptionDefault="en", streamCaptionLanguages=[{"code": "en"}]),
        "run": english,
        "after": in_russian_after,
    },
    {
        "name": "new-install",
        "title": "a new install: the first Start puts the captions on the video by itself",
        # As the dock saves them at the first sign-in: nothing chosen yet.
        "settings": dict(SIGNED_IN, captionsPlaced=False, startedByHand=False),
        "run": new_install,
        "after": new_install_after,
    },
    {
        "name": "stream-first",
        "title": "a new install that goes live first: no captions by themselves; Start by hand; then they follow the stream",
        # As the dock saves them at a new install's first sign-in.
        "settings": dict(SIGNED_IN, captionsPlaced=False, startedByHand=False),
        "run": stream_first,
        "after": stream_first_after,
    },
    {
        "name": "starts-with-stream",
        "title": "captions that start with the stream put nothing on the video",
        # In use since before startedByHand was kept (so captions start
        # with OBS), and the captions were never on its video.
        "settings": dict(SIGNED_IN, captionsPlaced=False),
        "run": starts_with_stream,
        "after": starts_with_stream_after,
    },
    {
        "name": "existing-install",
        "title": "an install already in use: Start adds nothing to the scene",
        # A settings file from before captionsPlaced was kept.
        "settings": dict(SIGNED_IN, followObs=False),
        "run": existing_install,
        "after": existing_install_after,
    },
    {
        "name": "russian",
        "title": "Auto detect, closed captions as spoken: nothing of Russian in them, English back in them",
        "settings": dict(SIGNED_IN, followObs=False, spokenLanguage="", autoDetect=True, streamCaptions=True, streamCaptionDefault="", streamCaptionLanguages=[{"code": ""}]),
        "run": russian,
        "after": russian_after,
    },
]


def run_scenario(args, scenario, work, speech, total):
    """One start of OBS for one scenario. Returns its Report."""
    name = scenario["name"]
    out = os.path.join(work, "out", name)
    home = os.path.join(work, "home-" + name)
    for folder in (out, home):
        shutil.rmtree(folder, ignore_errors=True)
        os.makedirs(folder)
    report = Report()
    print("\n== %s: %s" % (name, scenario["title"]), flush=True)
    fake_process = obs_process = None
    ready = None
    config = obs_layout(home)
    try:
        fake_process, ready = start_fake(out, sys.executable)
        fake = FakeClient(ready["api"])
        install_plugin(args, config)
        write_obs_config(config, ready, args.websocket_port, scenario["settings"], scenario.get("language"))
        obs_process = subprocess.Popen(
            obs_command(args, args.websocket_port),
            env=obs_environment(home, ready),
            stdout=open(os.path.join(out, "obs-stdout.txt"), "w"),
            stderr=subprocess.STDOUT,
            cwd=work,
        )
        wait_for_own_home(obs_process, config)
        stage = Stage(args, report, fake, out, speech)
        stage.connect()
        scenario["run"](stage)
        stage.obs.close()
        code = stop_obs(obs_process, report)
        report.check("OBS quit cleanly", code == 0, "exit code %s" % code)
        obs_process = None
        state = fake.state()
        if state["unknown"]:
            report.note("asked of the fake API and not known to it: %s" % ", ".join(sorted(set(state["unknown"]))))
        scenario["after"](report, args, state, out, config)
    except Failure as e:
        report.fail(str(e))
    except (obs_websocket.RequestFailed, TimeoutError) as e:
        report.fail("%s: %s" % (type(e).__name__, e))
    except wsproto.Closed as e:
        report.fail("OBS closed its remote control in the middle of the test (did it crash? see obs-log.txt): %s" % e)
    except Exception as e:  # the test's own fault: said with where
        traceback.print_exc()
        report.fail("the test itself went wrong: %s: %s" % (type(e).__name__, e))
    finally:
        if obs_process:
            if obs_process.poll() is not None:
                report.note("OBS had already exited with code %s" % obs_process.returncode)
            stop_obs(obs_process, report)
        _, crashes = collect_obs_logs(config, out)
        if crashes:
            report.fail("OBS left a crash report", ", ".join(os.path.basename(c) for c in crashes))
        if fake_process:
            try:
                with open(os.path.join(out, "fake-state.json"), "w", encoding="utf-8") as f:
                    json.dump(FakeClient(ready["api"]).state(), f, indent=1)
            except (Failure, OSError):
                pass
            fake_process.terminate()
            fake_process.wait(timeout=10)
    print("   %s: %d passed, %d failed" % (name, report.passed, report.failed), flush=True)
    if report.failed:
        for log in ("obs-log.txt", "fake-vocalstack.log"):
            path = os.path.join(out, log)
            if os.path.exists(path):
                with open(path, encoding="utf-8", errors="replace") as f:
                    tail = f.read().splitlines()[-60:]
                print("\n---- the last lines of %s/%s ----\n%s" % (name, log, "\n".join(tail)), flush=True)
    total["passed"] += report.passed
    total["failed"] += report.failed
    if report.failed or not report.passed:
        total["scenarios"].append(name)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--obs", default="obs", help="the OBS Studio program")
    parser.add_argument("--plugin-binary", help="Linux: the built vocalstack-obs.so")
    parser.add_argument("--plugin-data", help="Linux: the plugin's data folder (locale, logos)")
    parser.add_argument("--plugin-bundle", help="macOS: the built vocalstack-obs.plugin")
    parser.add_argument("--work", help="a folder for OBS's home and the results (default: a new temporary one)")
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--font", default="Helvetica Neue" if sys.platform == "darwin" else "DejaVu Sans", help="the typeface of the captions the test adds")
    parser.add_argument("--websocket-port", type=int, default=44551)
    parser.add_argument("--start-timeout", type=int, default=120, help="seconds OBS has to start in")
    parser.add_argument("only", nargs="*", help="the scenarios to run (all when none is named): %s" % ", ".join(s["name"] for s in SCENARIOS))
    args = parser.parse_args()
    if not args.plugin_bundle and not (args.plugin_binary and args.plugin_data):
        parser.error("give --plugin-bundle, or --plugin-binary and --plugin-data")
    if not shutil.which(args.ffmpeg):
        parser.error("ffmpeg is needed (%s not found)" % args.ffmpeg)
    if not shutil.which(args.obs) and not os.path.exists(args.obs):
        parser.error("OBS Studio is needed (%s not found)" % args.obs)
    unknown = [n for n in args.only if n not in [s["name"] for s in SCENARIOS]]
    if unknown:
        parser.error("no such scenario: %s" % ", ".join(unknown))

    work = os.path.abspath(args.work or tempfile.mkdtemp(prefix="vocalstack-obs-e2e-"))
    os.makedirs(os.path.join(work, "out"), exist_ok=True)
    print("results in %s" % os.path.join(work, "out"), flush=True)
    setup = Report()
    speech = os.path.join(work, "speech.wav")
    try:
        make_speech(args.ffmpeg, speech, setup)
    except Failure as e:
        print("FAIL %s" % e, flush=True)
        sys.exit(1)

    total = {"passed": 0, "failed": 0, "scenarios": []}
    for scenario in SCENARIOS:
        if not args.only or scenario["name"] in args.only:
            run_scenario(args, scenario, work, speech, total)
    print("\n%d passed, %d failed  (results in %s)" % (total["passed"], total["failed"], os.path.join(work, "out")), flush=True)
    if total["scenarios"]:
        print("failed: %s" % ", ".join(total["scenarios"]), flush=True)
    sys.exit(1 if total["scenarios"] or not total["passed"] else 0)


if __name__ == "__main__":
    main()
