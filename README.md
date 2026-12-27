# 极品飞车 5：保时捷 Unleashed · Apple Silicon 原生移植（中文汉化版）

本项目是《Need for Speed: Porsche Unleashed》（2000）在 **Apple Silicon Mac** 上的原生移植，基于上游
[RazoBoyOne/nfs-pu-port](https://github.com/RazoBoyOne/nfs-pu-port) v1.1.1，采用 **x86 → C 静态重编译**：
把原版游戏代码翻译成 C 后直接编译为 arm64，不经过模拟器或 Wine 等兼容层，仅用一层原生运行时替代 Windows API。

> 非官方、非商业的个人项目，与 Electronic Arts / Porsche 无关联，也未获其认可。
> **本仓库不包含任何游戏文件**，构建时读取你自己持有的正版游戏拷贝。请支持正版。

<p align="center">
  <img src="docs/screenshots/race-autumn.webp" width="49%" alt="秋季森林赛道，8 车同屏宽屏画面">
  <img src="docs/screenshots/quick-race.webp" width="49%" alt="快速比赛菜单与 911 Carrera 4">
</p>

## 本分支特色

在保持上游 v1.1.1 渲染与显示逻辑不变的前提下，额外提供：

- **完整的界面中文本地化**：主菜单、选项/设置选项卡、赛制与赛道选择、车辆说明等 1500+ 条词条，
  全部由自研工具链（`tools/zh/`）生成；针对原版点阵字体与字符串读取器的限制做了无零字节 Unicode 转义、
  FNTF 字形扩充与异常字码位重映射，保证选项卡选项值与下拉内容完整显示、不溢出。
  > 按约定，**比赛画面 HUD、NPC 对手名字、暂停菜单、车身损坏/挡位等字样仍保留英文**，以免触发字形表限制导致回退。
- **手柄力反馈 / 震动桥接**：`runtime/dinput.c` 将 DirectInput 5 力反馈接口桥接到 SDL3 的
  `SDL_RumbleGamepad`，双马达驱动。实测起步倒数与烧胎、压路肩/土路、碰撞、翻车均有震动；
  菜单中的 5 个力反馈滑条生效；退出程序（Cmd+Q 等）时自动清零马达，不会残留震动。
  > 兼容说明：原版是带方向的转向阻力/弹簧力，双马达只能按 `rglDirection[0]` 近似为左右强弱；
  > 无限时长效果按 SDL 上限截断为 60 秒，但游戏每帧刷新参数，实际不会中断。
- **高分辨率宽屏比赛画面**：在「选项 → 画面 → 屏幕尺寸」菜单中直接固化了 **1280×720、1280×800、1920×1080、1920×1200、2560×1440、2560×1600** 六档宽屏分辨率，选择后自动保存，无需命令行；HUD 随所选分辨率等比布局。主菜单仍沿用原版 640×480 4:3 布局。
- **内置四阶段画质增强（MetalFX + 后处理）**：4× MSAA 抗锯齿 → SSAO / 双级 Bloom / ACES 电影色调映射 → **Apple MetalFX 空间超分** → 高分辨率 CAS 锐化、轻微暗角与胶片颗粒。默认全开、输出仍为你选中的分辨率（HUD 文字独立叠加不受影响）；按 **Cmd+E** 可在「全开 / 原生 / 原始」三档间切换。

## 运行环境与游戏文件要求

| 项目 | 要求 |
|---|---|
| 硬件 / 系统 | **Apple Silicon（M1 及更新）**，**macOS 13 或更新** |
| 编译工具 | Apple Command Line Tools（首次构建时系统会提示安装，无需 Homebrew） |
| 游戏拷贝 | 自备正版：**原版 CD**、**光盘镜像**（`.iso` / `.bin+.cue` / `.mdf+.mds` / `.img` / `.dmg`）或 **PC 上已安装的游戏文件夹**（含 `GameData` 与 `FEData`），任意语言均可 |
| 必需补丁 | [Verok 社区补丁 1.06](https://community.pcgamingwiki.com/files/file/2708-veroks-verokster-need-for-speed-v-porsche-unleashed-patch-v106/)（`nfs5_pu_patch_1.06.zip`）；若你的拷贝已打过则可跳过 |

据我们所知，原版 PC 游戏目前没有官方数字版出售，可寻找二手正版 CD。
请勿使用 Internet Archive 等站点上的非官方上传版本——它们既不是正版，也常缺少视频或音乐资源。

### 游戏文件 SHA256 校验值

打完 1.06 补丁、并采用本移植所需 `nfs5.ini` 设置（`ThrashDriver=nglide`、`CpuLimit=2000`，语言可任意）
后，关键文件应与 `recomp/data/nfs5-1.06/SHA256SUMS` 一致：

| 文件 | SHA256 |
|---|---|
| `nfs5.exe` | `c318af393d4c2b7071a820ca3d69e956bbd94769b6e5c2e3e49f498ecbc94906` |
| `nfs5.dll` | `f24b5c82404f403645e5bc3e52d47e4dd6d19bd92613c243ac31bea285fce758` |
| `Drivers/glide3x/voodoo2z.dll` | `1eefad7315ab3fc6546bfc8625dd9c9492764867898b73f6c6346c5f11d684a3` |
| `patches.bin`（构建时由 `nfs5.dll` 写入 `nfs5.exe` 的补丁字节） | `2190a44f670dfca21fc6f6dae1203bff6b8de37f29fe7596641607a699f502ad` |

自行校验：

```sh
shasum -a 256 nfs5.exe nfs5.dll Drivers/glide3x/voodoo2z.dll
```

构建脚本会自动比对前三项；若哈希不符，会要求提供 1.06 补丁，绝不会修改你的原始游戏文件（只在
`build/builder/game` 的副本上操作）。

## 快速开始（图形界面，推荐）

1. 从上游 [Releases](https://github.com/RazoBoyOne/nfs-pu-port/releases) 下载 `NFS-Porsche-Builder-<版本>.zip` 并解压。
2. 首次打开时 macOS 会拦截未公证的应用：前往 **系统设置 → 隐私与安全性**，点击「仍要打开」。
3. 选择你的游戏：挂载的原版 CD、光盘镜像，或 PC 上安装好的游戏文件夹。
4. 若尚未打 1.06 补丁，选择 `nfs5_pu_patch_1.06.zip`；构建器会把它装到副本上。
5. 选择菜单语言（语音在所有版本光盘上均为英语），点击 **Build the game**。首次构建需数分钟。

生成的 `NFS Porsche.app` 位于 `~/Applications`（或你指定的目录）。存档保存在
`~/Library/Application Support/NFS Porsche`，重新构建更新版本不会丢失存档。
详见 [tools/builder/README.md](tools/builder/README.md)。

## 编译方法（命令行）

### 1. 先编译官方英文版

```sh
tools/builder/build_app.sh \
  --game "<CD、光盘镜像或游戏文件夹>" \
  --patch <nfs5_pu_patch_1.06.zip> \
  --out <输出目录> \
  --language english
```

- `--game` 支持目录及 `.iso` / `.bin`+`.cue` / `.mdf`+`.mds` / `.img` / `.dmg`；2352 字节扇区的原始
  CD 镜像会由 `tools/builder/rawcd.py` 自动转换。脚本会自动寻找含 `GameData` 与 `FEData` 的那一层目录。
- `--patch` 仅在游戏尚未打 1.06 补丁时需要；`--out` 默认为 `~/Applications`；`--language` 可选
  `english|german|french|italian|spanish|swedish`。
- 除构建依赖（PyPI 的 `capstone`、`pefile`、缺失时的 `cmake`，以及经校验的 SDL3 3.4.22 源码）外，
  不会下载任何其他内容。

### 2. 生成本分支的中文 + 震动版

先准备英文版成品 `output/NFS Porsche.app`（也可用环境变量 `NFS_ZH_SRC_APP` 指向其他路径），
且需要 Python 3 的 `Pillow` 库（可用 `PY_ZH` 指定解释器）：

```sh
# 首次完整重编译（含中文字符串读取器补丁；需已打补丁的游戏文件）
NFS_GAME="<打完 1.06 补丁的游戏目录>" FULL=1 ./tools/zh/build_zh.sh

# 之后仅需更新汉化文本 / 字体 / 二进制时，快速重建（复用 build/gen_nfs5）
NFS_ZH_SRC_APP="<英文版 NFS Porsche.app>" ./tools/zh/build_zh.sh
```

产物默认输出到 `output/NFS Porsche 中文版.app`（`NFS_ZH_DST_APP` 可改），
主程序二进制取自 `build/nfspu`（`NFS_ZH_BIN` 可改）。脚本会自动替换主程序、
扩充 `FEData/Art/*.ffn` 中文字形并重写 `FEData/Locale/festrings.loc`，视频、音乐与赛道数据原样保留。

> 注意：若输出目录已存在同名 `.app`，请先移走旧目录，避免批量写入被系统拦截。

可选：打包成便于分享的 DMG（最高压缩率 + 内置拖放到「应用程序」的快捷方式）：

```sh
STAGE=$(mktemp -d)
cp -R "output/NFS Porsche 中文版.app" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
hdiutil create -volname "NFS Porsche 中文版" -srcfolder "$STAGE" \
  -ov -format UDBZ -imagekey bzip2-level=9 "NFS Porsche 中文版.dmg"
rm -rf "$STAGE"
```

#### 分发给别人时的签名与公证

上述脚本产出的 app 是 ad-hoc 签名，完全自包含（不依赖构建机路径），但对方通过网络下载后，macOS Gatekeeper 首次打开会提示「来自身份不明的开发者」，需右键 → 打开一次。

要让别人双击即可直接打开，需要**付费 Apple Developer Program** 的 `Developer ID Application` 证书和 App Store Connect API Key，用仓库自带的 `tools/zh/sign_and_notarize.sh` 一键完成签名、公证与票据装订（staple）：

```sh
SIGN_ID="Developer ID Application: 你的名字 (TEAMID)" \
ASC_KEY_ID=XXXXXXXXXX \
ASC_ISSUER_ID=XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX \
ASC_P8=/path/to/AuthKey_XXXXXXXXXX.p8 \
./tools/zh/sign_and_notarize.sh "NFS Porsche 中文版.dmg" "NFS Porsche 中文版-已签名.dmg"
```

脚本会先挂载输入 DMG、解出 app 并用 Developer ID 重签（`--deep --options=runtime --timestamp`），再以 UDBZ + bzip2-9 重建 DMG、提交 Apple 公证服务并装订票据，最后用 `spctl` / `hdiutil verify` 验证。若 Hardened Runtime 导致游戏运行异常，可通过 `ENTITLEMENTS=...` 传入所需的 entitlements 文件后重跑。

### 3. 分步构建（开发者）

```sh
python3 -m venv tools/venv && tools/venv/bin/pip install capstone pefile   # 仅首次
tools/deps/build_sdl3.sh             # 从源码构建 SDL3（校验和检查）
recomp/build_nfs5.sh                 # 静态重编译游戏代码、补丁 DLL 与 Glide 驱动
runtime/build.sh                     # 链接原生运行时 -> build/nfspu
tools/app/make_app.sh --standalone   # 自包含 build/NFS Porsche.app
tools/builder/make_builder_app.sh    # 图形化构建器 -> build/NFS Porsche Builder.app
```

渲染后端为 Metal；OpenGL 仅用于调试（`NFS_RENDERER=gl`）。

## 分辨率与宽屏

- 打开游戏 **选项 → 画面 → 屏幕尺寸**，下拉菜单里已直接内置六档宽屏分辨率（按菜单显示顺序）：

  | 菜单选项 | 比例 | 说明 |
  |---|---|---|
  | 1920 × 1200 | 16:10 | 全高清 16:10 |
  | 1280 × 720 | 16:9 | HD 720p |
  | 1280 × 800 | 16:10 | WXGA |
  | 1920 × 1080 | 16:9 | 全高清 |
  | 2560 × 1440 | 16:9 | 2.5K |
  | 2560 × 1600 | 16:10 | 默认档，贴合 MacBook 可视区域 |

  选择后游戏会自动写入配置，下次启动直接沿用，**不需要任何命令行参数**；这些档位是实打实的高分辨率渲染，而非拉伸，HUD 随所选分辨率等比布局。
- 需要其他自定义尺寸时，仍可在终端带环境变量启动主程序（宽、高自动对齐到 4 的倍数，仅覆盖默认档；`open` 不一定会把环境变量传给 GUI app）：

```sh
APP="NFS Porsche 中文版.app"
NFS_WIDE_RES=3440x1440 "$APP/Contents/MacOS/nfspu" "$APP/Contents/Resources/game"   # 带鱼屏等自定义尺寸
NFS_WIDE_ASPECT=display "$APP/Contents/MacOS/nfspu" "$APP/Contents/Resources/game"  # 按屏幕可视比例、高 1600
NFS_WIDE=0 "$APP/Contents/MacOS/nfspu" "$APP/Contents/Resources/game"               # 回退官方原始 856×480
```
- **主菜单固定 4:3**（640×480，左右留黑边）：这是原版前端布局的固有限制，本分支未改动。
- 按 **Cmd+F** 切换全屏；若高分辨率下帧率不足，可按 **Cmd+L** 锁 60 FPS 或调低宽屏档尺寸。

## 画质增强（MetalFX + 后处理）

`runtime/metal.m` 在 Glide → Metal 的渲染链中内置了四阶段画质增强，默认全开：

1. **4× MSAA**：离屏 Color + Depth32Float 以 4× 多重采样渲染并 resolve，消除几何边缘锯齿；
2. **后处理**：基于深度的 SSAO 接触阴影、双级高光 Bloom、ACES 电影色调映射与轻度色彩分级（保留原作黄昏色调，不洗白）；
3. **MetalFX 空间超分**：`MTLFXSpatialScaler`（perceptual）把内部分辨率重建到目标输出分辨率，不需要运动矢量，兼容自研 Glide 翻译管线；
4. **高分辨率收尾**：CAS 自适应锐化、轻微暗角与细颗粒，最后叠加独立的 HUD 位图（文字保持锐利）。

- 默认内部渲染比例 **0.85**（如输出 2560×1600 时内部 2176×1360，再经 MetalFX 重建到 2560×1600），实测 Apple M4 / macOS 27.3 稳定 60 FPS、GPU 占用约 44%。`NFS_RENDER_SCALE` 可调整内部比例（有效范围 `>0.4` 且 `≤1.0`，超出则取 0.85 / 1.0），**仅在 `NFS_ENHANCE=2` 时生效**：调低更省 GPU、调高更锐利。
- `NFS_ENHANCE` 档位：`2` 全开（默认，HUD 显示 `Glide 3 → Metal FX`）、`1` 仅 4× MSAA + 后处理、原生全分辨率输出（`Glide 3 → Metal HD`）、`0` 完全关闭回到原始管线（`Glide 3 → Metal`）。环境变量**只在启动时读取一次**；运行中想切换请按 **Cmd+E**，循环顺序为 全开 → 原始 → 原生 → 全开。
- 调整方法（两种）：
  1. 游戏内随时按 **Cmd+E**，HUD 左上角标题即时显示当前档位，无需重启；
  2. 终端带环境变量启动主程序（`open` 或 Finder 双击不会传递环境变量）：

```sh
APP="/Applications/NFS Porsche 中文版.app"
NFS_ENHANCE=2 NFS_RENDER_SCALE=1.0 "$APP/Contents/MacOS/nfspu"  # M3/M4 拉满内部渲染
NFS_ENHANCE=1 "$APP/Contents/MacOS/nfspu"                         # 原生全分辨率 + MSAA/后处理
NFS_ENHANCE=0 "$APP/Contents/MacOS/nfspu"                         # 完全关闭增强
NFS_ENHANCE=2 NFS_RENDER_SCALE=0.65 "$APP/Contents/MacOS/nfspu"  # M1/M2 省 GPU
```

- **系统与图形 API 要求**：Apple Silicon（M1 及更新）、**macOS 13.0 或更新**、**Metal 3 + MetalFX**（`MTLFXSpatialScaler` 自 macOS 13 提供，二进制强链接 `MetalFX.framework`；**不需要 Metal 4 或 macOS 26/27**，也没有使用 Metal 4 专属的时序超分/帧插值 API）。若设备不支持空间超分，会自动退回双线性放大而不影响启动。M1/M2 建议菜单选 1280×720～1920×1080 或降低 `NFS_RENDER_SCALE`；M3/M4/M5 可直接全开 2560×1600 + 0.85～1.0。

## 快捷键

| 快捷键 | 功能 |
|---|---|
| Cmd+J | 显示 / 隐藏性能监视浮层 |
| Cmd+L | 开关 60 FPS 锁帧 |
| Cmd+F | 切换全屏 |
| Cmd+E | 画质增强三档切换（全开 / 原生 / 原始） |

其余按键、键鼠与手柄映射均在游戏内「控制」菜单中自定义。

## 实现原理

```
Porsche.exe / nfs5.exe  ──►  discover.py  ──►  lift.py / gen.py  ──►  C  ──►  clang (arm64)
   (x86 代码)                (函数识别)         (x86 → C 翻译)                     │
                                                                                   ▼
                    runtime/：Win32 API、DirectInput、DirectSound、Glide → Metal、SDL3
```

- **`recomp/`**：静态重编译器。识别全部函数后逐条翻译 x86 指令；x87 浮点用 double 模拟，
  通过 FPU 的 64 位整数读写保持精确，CPU 标志位惰性计算；补丁 DLL 与 Glide 驱动同样重编译。
  `recomp/tests/` 用 Unicorn 对照验证（8322 个函数中 8132 个完全一致，详见 `docs/FINDINGS.md`）。
- **`runtime/`**：替代 Windows 的原生环境。SDL3 负责窗口、输入与手柄震动；
  Glide 3 由 Metal 实现，按渲染状态批处理与专用管线绘制；DirectSound 按输出设备采样率（48 kHz）混音。
- **`tools/zh/`**：本分支的汉化工具链，包含词典、FNTF 点阵字形扩充、字符串读取器补丁与成品打包脚本。

## 状态与已知问题

- 菜单、比赛（快速比赛 / 淘汰赛 / Evolution）、驾驶舱视角、回放与存档均可运行；并非所有赛道和模式都已完整通关测试。
- 上游已知：主菜单影片窗口与赛道地图图片处可能出现细光线。
- 本分支按约定不汉化比赛场景文字（HUD / NPC 名 / 暂停菜单等），以换取界面汉化的稳定性。
- 手柄震动为双马达近似，不等同于原版带方向性的力反馈效果。

## 致谢

- 上游移植：[RazoBoyOne/nfs-pu-port](https://github.com/RazoBoyOne/nfs-pu-port)（v1.1.1）
- 游戏补丁 1.06：Verok / Verokster
- 依赖库：SDL3、capstone、pefile
