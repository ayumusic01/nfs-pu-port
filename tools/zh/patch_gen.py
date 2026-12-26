#!/usr/bin/env python3
"""Patch the generated x86->C string readers for Chinese Unicode escapes.

The recompiled game reads strings through f_00573ab0 (single-byte reader) and,
once a font has more than 255 glyphs, f_00573ae0 (Shift-JIS-capable reader).
This script teaches both readers three NUL-free escape sequences:

  0x80 lo hi   -> Unicode codepoint (lo | hi<<8), 3 bytes consumed
  0x81 hi 0x01 -> Unicode codepoint with low byte 0x00 (e.g. 一/开/最/退), 3 bytes
  0x82 byte    -> Latin-1 codepoint 0x80..0xFF, 2 bytes

Escapes avoid embedded 0x00 bytes because the engine treats strings as NUL-
terminated C strings. ASCII bytes keep their original flag semantics.

In f_00573ae0, L_573aef is also redirected from L_573b08 (Windows-1252->Unicode
table at 0x5dfc88) to L_573b11 so pure-ASCII runtime strings such as the
resolution list still render. Do NOT alter f_00573ae0's ASCII read branch:
doing so breaks the startup sequence.

Usage: patch_gen.py [--check] <path/to/build/gen_nfs5/funcs_060.c>
Idempotent: already-patched files are left untouched. Exit 0 on success.
"""
import sys

AB0_OLD = """L_573ab8: { set8(c,0,(uint8_t)((uint32_t)rd8((uint32_t)(c->r[1])))); }
L_573aba: { uint32_t a = c->r[1]; uint32_t cf = flag_cf(c); uint32_t r = a + 1u; c->fcf = cf; setf(c, FOP_INC, 32, r, a, 1u); c->r[1] = r & 0xffffffffu; }"""

AB0_NEW = """{
    uint32_t b0 = (uint32_t)rd8(c->r[1]) & 0xffu;
    uint32_t add = 1u;
    if (b0 == 0x80u || b0 == 0x81u || b0 == 0x82u) {
        uint32_t b1 = (uint32_t)rd8((uint32_t)(c->r[1] + 1u)) & 0xffu;
        uint32_t b2 = (uint32_t)rd8((uint32_t)(c->r[1] + 2u)) & 0xffu;
        c->r[0] = (b0 == 0x81u) ? (b1 << 8) :
                  (b0 == 0x82u) ? b1 : (b1 | (b2 << 8));
        add = (b0 == 0x82u) ? 2u : 3u;
    } else {
        set8(c,0,(uint8_t)b0);
    }
    {
        uint32_t a = c->r[1], cf = flag_cf(c);
        uint32_t r = a + add;
        c->fcf = cf;
        setf(c, FOP_INC, 32, r, a, add);
        c->r[1] = r & 0xffffffffu;
    }
}"""

AE0_ANCHOR = "L_573ae8: { set16(c,0,(uint16_t)(((uint32_t)rd8((uint32_t)(c->r[6]))) & 0xffffu)); }"

AE0_INSERT = """{
    uint32_t b0 = (uint32_t)rd8(c->r[6]) & 0xffu;
    if (b0 == 0x80u || b0 == 0x81u || b0 == 0x82u) {
        uint32_t b1 = (uint32_t)rd8((uint32_t)(c->r[6] + 1u)) & 0xffu;
        uint32_t b2 = (uint32_t)rd8((uint32_t)(c->r[6] + 2u)) & 0xffu;
        uint32_t add = (b0 == 0x82u) ? 2u : 3u;
        c->r[0] = (b0 == 0x81u) ? (b1 << 8) :
                  (b0 == 0x82u) ? b1 : (b1 | (b2 << 8));
        { uint32_t a = c->r[6], cf = flag_cf(c); uint32_t r = a + add; c->fcf = cf; setf(c, FOP_INC, 32, r, a, add); c->r[6] = r & 0xffffffffu; }
        wr32((uint32_t)(c->r[7]), c->r[6]);
        { uint32_t v = pop32(c); c->r[7] = v; }
        { uint32_t v = pop32(c); c->r[6] = v; }
        c->ret_to = pop32(c); return;
    }
}
"""

JMP_OLD = "L_573aef: if (cond(c, 4)) goto L_573b08;"
JMP_NEW = "L_573aef: if (cond(c, 4)) goto L_573b11;"


def patch(text):
    if JMP_NEW in text and "b0 == 0x82u" in text:
        return text, False
    if AB0_OLD not in text or AE0_ANCHOR not in text or JMP_OLD not in text:
        raise SystemExit("unexpected funcs_060.c layout: cannot locate string readers")
    out = text.replace(AB0_OLD, AB0_NEW, 1)
    out = out.replace(AE0_ANCHOR, AE0_INSERT + AE0_ANCHOR, 1)
    out = out.replace(JMP_OLD, JMP_NEW, 1)
    return out, True


def main():
    args = [a for a in sys.argv[1:] if a != "--check"]
    check = "--check" in sys.argv[1:]
    if len(args) != 1:
        raise SystemExit("usage: patch_gen.py [--check] <funcs_060.c>")
    path = args[0]
    src = open(path, encoding="utf-8").read()
    out, changed = patch(src)
    if check:
        print("already patched" if not changed else "needs patching")
        return 0 if not changed else 1
    if changed:
        open(path, "w", encoding="utf-8").write(out)
    print("patch_gen: already patched" if not changed else "patch_gen: patched " + path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
