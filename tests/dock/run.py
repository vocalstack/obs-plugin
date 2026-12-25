#!/usr/bin/env python3
"""Runs the dock test's scenarios (tests/dock/scenarios.json): for each, a
settings.json as the dock would have saved it, a made-up VocalStack answering
on this computer (tests/e2e/fake_vocalstack.py), and the dock-test program
drawing the dock off screen and checking it. tests/dock/run.sh builds the
program and calls this.

    python3 tests/dock/run.py --binary <dock-test> --fonts <folder of OpenSans-*.ttf> --out <folder> [scenario ...]

After the scenarios in English, those scenarios.json lists under inLanguages
are run again in each of its languages (an OBS locale with a file in
data/translations): the same measurements, with the dock's words in that
language. DOCK_TEST_LANGUAGES names other languages to do so for instead
("ru-RU,ja-JP", "ar-SA:rtl" for one laid out right to left, "all" for every
file there, or "" for none).
"""

import argparse
import json
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
FAKE = os.path.join(ROOT, "tests", "e2e", "fake_vocalstack.py")
KEY = "vs_key_dock_test"


def start_fake(folder, api):
    os.makedirs(folder, exist_ok=True)
    ready_file = os.path.join(folder, "ready.json")
    command = [sys.executable, FAKE, "--no-rtmp", "--key", KEY, "--out", folder, "--ready-file", ready_file]
    if api:
        routes = os.path.join(folder, "routes.json")
        with open(routes, "w", encoding="utf-8") as f:
            json.dump(api, f)
        command += ["--routes", routes]
    process = subprocess.Popen(command, stdout=subprocess.DEVNULL)
    deadline = time.time() + 15
    while not os.path.exists(ready_file):
        if process.poll() is not None or time.time() > deadline:
            process.kill()
            raise RuntimeError("the made-up VocalStack did not start")
        time.sleep(0.05)
    with open(ready_file, encoding="utf-8") as f:
        return process, json.load(f)["api"]


DEJAVU = "/usr/share/fonts/truetype/dejavu"


def linux_fonts(out, fonts):
    """Linux: the only typefaces the dock is drawn with, whatever else this
    computer has: Open Sans, and DejaVu Sans for the few signs it lacks (the
    arrow in "Dashboard"). Returns the fontconfig file that says so."""
    if not os.path.isdir(DEJAVU):
        sys.exit("tests/dock/run.py: no DejaVu fonts in %s (install fonts-dejavu-core)" % DEJAVU)
    path = os.path.join(out, "fonts.conf")
    with open(path, "w", encoding="utf-8") as f:
        f.write(
            '<?xml version="1.0"?>\n<!DOCTYPE fontconfig SYSTEM "fonts.dtd">\n<fontconfig>\n'
            "  <dir>%s</dir>\n  <dir>%s</dir>\n  <cachedir>%s</cachedir>\n</fontconfig>\n" % (fonts, DEJAVU, os.path.join(out, "fontconfig-cache"))
        )
    return path


def languages_to_run(spec):
    """The languages the dock is drawn in besides English: scenarios.json's,
    or those DOCK_TEST_LANGUAGES names. Each: (OBS locale, right to left?)."""
    asked = os.environ.get("DOCK_TEST_LANGUAGES")
    if asked is None:
        return [(entry["locale"], bool(entry.get("rightToLeft"))) for entry in spec.get("languages", [])]
    if asked.strip() == "all":
        folder = os.path.join(ROOT, "data", "translations")
        return [(name[:-5], False) for name in sorted(os.listdir(folder)) if name.endswith(".json")]
    return [(name.strip().split(":")[0], name.strip().endswith(":rtl")) for name in asked.split(",") if name.strip()]


def has_letters(fontconfig, locale):
    """Linux: whether the typefaces the dock is drawn with here have this
    language's letters (Open Sans: Latin, Cyrillic, Greek; DejaVu Sans:
    Arabic, Hebrew and more; neither: Japanese, Chinese, Korean, Thai...)."""
    try:
        found = subprocess.run(["fc-list", ":lang=" + locale.split("-")[0], "family"], env=dict(os.environ, FONTCONFIG_FILE=fontconfig), stdout=subprocess.PIPE, text=True, timeout=30)
    except (OSError, subprocess.TimeoutExpired):
        return True
    return bool(found.stdout.strip())


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--binary", required=True)
    parser.add_argument("--fonts", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--scenarios", default=os.path.join(HERE, "scenarios.json"))
    parser.add_argument("--only-languages", action="store_true", help="skip the scenarios in English: only the languages' runs")
    parser.add_argument("only", nargs="*", help="the scenarios to run (all when none is named)")
    args = parser.parse_args()
    with open(args.scenarios, encoding="utf-8") as f:
        spec = json.load(f)
    names = [s["name"] for s in spec["scenarios"]]
    unknown = [n for n in args.only if n not in names]
    if unknown:
        parser.error("no such scenario: %s (there are: %s)" % (", ".join(unknown), ", ".join(names)))
    out = os.path.abspath(args.out)
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)

    fontconfig = linux_fonts(out, os.path.abspath(args.fonts)) if sys.platform.startswith("linux") else None

    # Each scenario in English, then those of inLanguages in each language.
    runs = [] if args.only_languages else [(scenario, None, False) for scenario in spec["scenarios"]]
    for locale, right_to_left in languages_to_run(spec):
        if fontconfig and not has_letters(fontconfig, locale):
            print("     %s: not drawn here, no typeface with its letters (it is on macOS)" % locale)
            continue
        runs += [(scenario, locale, right_to_left) for scenario in spec["scenarios"] if scenario["name"] in spec.get("inLanguages", [])]

    failed = []
    for scenario, locale, right_to_left in runs:
        name = scenario["name"]
        if args.only and name not in args.only:
            continue
        language = [locale] + (["rtl"] if right_to_left else []) if locale else []
        name = ".".join([name] + language[:1]) + ("-rtl" if right_to_left else "")
        config = os.path.join(out, "config-" + name)
        os.makedirs(config)
        settings = scenario.get("settings")
        if settings is not None:
            with open(os.path.join(config, "settings.json"), "w", encoding="utf-8") as f:
                json.dump(dict(settings, apiKey=KEY) if settings.get("apiKey") else settings, f)
        fake, api = start_fake(os.path.join(out, "fake-" + name), scenario.get("api"))
        env = dict(os.environ)
        env.update(
            QT_QPA_PLATFORM="offscreen",
            DOCK_TEST_CONFIG=config,
            DOCK_TEST_FONTS=args.fonts,
            DOCK_TEST_LOCALE=os.path.join(ROOT, "data", "locale", "en-US.ini"),
            VOCALSTACK_API=api,
            VOCALSTACK_APP=api,
            no_proxy="127.0.0.1,localhost",
            NO_PROXY="127.0.0.1,localhost",
        )
        if fontconfig:
            env["FONTCONFIG_FILE"] = fontconfig
        # Only this computer is reachable: anything else dies at a closed port.
        for proxy in ("http_proxy", "https_proxy", "HTTP_PROXY", "HTTPS_PROXY", "all_proxy", "ALL_PROXY"):
            env[proxy] = "http://127.0.0.1:9"
        try:
            with open(os.path.join(out, name + ".stderr"), "w") as errors:
                done = subprocess.run([args.binary, args.scenarios, scenario["name"], out] + language, env=env, stdout=subprocess.PIPE, stderr=errors, text=True, timeout=180)
            sys.stdout.write(done.stdout)
            code = done.returncode
        except subprocess.TimeoutExpired as e:
            sys.stdout.write((e.stdout or b"").decode("utf-8", "replace") if isinstance(e.stdout, bytes) else (e.stdout or ""))
            print("FAIL scenario %s: not done in 180 s" % name)
            code = 1
        finally:
            fake.terminate()
            fake.wait(timeout=10)
        if code != 0:
            if code not in (0, 1):
                print("FAIL scenario %s: the dock test ended with code %s (see %s)" % (name, code, os.path.join(out, name + ".stderr")))
                with open(os.path.join(out, name + ".stderr"), encoding="utf-8", errors="replace") as f:
                    print("".join(f.readlines()[-15:]))
            failed.append(name)
        sys.stdout.flush()

    print("\npictures and logs in %s" % out)
    if failed:
        print("%d scenario(s) failed: %s" % (len(failed), ", ".join(failed)))
        sys.exit(1)
    print("every scenario passed")


if __name__ == "__main__":
    main()
