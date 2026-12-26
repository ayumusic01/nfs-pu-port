#!/usr/bin/env python3
"""Extend EA FNTF (*.ffn) fonts with Chinese glyphs.

FNTF layout (verified against ReNFS / nfsse-enhanced):
  u32 file_size (at 0x04), u16 101, u16 glyph_count, u16 +0xc, u16 +0xe,
  u8 b10[4] (b10[2]+b10[3] = line height),
  u32 char_table_off (0x14), u32 0 (0x18), u32 bitmap_off (0x1c)
  glyph record (11 bytes): u16 code, u8 w, u8 h, u16 x, u16 y, u8 adv, i8 xo, i8 yo
  bitmap: u8 0x7a, u24 0, u16 width, u16 height, u32 0, u32 0,
          rows of (4*width+7)//8 bytes, high nibble = even x
"""
import os, struct, sys
try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    # Allow a local vendored Pillow next to the workspace (for macOS systems
    # without a global Python Pillow install).
    here = os.path.dirname(os.path.abspath(__file__))
    for _ in range(4):
        here = os.path.dirname(here)
        cand = os.path.join(here, "pylibs")
        if os.path.isdir(cand):
            sys.path.insert(0, cand)
            break
    from PIL import Image, ImageDraw, ImageFont

TTC = os.environ.get("NFS_ZH_FONT", "/System/Library/Fonts/Hiragino Sans GB.ttc")
FONT_INDEX = 0


class FNTF:
    def __init__(self, path):
        self.path = path
        b = open(path, "rb").read()
        self.b = b
        assert b[:4] == b"FNTF", path
        self.count = struct.unpack_from("<H", b, 0xA)[0]
        self.h8, self.hA = struct.unpack_from("<HH", b, 0xC)
        self.b10 = list(b[0x10:0x14])
        self.line = self.b10[2] + self.b10[3]
        ct = struct.unpack_from("<I", b, 0x14)[0]
        bm = struct.unpack_from("<I", b, 0x1C)[0]
        self.ct, self.bm = ct, bm
        self.pad = b[ct + 11 * self.count:bm]
        assert b[bm] == 0x7A
        self.bw, self.bh = struct.unpack_from("<HH", b, bm + 4)
        self.row = (4 * self.bw + 7) // 8
        pix = bm + 16
        self.atlas = [[0] * self.bw for _ in range(self.bh)]
        for y in range(self.bh):
            for x in range(self.bw):
                v = b[pix + y * self.row + x // 2]
                self.atlas[y][x] = (v >> 4) if x % 2 == 0 else (v & 15)
        self.glyphs = []
        for i in range(self.count):
            self.glyphs.append(struct.unpack_from("<HBBHHBbb", b, ct + 11 * i))
        self.by_code = {g[0]: g for g in self.glyphs}

    def add_glyphs(self, mapping, px_size=None, scale=1.15):
        """Add glyphs: mapping is {code: character}, e.g. {0x81: '快'}."""
        if px_size is None:
            # Match the cap height / advance of the original Latin glyphs rather
            # than the font's line height (line height is ~1.6x cap height,
            # which made CJK overflow the UI button boxes).
            caps = sorted(g[2] for g in self.glyphs if 0x41 <= g[0] <= 0x5a and g[2] > 0)
            cap_h = caps[len(caps) // 2] if caps else max(7, int(self.line * 0.6))
            px_size = max(8, int(round(cap_h * scale)))
        font = ImageFont.truetype(TTC, px_size, index=FONT_INDEX)
        new = []
        for code, ch in sorted(mapping.items()):
            canvas = Image.new("L", (px_size * 2 + 8, px_size * 2 + 8), 0)
            d = ImageDraw.Draw(canvas)
            d.text((4, 2), ch, font=font, fill=255)
            box = canvas.getbbox()
            if not box:
                continue
            im = canvas.crop(box)
            new.append((code, im, px_size + 1))
        if not new:
            return 0
        # Keep the original atlas width: the engine may assume it (some fonts
        # are 128px wide, not 256px). Only extend vertically.
        W = self.bw
        x = 0
        y = self.bh
        row_h = 0
        records = []
        placed = []
        for code, im, adv in new:
            w, h = im.size
            if x + w > W:
                x = 0
                y += row_h + 1
                row_h = 0
            records.append((code, w, h, x, y, adv, 0, 1))
            placed.append((x, y, im))
            x += w + 1
            row_h = max(row_h, h)
        H = y + max((r[2] for r in records), default=0) + 1
        atlas = [[0] * W for _ in range(H)]
        for yy in range(self.bh):
            atlas[yy][:self.bw] = self.atlas[yy]
        for (gx, gy, im), (code, w, h, _, _, _, _, _) in zip(placed, records):
            px = im.load()
            for yy in range(h):
                for xx in range(w):
                    atlas[gy + yy][gx + xx] = min(15, (px[xx, yy] + 8) // 17)
        self.atlas = atlas
        self.bw, self.bh = W, H
        new_codes = {r[0] for r in records}
        self.glyphs = [g for g in self.glyphs if g[0] not in new_codes] + records
        self.glyphs.sort(key=lambda g: g[0])
        self.by_code.update({r[0]: r for r in records})
        return len(records)

    def save(self, path):
        count = len(self.glyphs)
        ct = 32
        bm = ct + 11 * count + len(self.pad)
        row = (4 * self.bw + 7) // 8
        pix = bytearray(row * self.bh)
        for y in range(self.bh):
            rowbuf = self.atlas[y]
            for x in range(self.bw):
                v = rowbuf[x] & 15
                if x % 2 == 0:
                    pix[y * row + x // 2] |= v << 4
                else:
                    pix[y * row + x // 2] |= v
        hdr = struct.pack("<4sIHHHHBBBBIII", b"FNTF", 0, 101, count,
                          self.h8, self.hA,
                          self.b10[0], self.b10[1], self.b10[2], self.b10[3],
                          ct, 0, bm)
        assert len(hdr) == 32, len(hdr)
        bmp = struct.pack("<B3sHHII", 0x7A, b"\0\0\0", self.bw, self.bh, 0, 0)
        body = bytearray()
        for g in self.glyphs:
            body += struct.pack("<HBBHHBbb", *g)
        out = bytearray(hdr + body + self.pad + bmp + pix)
        struct.pack_into("<I", out, 4, len(out))
        open(path, "wb").write(out)
        return len(out)


def patch_loc(path, replacements, lang=0):
    """replacements: dict string_index -> bytes (latin1). Returns full new file bytes."""
    orig = open(path, "rb").read()
    offs = list(struct.unpack_from("<7I", orig, 16))
    # parse every language block
    blocks = []
    for i, off in enumerate(offs):
        size, unk, count = struct.unpack_from("<III", orig, off + 4)
        so = struct.unpack_from("<" + "I" * count, orig, off + 16)
        strings = []
        for j in range(count):
            start = off + so[j]
            end = off + so[j + 1] if j + 1 < count else off + size - 6
            strings.append(orig[start:end].split(b"\0")[0])
        if i == lang:
            for idx, v in replacements.items():
                strings[idx] = v
        blocks.append((unk, strings))
    # rebuild blocks sequentially
    head = bytearray(orig[:offs[0]])
    new_offs = []
    out = bytearray(head)
    for unk, strings in blocks:
        off = len(out)
        new_offs.append(off)
        count = len(strings)
        pos = 16 + 4 * count
        new_so = bytearray()
        data = bytearray()
        for s in strings:
            new_so += struct.pack("<I", pos)
            data += s + b"\0"
            pos += len(s) + 1
        size = pos + 6
        out += struct.pack("<4sIII", b"LOCL", size, unk, count)
        out += new_so + data + b"\0" * 6
    for i, off in enumerate(new_offs):
        struct.pack_into("<I", out, 16 + 4 * i, off)
    return bytes(out)
