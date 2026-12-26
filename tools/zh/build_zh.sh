#!/bin/sh
# Build the Chinese-localized macOS app.
#
# Prerequisites: the Verok 1.06 game files, an English "NFS Porsche.app" in
# ../output (or NFS_ZH_SRC_APP), and generated C in build/gen_nfs5.
#   FULL=1   re-run the full x86->C recompilation with the Chinese reader patch
#   JOBS=n   parallel compile jobs (default 12)
#   PY_ZH    Python 3 with Pillow installed (default: python3)
#   ASPECT   widescreen display aspect baked into the app's Info.plist, e.g.
#            ./tools/zh/build_zh.sh 16:9  or  NFS_ZH_ASPECT=1.7778 ...
#            The app starts directly in that wide mode (NFS_WIDE_FORCE=1).
#            (auto/default: follow the current display dynamically)
#   NFS_ZH_SRC_APP / NFS_ZH_DST_APP / NFS_ZH_BIN / NFS_ZH_FONT  override paths
set -e
cd "$(dirname "$0")/../.."
. tools/build_env.sh
PY=${PY:-tools/venv/bin/python}
PY_ZH=${PY_ZH:-python3}
CFLAGS="-O2 -frounding-math -ffp-contract=off -Wall -Wno-unused-label -Wno-unused-variable -Wno-unused-function"

if [ "$#" -gt 0 ] && [ -z "${NFS_ZH_ASPECT:-}" ]; then
  NFS_ZH_ASPECT="$1"
fi
export NFS_ZH_ASPECT

if [ "${FULL:-0}" = 1 ]; then
  NFS_ZH=1 JOBS=${JOBS:-12} ./recomp/build_nfs5.sh
else
  [ -f build/gen_nfs5/funcs_060.c ] || {
    echo "build/gen_nfs5/funcs_060.c missing: run FULL=1 ./tools/zh/build_zh.sh first" >&2
    exit 1
  }
  "$PY_ZH" tools/zh/patch_gen.py build/gen_nfs5/funcs_060.c
  clang $CFLAGS -c -I recomp/include -I build/gen_nfs5 \
    -o build/obj_nfs5/funcs_060.o build/gen_nfs5/funcs_060.c
  JOBS=${JOBS:-12} runtime/build.sh
fi

"$PY_ZH" tools/zh/build_zh_game.py
