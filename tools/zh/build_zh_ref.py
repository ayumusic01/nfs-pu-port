# -*- coding: utf-8 -*-
"""从 NFS5 原始 FEStrings.csv 与 .lay 布局生成离线中英对照速查表 HTML。"""
import csv, glob, html, json, os, re
from zh_dict import PHRASES

ROOT = os.environ.get("NFS_ZH_GAME", "/Users/zhaojianwen/Downloads/nfs5")
OUT = os.environ.get("NFS_ZH_REF_OUT", os.path.join(os.path.dirname(os.path.abspath(__file__)), "NFS5_中英对照速查表.html"))

def norm(s):
    s = s.replace("\x92", "'").replace("\x91", "'").replace("\x93", '"').replace("\x94", '"')
    s = s.replace("\x96", "-").replace("\x97", "-")
    return " ".join(s.split())

def lookup(en):
    k = norm(en).lower().rstrip(".")
    if k in PHRASES and PHRASES[k]:
        return PHRASES[k]
    k2 = norm(en).lower()
    if k2 in PHRASES and PHRASES[k2]:
        return PHRASES[k2]
    return ""

# 读取词条
rows = [r for r in csv.reader(open(os.path.join(ROOT, "FEData/Locale/FEStrings.csv"), encoding="latin1"))
        if r and r[0].strip().isdigit()][1:]
strings = {}
for r in rows:
    if len(r) > 1 and norm(r[1]):
        strings[int(r[0])] = (norm(r[1]), r[8] if len(r) > 8 else "")

# 布局中实际出现的 stringID
used = set()
for p in glob.glob(os.path.join(ROOT, "FEData/Layouts/*.lay")):
    for m in re.finditer(r"(?i)^stringID\s*=\s*(\d+)", open(p, encoding="latin1").read(), re.M):
        used.add(int(m.group(1)))

# 目标集合：界面实际使用 + 赛道/年代 + 帮助文本 + 零件 + 能被词典命中的其余词条
target = set(used)
for a, b in [(300, 540), (1000, 1300), (5000, 5350)]:
    target.update(i for i in strings if a <= i < b)
target.update(i for i, (en, _) in strings.items() if lookup(en))
target = {i for i in target if i in strings}

def category(i, en, zh):
    e = en.lower()
    if 300 <= i < 540 or any(k in e for k in ["normandie", "alps", "monte carlo", "côte d'azur", "autobahn"]):
        return "赛道与年代"
    if 5000 <= i < 5350 or (zh and any(k in zh for k in ["引擎", "刹车", "轮胎", "弹簧", "减震", "涡轮", "增压", "飞轮", "中冷", "防倾", "保险杠", "侧裙", "尾翼", "轮毂", "排气", "喷油", "节气门", "进气", "化油器"])):
        return "改装零件"
    if 1000 <= i < 1300:
        return "菜单说明"
    if used and i in used:
        return "界面词条"
    return "其他词条"

entries = []
for i in sorted(target):
    en, descid = strings[i]
    zh = lookup(en)
    entries.append({"id": i, "en": en, "zh": zh, "cat": category(i, en, zh), "desc": descid})

translated = sum(1 for e in entries if e["zh"])
print("entries:", len(entries), "translated:", translated, "coverage:", round(translated / len(entries) * 100, 1), "%")

data = json.dumps(entries, ensure_ascii=False)
doc = """<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>极品飞车5：保时捷之旅 · 中英对照速查表</title>
<style>
:root{--bg:#f6f7f9;--card:#fff;--ink:#1c2430;--muted:#667085;--line:#e4e7ec;--accent:#c8102e;--accent-soft:#fdecef;--tag:#f2f4f7;--ok:#067647}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--ink);font:15px/1.6 -apple-system,BlinkMacSystemFont,"PingFang SC","Microsoft YaHei",sans-serif}
.wrap{max-width:1100px;margin:0 auto;padding:28px 20px 60px}
header{display:flex;flex-wrap:wrap;align-items:flex-end;justify-content:space-between;gap:12px;border-bottom:2px solid var(--accent);padding-bottom:16px;margin-bottom:20px}
h1{margin:0;font-size:26px;letter-spacing:.3px}
h1 span{color:var(--accent)}
.sub{color:var(--muted);font-size:13px;margin-top:4px}
.stats{font-size:13px;color:var(--muted)}
.stats b{color:var(--accent);font-size:16px}
.controls{display:flex;flex-wrap:wrap;gap:10px;align-items:center;margin-bottom:18px}
input[type=search]{flex:1;min-width:240px;padding:11px 14px;border:1px solid var(--line);border-radius:10px;background:var(--card);font-size:15px;outline:none;box-shadow:0 1px 2px rgba(16,24,40,.04)}
input[type=search]:focus{border-color:var(--accent);box-shadow:0 0 0 3px var(--accent-soft)}
.tabs{display:flex;flex-wrap:wrap;gap:6px;margin-bottom:14px}
.tab{border:1px solid var(--line);background:var(--card);color:var(--muted);padding:6px 13px;border-radius:999px;cursor:pointer;font-size:13px;transition:.15s}
.tab:hover{border-color:var(--accent);color:var(--accent)}
.tab.active{background:var(--accent);border-color:var(--accent);color:#fff}
label.toggle{display:inline-flex;align-items:center;gap:6px;font-size:13px;color:var(--muted);cursor:pointer;user-select:none}
.count{font-size:13px;color:var(--muted);margin-bottom:10px}
table{width:100%;border-collapse:collapse;background:var(--card);border:1px solid var(--line);border-radius:12px;overflow:hidden;box-shadow:0 1px 3px rgba(16,24,40,.04)}
thead th{text-align:left;font-size:12px;font-weight:600;color:var(--muted);background:#fafbfc;border-bottom:1px solid var(--line);padding:10px 14px;letter-spacing:.4px}
tbody td{padding:10px 14px;border-bottom:1px solid #f0f2f5;vertical-align:top}
tbody tr:last-child td{border-bottom:none}
tbody tr:hover{background:#fcfcfd}
.en{font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;font-size:13px;color:#344054;word-break:break-word}
.zh{font-weight:600;color:var(--ink);min-width:180px}
.zh.miss{color:#98a2b3;font-weight:400}
.id{color:#98a2b3;font-size:12px;width:70px;font-family:ui-monospace,monospace}
.cat{font-size:12px;color:var(--muted);white-space:nowrap}
.copy{border:1px solid var(--line);background:var(--tag);color:var(--muted);border-radius:6px;padding:1px 7px;font-size:11px;cursor:pointer;vertical-align:middle;margin-left:6px}
.copy:hover{color:var(--accent);border-color:var(--accent)}
mark{background:#fff2b2;color:inherit;border-radius:2px}
footer{margin-top:22px;color:var(--muted);font-size:12px;line-height:1.8}
.empty{text-align:center;color:var(--muted);padding:40px}
@media(max-width:680px){.id,.cat{display:none}.wrap{padding:16px 12px}}
</style>
</head>
<body>
<div class="wrap">
<header>
  <div>
    <h1>极品飞车5 · <span>保时捷之旅</span> 中英对照速查表</h1>
    <div class="sub">Need for Speed: Porsche Unleashed (2000) · 对应 macOS 原生移植版 NFS Porsche.app（Verok 1.06 英文界面）</div>
  </div>
  <div class="stats">共 <b id="total">0</b> 条 · 已汉化 <b id="done">0</b> 条</div>
</header>
<div class="controls">
  <input type="search" id="q" placeholder="搜索英文、中文或字符串 ID（按 / 快速聚焦）…" autocomplete="off">
  <label class="toggle"><input type="checkbox" id="onlyZh"> 只看已汉化</label>
</div>
<div class="tabs" id="tabs"></div>
<div class="count" id="count"></div>
<table><thead><tr><th class="id">ID</th><th>英文原文（游戏内显示）</th><th>中文对照</th><th class="cat">分类</th></tr></thead><tbody id="body"></tbody></table>
<div class="empty" id="empty" style="display:none">没有匹配的词条</div>
<footer>
  数据来源：游戏自带 <code>FEData/Locale/FEStrings.csv</code> 与 <code>FEData/Layouts/*.lay</code>（实际出现在菜单中的字符串 ID）。<br>
  原版游戏仅有英/法/德/意/西/瑞典/葡七种语言，无官方中文；本表供对照查阅，点击「复制」可复制英文原文。
</footer>
</div>
<script>
const DATA = __DATA__;
const CATS = ["全部", "界面词条", "菜单说明", "改装零件", "赛道与年代", "其他词条"];
let cat = "全部";
const $ = id => document.getElementById(id);
document.getElementById("total").textContent = DATA.length;
document.getElementById("done").textContent = DATA.filter(e => e.zh).length;
const tabs = $("tabs");
CATS.forEach(c => {
  const b = document.createElement("button");
  b.className = "tab" + (c === cat ? " active" : "");
  b.textContent = c;
  b.onclick = () => { cat = c; [...tabs.children].forEach(x => x.classList.remove("active")); b.classList.add("active"); render(); };
  tabs.appendChild(b);
});
function esc(s){ return s.replace(/[&<>"']/g, m => ({"&":"&amp;","<":"&lt;",">":"&gt;",'"':"&quot;","'":"&#39;"}[m])); }
function hl(s, q){
  if(!q) return esc(s);
  const i = s.toLowerCase().indexOf(q.toLowerCase());
  if(i < 0) return esc(s);
  return esc(s.slice(0,i)) + "<mark>" + esc(s.slice(i,i+q.length)) + "</mark>" + esc(s.slice(i+q.length));
}
function render(){
  const q = $("q").value.trim(), onlyZh = $("onlyZh").checked;
  const list = DATA.filter(e =>
    (cat === "全部" || e.cat === cat) &&
    (!onlyZh || e.zh) &&
    (!q || e.en.toLowerCase().includes(q.toLowerCase()) || e.zh.toLowerCase().includes(q.toLowerCase()) || String(e.id) === q)
  );
  $("count").textContent = "显示 " + list.length + " 条";
  $("empty").style.display = list.length ? "none" : "block";
  $("body").innerHTML = list.map(e =>
    `<tr><td class="id">${e.id}</td><td class="en">${hl(e.en,q)}<button class="copy" data-en="${esc(e.en)}">复制</button></td>` +
    `<td class="zh${e.zh ? "" : " miss"}">${e.zh ? hl(e.zh,q) : "（未翻译）"}</td><td class="cat">${e.cat}</td></tr>`
  ).join("");
}
$("q").addEventListener("input", render);
$("onlyZh").addEventListener("change", render);
$("body").addEventListener("click", ev => {
  if(ev.target.classList.contains("copy")){
    navigator.clipboard.writeText(ev.target.dataset.en).then(() => {
      const t = ev.target; t.textContent = "已复制"; setTimeout(() => t.textContent = "复制", 900);
    });
  }
});
document.addEventListener("keydown", ev => { if(ev.key === "/" && document.activeElement !== $("q")){ ev.preventDefault(); $("q").focus(); } });
render();
</script>
</body>
</html>
""".replace("__DATA__", data)

open(OUT, "w", encoding="utf-8").write(doc)
print("wrote", OUT)
