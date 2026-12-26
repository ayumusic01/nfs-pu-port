#!/usr/bin/env python3
"""Build a Chinese-localized NFS Porsche.app from the compiled English app.

Uses:
  - patched Unicode-escape glyph reader (build/nfspu, via patch_gen.py)
  - FNTF fonts extended with CJK glyphs (zh_font.py)
  - festrings.loc English block rewritten with NUL-free escaped Chinese (zh_dict.py)

Environment overrides: NFS_ZH_SRC_APP, NFS_ZH_DST_APP, NFS_ZH_BIN, NFS_ZH_ASPECT
"""
import os, sys, re, struct, glob, shutil, plistlib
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

def enc(s):
    out = bytearray()
    for ch in s:
        u = ord(ch)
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

def parse_aspect(text):
    """Parse NFS_ZH_ASPECT: auto/none -> None, or a decimal / W:H / W/H ratio."""
    s = (text or "").strip().lower()
    if s in ("", "auto", "none", "0", "default"):
        return None
    s = s.replace(":", "/")
    if "/" in s:
        a, b = s.split("/", 1)
        v = float(a) / float(b)
    else:
        v = float(s)
    if not 1.0 < v < 4.0:
        raise ValueError("NFS_ZH_ASPECT must be between 1.0 and 4.0 (got %r)" % text)
    return v

def set_wide_aspect(app, aspect):
    """Bake NFS_WIDE_ASPECT into Info.plist LSEnvironment so Finder/open honor it."""
    plist = os.path.join(app, "Contents", "Info.plist")
    with open(plist, "rb") as f:
        pl = plistlib.load(f)
    env = pl.setdefault("LSEnvironment", {})
    if aspect is None:
        env.pop("NFS_WIDE_ASPECT", None)
        env.pop("NFS_WIDE_FORCE", None)
        if not env:
            pl.pop("LSEnvironment", None)
    else:
        env["NFS_WIDE_ASPECT"] = "%.4f" % aspect
        env["NFS_WIDE_FORCE"] = "1"
    with open(plist, "wb") as f:
        plistlib.dump(pl, f, sort_keys=True)
    if aspect is not None:
        w = (int(round(480 * aspect / 4.0) * 4))
        print("wide aspect: %.4f -> widescreen %dx480 (forced at startup)" % (aspect, w))
    else:
        print("wide aspect: auto (follows the current display)")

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
    shutil.copy2(BIN, os.path.join(DST_APP, "Contents", "MacOS", "nfspu"))
    set_wide_aspect(DST_APP, parse_aspect(os.environ.get("NFS_ZH_ASPECT")))
    game = os.path.join(DST_APP, "Contents", "Resources", "game")

    # 1) patch fonts
    umap = {ord(ch): ch for ch in sorted(used)}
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
