"""Reads the closed captions (CEA-608, carried as CEA-708 user data in H.264
SEI messages) out of an FLV file, as text.

Why not ffmpeg: OBS writes a caption's SEI after the frame's slices, and
ffmpeg's H.264 decoder skips those ("Late SEI is not implemented"), so its
subcc output is empty for an OBS stream. Players and streaming services read
them wherever they are in the frame, and so does this. Standard library only.

    python3 cc_reader.py stream.flv
"""

import struct
import sys

# The basic set is ASCII but for these (CEA-608 table 50).
BASIC = {0x2A: "á", 0x5C: "é", 0x5E: "í", 0x5F: "ó", 0x60: "ú", 0x7B: "ç", 0x7C: "÷", 0x7D: "Ñ", 0x7E: "ñ", 0x7F: "█"}
SPECIAL = "®°½¿™¢£♪à èâêîôû"  # 0x11 0x30..0x3F
EXTENDED = {
    0x12: "ÁÉÓÚÜü‘¡*'—©℠•“”ÀÂÇÈÊËëÎÏïÔÙùÛ«»",
    0x13: "ÃãÍÌìÒòÕõ{}\\^_|~ÄäÖöß¥¤│ÅåØø┌┐└┘",
}


def video_tags(flv):
    """Each video tag of an FLV file: (timestamp in ms, its bytes)."""
    if flv[:3] != b"FLV" or len(flv) < 13:
        raise ValueError("not an FLV file")
    at = struct.unpack_from(">I", flv, 5)[0] + 4
    while at + 11 <= len(flv):
        kind = flv[at]
        size = int.from_bytes(flv[at + 1 : at + 4], "big")
        timestamp = int.from_bytes(flv[at + 4 : at + 7], "big") | (flv[at + 7] << 24)
        body = flv[at + 11 : at + 11 + size]
        if len(body) < size:
            return
        if kind == 9:
            yield timestamp, body
        at += 11 + size + 4


def nal_units(tag):
    """The H.264 NAL units of one FLV video tag (AVC, length-prefixed)."""
    if len(tag) < 5 or (tag[0] & 0x0F) != 7 or tag[1] != 1:
        return
    at = 5
    while at + 4 <= len(tag):
        (n,) = struct.unpack_from(">I", tag, at)
        yield tag[at + 4 : at + 4 + n]
        at += 4 + n


def unescape(nal):
    """A NAL unit's payload without its emulation prevention bytes."""
    out = bytearray()
    zeros = 0
    for b in nal:
        if zeros >= 2 and b == 3:
            zeros = 0
            continue
        out.append(b)
        zeros = zeros + 1 if b == 0 else 0
    return bytes(out)


def sei_messages(nal):
    """(payload type, payload) of each message in an SEI NAL unit."""
    data = unescape(nal[1:])
    at = 0
    while at + 2 <= len(data) and data[at] != 0x80:
        kind = 0
        while at < len(data) and data[at] == 0xFF:
            kind += 255
            at += 1
        if at >= len(data):
            return
        kind += data[at]
        at += 1
        size = 0
        while at < len(data) and data[at] == 0xFF:
            size += 255
            at += 1
        if at >= len(data):
            return
        size += data[at]
        at += 1
        yield kind, data[at : at + size]
        at += size


def pairs_in(payload):
    """The CEA-608 field 1 byte pairs in an ATSC A/53 caption SEI payload."""
    # ITU-T T.35: USA, ATSC, "GA94", caption data.
    if payload[:8] != b"\xb5\x00\x31GA94\x03" or len(payload) < 10:
        return
    count = payload[8] & 0x1F
    at = 10
    for _ in range(count):
        if at + 3 > len(payload):
            return
        head, one, two = payload[at : at + 3]
        at += 3
        valid, field = head & 0x04, head & 0x03
        if valid and field == 0:
            yield one & 0x7F, two & 0x7F


def flv_pairs(flv):
    """(timestamp, byte one, byte two) of every field 1 pair in the file's video."""
    for timestamp, tag in video_tags(flv):
        for nal in nal_units(tag):
            if nal and (nal[0] & 0x1F) == 6:
                for kind, payload in sei_messages(nal):
                    if kind == 4:
                        for one, two in pairs_in(payload):
                            yield timestamp, one, two


class Screen:
    """Follows the pairs as a decoder would, far enough to know the words:
    pop-on captions (built off screen, shown at End Of Caption), and roll-up
    and paint-on ones (shown as they come)."""

    def __init__(self):
        self.shown = []  # (timestamp in ms, text) of each caption put on screen
        self.clears = []  # timestamps the screen was cleared at
        # Every letter, digit or mark sent (spaces apart), shown or not: none
        # means the captions carried no words of any kind.
        self.marks = []  # (timestamp in ms, the character)
        self.loading = ""  # the caption being built off screen
        self.direct = ""  # the caption being written straight to the screen
        self.pop_on = True
        self.last_control = None

    def _add(self, text):
        if self.pop_on:
            self.loading += text
        else:
            self.direct += text

    def _back(self):
        if self.pop_on:
            self.loading = self.loading[:-1]
        else:
            self.direct = self.direct[:-1]

    def _flush_direct(self, timestamp):
        text = " ".join(self.direct.split())
        if text:
            self.shown.append((timestamp, text))
        self.direct = ""

    def feed(self, timestamp, one, two):
        if one == 0 and two == 0:
            return
        if one < 0x10:
            return  # XDS and such
        if one >= 0x20:
            self.last_control = None
            for c in (one, two):
                if c >= 0x20:
                    self._add(BASIC.get(c, chr(c)))
                if c > 0x20:
                    self.marks.append((timestamp, BASIC.get(c, chr(c))))
            return
        # A control code is sent twice: the second is not acted on again.
        if self.last_control == (one, two):
            self.last_control = None
            return
        self.last_control = (one, two)
        channel_one = (one & 0x08) == 0
        if not channel_one:
            return
        low = one & 0x07
        if low == 4 and 0x20 <= two <= 0x2F:
            if two == 0x20:  # Resume Caption Loading
                self.pop_on = True
            elif two in (0x25, 0x26, 0x27, 0x29):  # roll-up, or straight to the screen
                self.pop_on = False
            elif two == 0x2C:  # Erase Displayed Memory
                self._flush_direct(timestamp)
                self.clears.append(timestamp)
            elif two == 0x2D:  # Carriage Return
                self._add(" ")
            elif two == 0x2E:  # Erase Non-displayed Memory
                self.loading = ""
            elif two == 0x2F:  # End Of Caption: what was built is shown
                text = " ".join(self.loading.split())
                if text:
                    self.shown.append((timestamp, text))
                self.loading = ""
        elif low == 1 and 0x30 <= two <= 0x3F:
            self._add(SPECIAL[two - 0x30])
            self.marks.append((timestamp, SPECIAL[two - 0x30]))
        elif low in (2, 3) and 0x20 <= two <= 0x3F:
            self._back()  # an extended letter takes the place of the one before it
            self._add(EXTENDED[0x10 | low][two - 0x20])
            self.marks.append((timestamp, EXTENDED[0x10 | low][two - 0x20]))
        elif two >= 0x40:
            self._add(" ")  # a row's address: words on the next row
        elif low == 1 and 0x20 <= two <= 0x2F:
            self._add(" ")  # a change of colour takes a letter's place

    def finish(self, timestamp):
        self._flush_direct(timestamp)


def read_screen(path):
    """The closed captions of the FLV at `path`, followed to its end (it may
    still be being written): (the Screen, how many byte pairs there were)."""
    with open(path, "rb") as f:
        flv = f.read()
    screen = Screen()
    count = 0
    last = 0
    for timestamp, one, two in flv_pairs(flv):
        count += 1
        last = timestamp
        screen.feed(timestamp, one, two)
    screen.finish(last)
    return screen, count


def read_captions(path):
    """What the closed captions of the FLV at `path` showed: (captions as
    (ms, text), how many byte pairs there were)."""
    screen, count = read_screen(path)
    return screen.shown, count


if __name__ == "__main__":
    screen, pairs = read_screen(sys.argv[1])
    print("%d byte pairs, %d letters and marks, %d captions" % (pairs, len(screen.marks), len(screen.shown)))
    for ms, text in screen.shown:
        print("%8.2f s  %s" % (ms / 1000.0, text))
