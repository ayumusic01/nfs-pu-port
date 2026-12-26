#!/usr/bin/env python3
"""Build a Chinese-localized NFS Porsche.app from the compiled English app.

Uses:
  - patched Unicode-escape glyph reader (build/nfspu, via patch_gen.py)
  - FNTF fonts extended with CJK glyphs (zh_font.py)
  - festrings.loc English block rewritten with NUL-free escaped Chinese (zh_dict.py)

Environment overrides: NFS_ZH_SRC_APP, NFS_ZH_DST_APP, NFS_ZH_BIN
"""
import os, sys, re, struct, glob, shutil, subprocess
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
WORKSPACE = os.path.dirname(REPO)
sys.path.insert(0, HERE)
from zh_font import FNTF, patch_loc
from zh_dict import PHRASES

SRC_APP = os.environ.get("NFS_ZH_SRC_APP", os.path.join(WORKSPACE, "output", "NFS Porsche.app"))
DST_APP = os.environ.get("NFS_ZH_DST_APP", os.path.join(WORKSPACE, "output", "NFS Porsche 中文版.app"))
BIN = os.environ.get("NFS_ZH_BIN", os.path.join(REPO, "build", "nfspu"))
PATCH_LOC = os.path.join(SRC_APP, "Contents", "Resources", "game", "FEData", "Locale", "festrings.loc")
# Keep debug and unused strings in English, matching the verified build.
SKIP_EN = {"hello, world!", "race class / classic"}

FMT = re.compile(r"%[-+ #0]*\d*(?:\.\d+)?[sdifuxXceEgG%]")

# Settings option values (festrings.loc indices 687-743); these are short
# tokens shown in the grey/dropdown value columns of the options screens.
OPTION_ZH = {
    "off": "关", "on": "开", "low": "低", "medium": "中", "high": "高",
    "very low": "极低", "very high": "极高", "projected": "投影",
    "vertex": "顶点", "up": "上", "down": "下", "normal": "正常",
    "custom": "自定义", "digital": "数字", "analog": "模拟",
    "km/h": "公里/小时", "mph": "英里/小时",
    "car icon": "车辆图标", "bar graph": "条形图", "percentages": "百分比",
    "rotating": "旋转", "static": "静态", "default": "默认",
    "texture detail": "纹理细节",
    "race leader": "领先车辆", "record lap": "记录单圈", "best lap": "最快单圈",
    "elapsed": "已用时间", "last lap": "上一圈", "auto": "自动",
    "amber": "琥珀色", "red": "红色", "green": "绿色",
    "config 1": "配置 1", "config 2": "配置 2", "config 3": "配置 3", "config 4": "配置 4",
    "radar": "雷达", "position": "位置", "time": "时间",
    "track time elapsed": "赛道已用时间", "track time remaining": "赛道剩余时间",
    "total time remaining": "总剩余时间", "random order": "随机顺序",
    "continuous play": "连续播放", "mono": "单声道", "stereo": "立体声",
    "none": "无", "yes": "是", "no": "否", "manual": "手动", "automatic": "自动",
}

# Two glyphs (渲 U+6E32, 照 U+7167) hit a glyph-lookup edge case in the
# original engine's binary search; use verified-rendering synonyms instead.
POST_FIX = {
    "设定车身光照效果等级": "设定车身光效等级",
    "天空渲染": "天空细节",
    "切换天空渲染": "切换天空细节",
    "车身光照": "车身光效",
    "场景渲染质量": "场景细节质量",
}

PUNCT = set("–—、。「」！（），：；？")

def norm(x):
    return " ".join(x.replace("\x92", "'").split()).strip().lower()

def lookup(en):
    k = norm(en)
    if k in SKIP_EN:
        return ""
    for key in (k.rstrip("."), k):
        if key in PHRASES and PHRASES[key]:
            return PHRASES[key]
    return ""

# A few CJK codepoints hit an edge case in the original engine's glyph-table
# binary search (their bitmaps are fine, lookup fails). Relocate their glyph
# records to the adjacent unused codepoint; the visible character is unchanged.
GLYPH_REMAP = {
    0x6E32: 0x4E40,  # 渲
    0x7167: 0x4E41,  # 照
    0x706F: 0x4E42,  # 灯
    0x6D77: 0x4E43,  # 海
    0x6BD4: 0x4E44,  # 比
    0x8272: 0x4E45,  # 色
    0x6D1B: 0x4E46,  # 洛
}


def enc(s):
    out = bytearray()
    for ch in s:
        u = GLYPH_REMAP.get(ord(ch), ord(ch))
        if u > 0xff:
            # 0x80 + u16LE for normal codepoints; 0x81 + hi + 0x01 when the
            # low byte is 0x00 so no embedded NUL can truncate the C string.
            if (u & 0xff) == 0:
                out += bytes((0x81, u >> 8, 0x01))
            else:
                out += b"\x80" + struct.pack("<H", u)
        elif u > 0x7f:
            out += bytes((0x82, u))
        else:
            out.append(u)
    return bytes(out)

def make_self_contained(app):
    """Strip build-machine absolute rpaths so the app runs from anywhere."""
    binp = os.path.join(app, "Contents", "MacOS", "nfspu")
    fw = os.path.join(app, "Contents", "Frameworks", "libSDL3.0.dylib")
    if not os.path.exists(fw):
        raise RuntimeError("missing bundled SDL3: " + fw)
    subprocess.run(["install_name_tool", "-id", "@rpath/libSDL3.0.dylib", fw], check=True)
    lines = subprocess.check_output(["otool", "-l", binp], text=True).splitlines()
    rpaths = []
    for i, line in enumerate(lines):
        if line.strip() == "cmd LC_RPATH" and i + 2 < len(lines):
            m = re.match(r"\s*path\s+(.*?)\s*\(offset", lines[i + 2])
            if m:
                rpaths.append(m.group(1))
    want = "@executable_path/../Frameworks"
    if want not in rpaths:
        subprocess.run(["install_name_tool", "-add_rpath", want, binp], check=True)
    for rp in rpaths:
        if rp != want:
            subprocess.run(["install_name_tool", "-delete_rpath", rp, binp], check=True)
    subprocess.run(["codesign", "--force", "--sign", "-", binp], check=True)
    print("rpath:", want, "(self-contained)")

def main():
    b = open(PATCH_LOC, "rb").read()
    off = struct.unpack_from("<7I", b, 16)[0]
    _, _, cnt = struct.unpack_from("<III", b, off + 4)
    so = struct.unpack_from("<" + "I" * cnt, b, off + 16)
    strings = [b[off + so[j]:b.find(b"\0", off + so[j])].decode("latin1") for j in range(cnt)]

    repl = {}
    used = set()
    for i, en in enumerate(strings):
        if not en.strip():
            continue
        k = norm(en)
        # Option values take priority; by_id is NOT used because IDS_* numbering
        # in festrings.h does not match festrings.loc string indices.
        zh = OPTION_ZH.get(k) or lookup(en)
        if not zh:
            continue
        # never break printf-style placeholders
        if sorted(FMT.findall(en)) != sorted(FMT.findall(zh)):
            continue
        # preserve leading/trailing whitespace and newlines
        zh = en[:len(en) - len(en.lstrip())] + zh + en[len(en.rstrip()):]
        zh = POST_FIX.get(zh, zh)
        repl[i] = enc(zh)
        used.update(ch for ch in zh if "\u4e00" <= ch <= "\u9fff" or ch in PUNCT)

    print("translated strings:", len(repl), "/", sum(1 for s in strings if s.strip()),
          "unique CJK:", len(used))

    if os.path.exists(DST_APP):
        shutil.rmtree(DST_APP)
    shutil.copytree(SRC_APP, DST_APP, symlinks=True)
    dst_bin = os.path.join(DST_APP, "Contents", "MacOS", "nfspu")
    shutil.copy2(BIN, dst_bin)
    make_self_contained(DST_APP)
    game = os.path.join(DST_APP, "Contents", "Resources", "game")

    # 1) patch fonts
    umap = {GLYPH_REMAP.get(ord(ch), ord(ch)): ch for ch in sorted(used)}
    for p in sorted(glob.glob(os.path.join(game, "FEData", "Art", "*.ffn"))):
        f = FNTF(p)
        n = f.add_glyphs(umap)
        f.save(p)
        print(" ", os.path.basename(p), "+", n, "glyphs,", f.bw, "x", f.bh)

    # 2) patch English locale block
    loc = os.path.join(game, "FEData", "Locale", "festrings.loc")
    newloc = patch_loc(loc, repl, lang=0)
    open(loc, "wb").write(newloc)
    print("locale:", os.path.getsize(loc), "->", len(newloc))

if __name__ == "__main__":
    main()
