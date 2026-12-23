"""Pictures of OBS's video, and whether a caption is in them.

The end-to-end test's scene is a plain green backdrop with the VocalStack
Captions source over it: white letters on a navy box, opaque as the test
sets it or see-through as the source has it by default (the backdrop then
shows through as a dark green). A picture therefore holds a caption exactly
when it has letter-white and box-dark pixels, and none when it is the
backdrop's green all over. Standard library only.
"""

import struct
import zlib


class Picture:
    def __init__(self, width, height, rgb):
        self.width = width
        self.height = height
        self.rgb = rgb  # 3 bytes a pixel, rows from the top


def read_ppm(data):
    """A binary PPM (P6, 8 bits a channel)."""
    if data[:2] != b"P6":
        raise ValueError("not a P6 PPM")
    fields = []
    at = 2
    while len(fields) < 3:
        while data[at : at + 1].isspace():
            at += 1
        if data[at : at + 1] == b"#":
            while data[at : at + 1] != b"\n":
                at += 1
            continue
        start = at
        while not data[at : at + 1].isspace():
            at += 1
        fields.append(int(data[start:at]))
    at += 1  # the one whitespace after the maximum
    width, height, top = fields
    if top != 255:
        raise ValueError("PPM with %d levels a channel" % top)
    rgb = data[at : at + width * height * 3]
    if len(rgb) != width * height * 3:
        raise ValueError("PPM cut short")
    return Picture(width, height, rgb)


def read_png(data):
    """A PNG as Qt writes them: 8 bits a channel, not interlaced; grey, RGB,
    palette or RGBA."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    at = 8
    header = palette = None
    packed = b""
    while at < len(data):
        (n,) = struct.unpack_from(">I", data, at)
        kind = data[at + 4 : at + 8]
        chunk = data[at + 8 : at + 8 + n]
        at += 12 + n
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", chunk)
        elif kind == b"PLTE":
            palette = chunk
        elif kind == b"IDAT":
            packed += chunk
        elif kind == b"IEND":
            break
    width, height, depth, colour, _, _, interlace = header
    if depth != 8 or interlace:
        raise ValueError("PNG with %d bits a channel, interlace %d" % (depth, interlace))
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[colour]
    stride = width * channels
    raw = zlib.decompress(packed)
    rows = []
    previous = bytearray(stride)
    at = 0
    for _ in range(height):
        kind = raw[at]
        row = bytearray(raw[at + 1 : at + 1 + stride])
        at += 1 + stride
        if kind == 1:
            for i in range(channels, stride):
                row[i] = (row[i] + row[i - channels]) & 0xFF
        elif kind == 2:
            for i in range(stride):
                row[i] = (row[i] + previous[i]) & 0xFF
        elif kind == 3:
            for i in range(stride):
                left = row[i - channels] if i >= channels else 0
                row[i] = (row[i] + ((left + previous[i]) >> 1)) & 0xFF
        elif kind == 4:
            for i in range(stride):
                a = row[i - channels] if i >= channels else 0
                b = previous[i]
                c = previous[i - channels] if i >= channels else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                row[i] = (row[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 0xFF
        rows.append(row)
        previous = row
    rgb = bytearray()
    for row in rows:
        if colour == 2:
            rgb += row
        elif colour == 6:
            for i in range(0, stride, 4):
                rgb += row[i : i + 3]
        elif colour == 0:
            for v in row:
                rgb += bytes((v, v, v))
        elif colour == 4:
            for i in range(0, stride, 2):
                rgb += bytes((row[i], row[i], row[i]))
        else:
            for v in row:
                rgb += palette[v * 3 : v * 3 + 3]
    return Picture(width, height, bytes(rgb))


def read_picture(data):
    return read_ppm(data) if data[:2] == b"P6" else read_png(data)


def write_png(picture):
    """The picture as PNG bytes (for the frames kept beside a failure)."""

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    stride = picture.width * 3
    raw = b"".join(b"\x00" + picture.rgb[y * stride : (y + 1) * stride] for y in range(picture.height))
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", picture.width, picture.height, 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(raw, 6))
        + chunk(b"IEND", b"")
    )


class Look:
    """What a picture holds: how many pixels are letter-white, box-dark (the
    navy box, opaque or with the backdrop showing through) and
    backdrop-green, and how wide the box is."""

    def __init__(self, picture):
        self.width = picture.width
        self.height = picture.height
        self.pixels = picture.width * picture.height
        self.text = self.box = self.backdrop = 0
        left, right, top, bottom = picture.width, -1, picture.height, -1
        rgb = picture.rgb
        stride = picture.width * 3
        for y in range(picture.height):
            row = rgb[y * stride : (y + 1) * stride]
            x = 0
            for r, g, b in zip(row[0::3], row[1::3], row[2::3]):
                if g > 110 and r < 90 and b < 90:
                    self.backdrop += 1
                elif r >= 200 and g >= 200 and b >= 200:
                    self.text += 1
                elif r < 70 and g <= 100 and b < 120:
                    self.box += 1
                    if x < left:
                        left = x
                    if x > right:
                        right = x
                    if y < top:
                        top = y
                    if y > bottom:
                        bottom = y
                x += 1
        self.box_width = right - left + 1 if right >= 0 else 0
        self.box_height = bottom - top + 1 if bottom >= 0 else 0
        self.box_left, self.box_top = (left, top) if right >= 0 else (0, 0)

    # Pixel counts scale with the picture: said as shares of it.
    def shows_caption(self):
        return self.text >= self.pixels * 0.0005 and self.box >= self.pixels * 0.005

    def shows_nothing(self):
        return self.text <= self.pixels * 0.00005 and self.box <= self.pixels * 0.00005 and self.backdrop >= self.pixels * 0.98

    def __str__(self):
        return "%dx%d: %d letter-white, %d box-dark (box %dx%d at %d,%d), %.1f%% backdrop" % (
            self.width,
            self.height,
            self.text,
            self.box,
            self.box_width,
            self.box_height,
            self.box_left,
            self.box_top,
            100.0 * self.backdrop / max(1, self.pixels),
        )
