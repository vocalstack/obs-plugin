#!/usr/bin/env python3
"""Checks the plugin's translations against its source.

The interface's words are written in English in src/ (tr("…"), counted("…",
"…", n) and the like) and looked up at run time, by that English text, in
data/translations/<OBS locale>.json (src/translator.cpp). The few words OBS
itself asks for (the dock's title, the hotkeys, the sources' properties) are
in data/locale/<OBS locale>.ini, by key, as for any OBS plugin.

english.json, beside this file, lists every English string with a note for
whoever translates it. This check fails when:

  - a string in src/ is not in english.json, or english.json has one that is
    no longer in src/ (add it with a note; or run this with --sync);
  - a class with texts of its own is not in the translator's list of the
    plugin's classes (the translator answers for no one else's);
  - a translation file has a key english.json has not (a string that was
    reworded or removed), is not what the translator reads, or has a
    translation whose placeholders (%1, %n), tags (<b>), marks (↗ ✓ ■ ·) or
    outer spaces differ from the English;
  - a counted string lacks one of the plural forms its language has, or has
    one it has not; a string drawn in capitals is not written so where it
    must be; a source is named otherwise than OBS's own menus name it;
  - a locale file of data/locale has a key en-US.ini has not, or a
    placeholder that differs.

A string with no translation is not a failure: it shows in English.
--missing lists them.

    python3 tests/translations/check.py              the check
    python3 tests/translations/check.py --missing    and what is not translated yet
    python3 tests/translations/check.py --sync       english.json: new strings added (with an empty
                                                     note, to be written), removed ones dropped,
                                                     everywhere
    python3 tests/translations/check.py --list       every string of src/, and where it is
    python3 tests/translations/check.py --latin      sr-CS (Serbian in Latin letters) written from sr-SP,
                                                     fil-PH.ini from tl-PH.ini
    python3 tests/translations/check.py ru-RU        only that language's files
"""

import argparse
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
ENGLISH = os.path.join(HERE, "english.json")
TRANSLATIONS = os.path.join(ROOT, "data", "translations")
LOCALE = os.path.join(ROOT, "data", "locale")

# ---------------------------------------------------------------- the strings in src/

ESCAPES = {"n": "\n", "t": "\t", "r": "\r", "\\": "\\", '"': '"', "'": "'", "0": "\0", "?": "?"}


def unescape(body):
    """A C++ string literal's characters."""
    out = bytearray()
    i = 0
    while i < len(body):
        c = body[i]
        if c != "\\":
            out += c.encode("utf-8")
            i += 1
            continue
        c = body[i + 1]
        if c in ESCAPES:
            out += ESCAPES[c].encode("utf-8")
            i += 2
        elif c == "u":
            out += chr(int(body[i + 2 : i + 6], 16)).encode("utf-8")
            i += 6
        elif c == "U":
            out += chr(int(body[i + 2 : i + 10], 16)).encode("utf-8")
            i += 10
        elif c == "x":
            j = i + 2
            while j < len(body) and body[j] in "0123456789abcdefABCDEF":
                j += 1
            out.append(int(body[i + 2 : j], 16))
            i = j
        else:
            raise ValueError("an escape this check does not know: \\" + c)
    return out.decode("utf-8")


def tokens(src):
    """(kind, value, offset) for each identifier, string literal and other
    sign; comments and character literals are left out."""
    i, n = 0, len(src)
    opening = re.compile(r'(?:u8|u|U|L)?(R?)"')
    while i < n:
        c = src[i]
        if c.isspace():
            i += 1
        elif src.startswith("//", i):
            j = src.find("\n", i)
            i = n if j < 0 else j
        elif src.startswith("/*", i):
            j = src.find("*/", i + 2)
            i = n if j < 0 else j + 2
        elif opening.match(src, i) and (c == '"' or not (i and (src[i - 1].isalnum() or src[i - 1] == "_"))):
            m = opening.match(src, i)
            start, i = i, m.end()
            if m.group(1):
                paren = src.index("(", i)
                closing = ")" + src[i:paren] + '"'
                end = src.index(closing, paren)
                yield ("string", src[paren + 1 : end], start)
                i = end + len(closing)
            else:
                j = i
                while src[j] != '"':
                    j += 2 if src[j] == "\\" else 1
                yield ("string", unescape(src[i:j]), start)
                i = j + 1
        elif c == "'":
            j = i + 1
            while src[j] != "'":
                j += 2 if src[j] == "\\" else 1
            i = j + 1
        elif c.isalpha() or c == "_":
            j = i
            while j < n and (src[j].isalnum() or src[j] == "_"):
                j += 1
            yield ("name", src[i:j], i)
            i = j
        else:
            yield ("sign", c, i)
            i += 1


def literal(toks, k):
    """The string literal at toks[k] (its adjacent pieces joined) and the
    index after it; (None, k) when there is none."""
    if k >= len(toks) or toks[k][0] != "string":
        return None, k
    parts = []
    while k < len(toks) and toks[k][0] == "string":
        parts.append(toks[k][1])
        k += 1
    return "".join(parts), k


def arguments(toks, k):
    """How many arguments the call whose first argument starts at toks[k] has."""
    depth, count = 0, 1
    while k < len(toks):
        kind, value, _ = toks[k]
        if kind == "sign":
            if value in "([{":
                depth += 1
            elif value in ")]}":
                if depth == 0:
                    return count
                depth -= 1
            elif value == "," and depth == 0:
                count += 1
        k += 1
    return count


def source_strings(root=ROOT):
    """Every translatable string of src/: text -> {"where": [file:line],
    "counted": whether it takes a number, "one": its English for one}.
    Also the calls whose text is not written there (a variable): each needs
    its strings marked elsewhere with QT_TR_NOOP or QT_TRANSLATE_NOOP."""
    found, problems = {}, []
    folder = os.path.join(root, "src")
    for name in sorted(os.listdir(folder)):
        if not name.endswith((".cpp", ".hpp", ".h", ".mm")):
            continue
        with open(os.path.join(folder, name), encoding="utf-8") as f:
            src = f.read()
        toks = list(tokens(src))

        def at(offset):
            return "src/%s:%d" % (name, src.count("\n", 0, offset) + 1)

        def add(text, offset, counted=False, one=None):
            entry = found.setdefault(text, {"where": [], "counted": False, "one": None})
            entry["where"].append(at(offset))
            entry["counted"] = entry["counted"] or counted
            if one is not None:
                if entry["one"] not in (None, one):
                    problems.append('%s: "%s" is counted with two English forms for one: "%s" and "%s"' % (at(offset), text, entry["one"], one))
                entry["one"] = one

        for k, (kind, value, offset) in enumerate(toks):
            if kind != "name" or k + 1 >= len(toks) or toks[k + 1][1] != "(":
                continue
            if value in ("tr", "QT_TR_NOOP"):
                text, after = literal(toks, k + 2)
                if text is not None and value == "tr" and after < len(toks) and toks[after][1] == ",":
                    # Which of two meanings: a string of its own.
                    which, _ = literal(toks, after + 1)
                    if which:
                        text += "|" + which
                if text is not None:
                    add(text, offset, counted=arguments(toks, k + 2) >= 3)
            elif value in ("translate", "QT_TRANSLATE_NOOP"):
                context, after = literal(toks, k + 2)
                if context is None or toks[after][1] != ",":
                    continue
                text, _ = literal(toks, after + 1)
                if text is not None:
                    add(text, offset, counted=arguments(toks, k + 2) >= 4)
            elif value == "counted":
                one, after = literal(toks, k + 2)
                if one is None or toks[after][1] != ",":
                    continue
                many, _ = literal(toks, after + 1)
                if many is None:
                    problems.append("%s: counted() takes its two texts written out" % at(offset))
                    continue
                add(many, offset, counted=True, one=one)
    for text, entry in found.items():
        has = "%n" in text or "%Ln" in text
        if entry["counted"] and not has:
            problems.append('%s: "%s" takes a number but has no %%n for it' % (entry["where"][0], text))
        if has and not entry["counted"]:
            problems.append('%s: "%s" has %%n but is given no number' % (entry["where"][0], text))
    return found, problems


def contexts(root=ROOT):
    """The names the plugin's texts are asked for by: its classes with a
    tr() of their own (Q_OBJECT, by their full name, or
    Q_DECLARE_TR_FUNCTIONS) and what translate() is given. And the calls
    that go by a name of Qt's, which other plugins' texts have too."""
    names, problems = {}, []
    folder = os.path.join(root, "src")
    for name in sorted(os.listdir(folder)):
        if not name.endswith((".cpp", ".hpp", ".h", ".mm")):
            continue
        with open(os.path.join(folder, name), encoding="utf-8") as f:
            src = f.read()
        toks = list(tokens(src))
        scopes, opening = [], None
        for k, (kind, value, offset) in enumerate(toks):
            where = "src/%s:%d" % (name, src.count("\n", 0, offset) + 1)
            following = toks[k + 1][1] if k + 1 < len(toks) else ""
            if kind == "name" and value in ("namespace", "class", "struct") and toks[k + 1][0] == "name":
                opening = following
            elif kind == "sign" and value in ";)":
                opening = None
            elif kind == "sign" and value == "{":
                scopes.append(opening)
                opening = None
            elif kind == "sign" and value == "}" and scopes:
                scopes.pop()
            elif kind == "name" and value == "Q_OBJECT":
                names.setdefault("::".join(s for s in scopes if s), where)
            elif kind == "name" and value == "Q_DECLARE_TR_FUNCTIONS" and following == "(":
                names.setdefault(toks[k + 2][1], where)
            elif kind == "name" and value in ("translate", "QT_TRANSLATE_NOOP") and following == "(":
                context, _ = literal(toks, k + 2)
                if context is not None:
                    names.setdefault(context, where)
        for call in re.finditer(r"\bQ[A-Z]\w*::tr\(", src):
            problems.append("src/%s:%d: %s goes by a name of Qt's: use the tr() of a class of the plugin's" % (name, src.count("\n", 0, call.start()) + 1, call.group(0)[:-1]))
    with open(os.path.join(folder, "translator.cpp"), encoding="utf-8") as f:
        listed = re.search(r"OURS\[\] = \{(.*?)\};", f.read(), re.S)
    ours = set(re.findall(r'"([^"]+)"', listed.group(1))) if listed else set()
    for context, where in sorted(names.items()):
        if context not in ours:
            problems.append("%s: %s is not in the list OURS of src/translator.cpp, so its texts would stay English" % (where, context))
    for context in sorted(ours - set(names)):
        problems.append("src/translator.cpp: OURS names %s, which src/ has not" % context)
    return problems


# ---------------------------------------------------------------- plural forms

# The plural forms each language has for whole numbers, as src/plural.hpp
# picks them (Unicode CLDR's names). A language not listed has one and other.
FORMS = {
    "ar": ["zero", "one", "two", "few", "many", "other"],
    "cy": ["zero", "one", "two", "few", "many", "other"],
    "be": ["one", "few", "many"],
    "ru": ["one", "few", "many"],
    "uk": ["one", "few", "many"],
    "pl": ["one", "few", "many"],
    "bs": ["one", "few", "other"],
    "hr": ["one", "few", "other"],
    "sr": ["one", "few", "other"],
    "cs": ["one", "few", "other"],
    "sk": ["one", "few", "other"],
    "lt": ["one", "few", "other"],
    "ro": ["one", "few", "other"],
    "sl": ["one", "two", "few", "other"],
    "he": ["one", "two", "other"],
    "lv": ["zero", "one", "other"],
    "id": ["other"],
    "ja": ["other"],
    "ko": ["other"],
    "ms": ["other"],
    "th": ["other"],
    "vi": ["other"],
    "zh": ["other"],
}


def forms_of(locale):
    return FORMS.get(locale.split("-")[0], ["one", "other"])


# Languages whose form "one" is also that of other numbers (21 in Russian, 0
# in French): there it keeps its %n. Elsewhere the form for one, as English's
# "1 hour", may spell the number out. The same for Arabic's, Welsh's and
# Hebrew's forms for none and for two.
ONE_AND_MORE = {"ru", "uk", "be", "bs", "hr", "sr", "sl", "lt", "lv", "mk", "is", "tl", "fil", "fr", "hy", "hi", "bn", "fa", "kn", "si", "pt-BR"}
JUST_THAT_NUMBER = {("zero", "ar"), ("two", "ar"), ("zero", "cy"), ("two", "cy"), ("two", "he")}


def may_spell_out(form, locale):
    language = locale.split("-")[0]
    if form == "one":
        return language not in ONE_AND_MORE and locale not in ONE_AND_MORE
    return (form, language) in JUST_THAT_NUMBER


# A locale OBS offers that reads another's file (src/translator.cpp): the
# same language under two names. Its data/locale file is a copy.
ALIASES = {"fil-PH": "tl-PH"}

# Serbian is written in both alphabets, letter for letter: sr-CS (Latin) is
# sr-SP (Cyrillic) spelt in Latin letters, kept so by this check (--latin
# writes it).
SERBIAN = {"а": "a", "б": "b", "в": "v", "г": "g", "д": "d", "ђ": "đ", "е": "e", "ж": "ž", "з": "z", "и": "i", "ј": "j", "к": "k", "л": "l", "љ": "lj", "м": "m", "н": "n", "њ": "nj", "о": "o", "п": "p", "р": "r", "с": "s", "т": "t", "ћ": "ć", "у": "u", "ф": "f", "х": "h", "ц": "c", "ч": "č", "џ": "dž", "ш": "š"}


def serbian_latin(text):
    out = []
    for i, c in enumerate(text):
        low = c.lower()
        if low not in SERBIAN:
            out.append(c)
            continue
        latin = SERBIAN[low]
        if c != low:
            # Љ is Lj in a word, LJ in one written in capitals.
            beside = text[i + 1 : i + 2] or text[max(0, i - 1) : i]
            latin = latin.upper() if len(latin) == 1 or (beside.isalpha() and beside == beside.upper() and beside != beside.lower()) else latin.capitalize()
        out.append(latin)
    return "".join(out)


def in_latin(value):
    if isinstance(value, dict):
        return {form: serbian_latin(text) for form, text in value.items()}
    return serbian_latin(value)


# ---------------------------------------------------------------- what a translation must keep

PLACEHOLDER = re.compile(r"%L?n|%\d")
TAG = re.compile(r"</?[a-zA-Z][^>]*>")
MARKS = "↗↙✓■·‹▸↓↑↕→⌘ⓘ#"
# A sign a string opens with, then its spaces ("✓  On video", "+ Add").
LEAD = re.compile(r"^(?:[✓–‹↓↑↕+]\s+)")


def marks(text, mark):
    """How many of `mark` the text has. The middle dot between two letters is
    a letter's own (Catalan's l·l), not the sign that parts two things."""
    if mark == "·":
        return len(re.findall(r"(?<![^\W\d_])·|·(?![^\W\d_])", text))
    return text.count(mark)


def kept(english, translated, spelled_out=False):
    """What `translated` does not keep of `english` (a list of words; empty:
    all is kept). `spelled_out`: a plural form that says its one number in
    words, and so has no %n."""
    wrong = []
    wanted = [p for p in PLACEHOLDER.findall(english) if not (spelled_out and p in ("%n", "%Ln"))]
    if sorted(wanted) != sorted(PLACEHOLDER.findall(translated)):
        wrong.append("placeholders %s, not %s" % (" ".join(sorted(PLACEHOLDER.findall(translated))) or "none", " ".join(sorted(wanted)) or "none"))
    if sorted(TAG.findall(english)) != sorted(TAG.findall(translated)):
        wrong.append("tags %s, not %s" % (" ".join(sorted(TAG.findall(translated))) or "none", " ".join(sorted(TAG.findall(english))) or "none"))
    for mark in MARKS:
        if marks(english, mark) != marks(translated, mark):
            wrong.append("%d of %s, not %d" % (marks(translated, mark), mark, marks(english, mark)))
    if ("…" in english) != ("…" in translated):
        wrong.append("an … too many" if "…" in translated else "no …")
    lead = LEAD.match(english)
    if lead and not translated.startswith(lead.group(0)):
        wrong.append('does not open with "%s"' % lead.group(0))
    for side, strip in (("opens", str.lstrip), ("ends", str.rstrip)):
        if len(english) - len(strip(english)) != len(translated) - len(strip(translated)):
            wrong.append("%s with other spaces" % side)
    if "\n" in translated and "\n" not in english:
        wrong.append("a line break")
    return wrong


def in_capitals(text):
    bare = PLACEHOLDER.sub("", text)
    return bare == bare.upper()


# What is wrong with the capitals of a string the interface draws in capitals
# (None: nothing). Where the English is itself written in capitals, so is
# the translation. And three languages write every such string in capitals,
# because Qt's own upper-casing gets theirs wrong: Turkish and Azerbaijani i
# becomes I, not İ, and Greek keeps accents its capitals do not take.
def capitals_wrong(locale, english, text):
    language = locale.split("-")[0]
    if language in ("tr", "az") and not in_capitals(text):
        return "is drawn in capitals: write it in capitals (İ for i, I for ı), which Qt's own upper-casing gets wrong"
    if language == "el" and (not in_capitals(text) or any(c in "ΆΈΉΊΌΎΏ" for c in text)):
        return "is drawn in capitals: write it in capitals without accents, which Qt's own upper-casing keeps"
    if in_capitals(english) and any(c.isalpha() for c in english) and not in_capitals(text):
        return "is written in capitals in English: write it in capitals"
    return None


# ---------------------------------------------------------------- files


def read_json(path, problems):
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f, object_pairs_hook=lambda pairs: check_pairs(pairs, path, problems))
    except (OSError, ValueError) as e:
        problems.append("%s: %s" % (os.path.relpath(path, ROOT), e))
        return None


def check_pairs(pairs, path, problems):
    seen = {}
    for key, value in pairs:
        if key in seen:
            problems.append('%s: "%s" is there twice' % (os.path.relpath(path, ROOT), key))
        seen[key] = value
    return seen


def write_json(path, value):
    with open(path, "w", encoding="utf-8") as f:
        json.dump(value, f, ensure_ascii=False, indent="\t")
        f.write("\n")


INI_LINE = re.compile(r'^([A-Za-z0-9_.]+)="(.*)"$')


def read_ini(path, problems):
    """An OBS locale file: Key="words", one to a line."""
    entries = {}
    try:
        with open(path, encoding="utf-8") as f:
            lines = f.read().split("\n")
    except (OSError, ValueError) as e:
        problems.append("%s: %s" % (os.path.relpath(path, ROOT), e))
        return entries
    for number, line in enumerate(lines, 1):
        if not line.strip() or line.startswith("#"):
            continue
        m = INI_LINE.match(line)
        if not m:
            problems.append('%s:%d: not Key="words"' % (os.path.relpath(path, ROOT), number))
            continue
        if m.group(1) in entries:
            problems.append("%s:%d: %s is there twice" % (os.path.relpath(path, ROOT), number, m.group(1)))
        if re.search(r'(?<!\\)"', m.group(2)):
            problems.append('%s:%d: a " inside the words is written \\"' % (os.path.relpath(path, ROOT), number))
        entries[m.group(1)] = m.group(2)
    return entries


def locales_in(folder, ending):
    if not os.path.isdir(folder):
        return []
    return sorted(name[: -len(ending)] for name in os.listdir(folder) if name.endswith(ending))


# ---------------------------------------------------------------- the check


def check(show_missing=False, only=()):
    problems, notes = [], []
    found, source_problems = source_strings()
    problems += source_problems + contexts()
    english = read_json(ENGLISH, problems) or {}
    strings = english.get("strings", {})
    languages = english.get("languages", [])
    module_notes = english.get("module", {})

    # 1. english.json and src/ list the same strings.
    for text, entry in found.items():
        if text not in strings:
            problems.append('%s: "%s" is not in tests/translations/english.json (add it with a note for translators, or run check.py --sync)' % (entry["where"][0], text))
    for text, entry in strings.items():
        if text not in found:
            problems.append('tests/translations/english.json: "%s" is no longer in src/ (remove it, or run check.py --sync)' % text)
            continue
        if not str(entry.get("note", "")).strip():
            problems.append('tests/translations/english.json: "%s" has no note for translators' % text)
        if entry.get("one") != found[text]["one"]:
            problems.append('tests/translations/english.json: "%s" has one: %s, and src/ says %s' % (text, json.dumps(entry.get("one"), ensure_ascii=False), json.dumps(found[text]["one"], ensure_ascii=False)))
        unknown = set(entry) - {"note", "one", "capitals", "same"}
        if unknown:
            problems.append('tests/translations/english.json: "%s" has %s, which this check does not know' % (text, ", ".join(sorted(unknown))))
    for name in languages:
        if name in strings:
            problems.append('tests/translations/english.json: "%s" is both a string and a language' % name)

    # 2. Each language's file.
    base = read_ini(os.path.join(LOCALE, "en-US.ini"), problems)
    known = set(strings) | set(languages)
    for locale in locales_in(TRANSLATIONS, ".json"):
        if only and locale not in only:
            continue
        path = os.path.join(TRANSLATIONS, locale + ".json")
        where = "data/translations/%s.json" % locale
        table = read_json(path, problems)
        if table is None:
            continue
        module = read_ini(os.path.join(LOCALE, locale + ".ini"), []) if os.path.exists(os.path.join(LOCALE, locale + ".ini")) else {}
        if locale == "sr-CS" and os.path.exists(os.path.join(TRANSLATIONS, "sr-SP.json")):
            cyrillic = read_json(os.path.join(TRANSLATIONS, "sr-SP.json"), []) or {}
            if table != {text: in_latin(value) for text, value in cyrillic.items()}:
                problems.append("%s is not sr-SP.json in Latin letters (check.py --latin writes it)" % where)
        if not isinstance(table, dict):
            problems.append("%s: not a table of English text to translation" % where)
            continue
        wanted = forms_of(locale)
        for text, value in table.items():
            if text not in known:
                problems.append('%s: "%s" is not a string of the interface (reworded or removed?)' % (where, text))
                continue
            entry = strings.get(text, {})
            counted = text in found and found[text]["counted"]
            if isinstance(value, dict):
                if not counted:
                    problems.append('%s: "%s" has plural forms but counts nothing' % (where, text))
                    continue
                if sorted(value) != sorted(wanted):
                    problems.append('%s: "%s" has the forms %s; %s has %s' % (where, text, ", ".join(value), locale, ", ".join(wanted)))
                values = list(value.items())
            elif isinstance(value, str):
                if counted and len(wanted) > 1:
                    problems.append('%s: "%s" is counted: it takes the forms %s' % (where, text, ", ".join(wanted)))
                values = [(None, value)]
            else:
                problems.append('%s: "%s" is neither text nor plural forms' % (where, text))
                continue
            for form, translated in values:
                label = '%s: "%s"%s' % (where, text, " (%s)" % form if form else "")
                if not isinstance(translated, str) or not translated.strip():
                    problems.append("%s is empty" % label)
                    continue
                # A form for one number alone may spell it out, as English's "1 hour" does.
                spelled_out = bool(form) and may_spell_out(form, locale) and "%n" not in translated and "%Ln" not in translated
                for wrong in kept(text, translated, spelled_out):
                    problems.append("%s: %s" % (label, wrong))
                if entry.get("same") and translated != text:
                    problems.append("%s is to stay as written" % label)
                if entry.get("capitals") and capitals_wrong(locale, text, translated):
                    problems.append("%s %s" % (label, capitals_wrong(locale, text, translated)))
                # A source is called in the dock's words what OBS's own menus call it.
                for key in ("VocalStack.CaptionsSource", "VocalStack.LinkSource"):
                    if base.get(key) and base[key] in text and module.get(key) and module[key] not in translated:
                        problems.append('%s names the source "%s", which data/locale/%s.ini calls "%s"' % (label, base[key], locale, module[key]))
        missing = [text for text in strings if text not in table]
        missing_names = [name for name in languages if name not in table]
        if missing or missing_names:
            notes.append("%s: %d strings and %d language names not translated (shown in English)" % (where, len(missing), len(missing_names)))
            if show_missing:
                notes += ['    "%s"' % text for text in missing + missing_names]

    # 3. OBS's own locale files.
    for key in base:
        if key not in module_notes:
            problems.append("tests/translations/english.json: no note for %s (data/locale/en-US.ini)" % key)
    for key in module_notes:
        if key not in base:
            problems.append("tests/translations/english.json: a note for %s, which data/locale/en-US.ini has not" % key)
    for locale in locales_in(LOCALE, ".ini"):
        if locale == "en-US" or (only and locale not in only):
            continue
        where = "data/locale/%s.ini" % locale
        entries = read_ini(os.path.join(LOCALE, locale + ".ini"), problems)
        for key, value in entries.items():
            if key not in base:
                problems.append("%s: %s is not a key of en-US.ini" % (where, key))
                continue
            english_value = base[key]
            wrong = kept(english_value, value)
            if english_value.count("\\n") != value.count("\\n"):
                wrong.append("other line breaks")
            for w in wrong:
                problems.append("%s: %s: %s" % (where, key, w))
        absent = [key for key in base if key not in entries]
        if absent and not locale.startswith("en-"):
            notes.append("%s: %d keys not translated (shown in English)" % (where, len(absent)))
            if show_missing:
                notes += ["    " + key for key in absent]
    with_json = set(locales_in(TRANSLATIONS, ".json"))
    with_ini = set(locales_in(LOCALE, ".ini")) - {"en-US", "en-GB"}
    for locale in sorted(with_json - with_ini):
        if not only or locale in only:
            problems.append("data/locale/%s.ini is missing: OBS would name the dock and its hotkeys in English" % locale)
    for locale in sorted(with_ini - with_json - set(ALIASES)):
        if not only or locale in only:
            problems.append("data/translations/%s.json is missing: the dock itself would be in English" % locale)
    for locale, reads in ALIASES.items():
        ours, theirs = os.path.join(LOCALE, locale + ".ini"), os.path.join(LOCALE, reads + ".ini")
        if os.path.exists(theirs) and not only:
            if not os.path.exists(ours) or open(ours, encoding="utf-8").read() != open(theirs, encoding="utf-8").read():
                problems.append("data/locale/%s.ini is to be a copy of %s.ini: the same language under OBS's other name (check.py --latin writes it)" % (locale, reads))
    latin, cyrillic = os.path.join(LOCALE, "sr-CS.ini"), os.path.join(LOCALE, "sr-SP.ini")
    if os.path.exists(cyrillic) and not only:
        if not os.path.exists(latin) or open(latin, encoding="utf-8").read() != serbian_latin(open(cyrillic, encoding="utf-8").read()):
            problems.append("data/locale/sr-CS.ini is not sr-SP.ini in Latin letters (check.py --latin writes it)")

    for line in notes:
        print(line)
    for line in problems:
        print("FAIL " + line)
    print("translations: %d strings in src/, %d language names, %d languages; %s" % (len(found), len(languages), len(with_json), "%d problem(s)" % len(problems) if problems else "all in order"))
    return 1 if problems else 0


def write_copies():
    """The files that are another's under a different name or alphabet:
    Serbian in Latin letters from Serbian in Cyrillic, and Filipino's locale
    file from Tagalog's."""
    cyrillic = os.path.join(TRANSLATIONS, "sr-SP.json")
    if os.path.exists(cyrillic):
        table = read_json(cyrillic, [])
        write_json(os.path.join(TRANSLATIONS, "sr-CS.json"), {text: in_latin(value) for text, value in table.items()})
        print("data/translations/sr-CS.json written from sr-SP.json")
    cyrillic = os.path.join(LOCALE, "sr-SP.ini")
    if os.path.exists(cyrillic):
        with open(cyrillic, encoding="utf-8") as f, open(os.path.join(LOCALE, "sr-CS.ini"), "w", encoding="utf-8") as out:
            out.write(serbian_latin(f.read()))
        print("data/locale/sr-CS.ini written from sr-SP.ini")
    for locale, reads in ALIASES.items():
        source = os.path.join(LOCALE, reads + ".ini")
        if os.path.exists(source):
            with open(source, encoding="utf-8") as f, open(os.path.join(LOCALE, locale + ".ini"), "w", encoding="utf-8") as out:
                out.write(f.read())
            print("data/locale/%s.ini written from %s.ini" % (locale, reads))
    return 0


def sync():
    """english.json follows src/: new strings are added with an empty note,
    strings no longer there are dropped from it and from every language."""
    found, problems = source_strings()
    for line in problems:
        print("FAIL " + line)
    english = read_json(ENGLISH, problems) or {"strings": {}, "languages": [], "module": {}}
    strings = english.setdefault("strings", {})
    added = [text for text in found if text not in strings]
    dropped = [text for text in strings if text not in found]
    ordered = {}
    for text, entry in found.items():
        kept_entry = dict(strings.get(text, {"note": ""}))
        kept_entry.pop("one", None)
        if entry["one"] is not None:
            kept_entry["one"] = entry["one"]
        ordered[text] = kept_entry
    english["strings"] = ordered
    write_json(ENGLISH, english)
    known = set(ordered) | set(english.get("languages", []))
    for locale in locales_in(TRANSLATIONS, ".json"):
        path = os.path.join(TRANSLATIONS, locale + ".json")
        table = read_json(path, problems)
        if isinstance(table, dict) and any(text not in known for text in table):
            write_json(path, {text: value for text, value in table.items() if text in known})
    for text in added:
        print('added, to be given a note: "%s" (%s)' % (text, found[text]["where"][0]))
    for text in dropped:
        print('dropped: "%s"' % text)
    print("english.json: %d strings (%d added, %d dropped)" % (len(ordered), len(added), len(dropped)))
    return 1 if problems else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--missing", action="store_true", help="list what each language has not translated")
    parser.add_argument("--sync", action="store_true", help="make english.json follow src/")
    parser.add_argument("--list", action="store_true", help="print every string of src/ and where it is")
    parser.add_argument("--latin", action="store_true", help="write the files that are another's in other letters or under another name (sr-CS from sr-SP, fil-PH.ini from tl-PH.ini)")
    parser.add_argument("locales", nargs="*", help="only these languages' files (all when none is named)")
    args = parser.parse_args()
    if args.latin:
        return write_copies()
    if args.list:
        found, problems = source_strings()
        json.dump(found, sys.stdout, ensure_ascii=False, indent=1)
        print()
        return 1 if problems else 0
    if args.sync:
        return sync()
    return check(show_missing=args.missing, only=args.locales)


if __name__ == "__main__":
    sys.exit(main())
