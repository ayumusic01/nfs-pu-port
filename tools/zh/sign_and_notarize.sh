#!/bin/sh
# Sign and notarize the Chinese-localized DMG so it opens on another Mac
# without the "unidentified developer" Gatekeeper warning.
#
# Requirements (Apple Developer Program, paid membership):
#   - "Developer ID Application" certificate installed in this Mac's Keychain
#     (download the .p12 from developer.apple.com and double-click to import)
#   - App Store Connect API Key (.p8 file, key ID, issuer ID) with Developer role
#
# Usage:
#   SIGN_ID="Developer ID Application: Your Name (TEAMID)" \
#   ASC_KEY_ID=XXXXXXXXXX \
#   ASC_ISSUER_ID=XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX \
#   ASC_P8=/path/to/AuthKey_XXXXXXXXXX.p8 \
#   ./tools/zh/sign_and_notarize.sh [input.dmg] [output.dmg]
#
# Optional: ENTITLEMENTS=/path/to/entitlements.plist is passed to codesign
# (only needed if the hardened runtime breaks the game; see README).
set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
WORKSPACE=$(dirname "$ROOT")
IN=${1:-"$WORKSPACE/NFS Porsche 中文版.dmg"}
OUT=${2:-"$WORKSPACE/NFS Porsche 中文版-已签名.dmg"}
APPNAME="NFS Porsche 中文版.app"

: "${SIGN_ID:?set SIGN_ID to your 'Developer ID Application' certificate name}"
: "${ASC_KEY_ID:?set ASC_KEY_ID (App Store Connect API Key ID)}"
: "${ASC_ISSUER_ID:?set ASC_ISSUER_ID}"
: "${ASC_P8:?set ASC_P8 to the path of your AuthKey_*.p8 file}"

[ -f "$IN" ] || { echo "input DMG not found: $IN" >&2; exit 1; }
[ -f "$ASC_P8" ] || { echo "API key file not found: $ASC_P8" >&2; exit 1; }
security find-identity -v -p codesigning | grep -F "$SIGN_ID" >/dev/null || {
  echo "signing identity not found in Keychain: $SIGN_ID" >&2; exit 1;
}

TMP=$(mktemp -d "${TMPDIR:-/tmp}/nfs_notarize.XXXXXX")
MNT=""
cleanup() {
  [ -z "$MNT" ] || hdiutil detach "$MNT" >/dev/null 2>&1 || true
  rm -rf "$TMP"
}
trap cleanup EXIT INT TERM

echo "==> Mounting $IN"
MNT=$(hdiutil attach -readonly -nobrowse "$IN" | awk -F'\t' '/\/Volumes\//{print $NF}' | tail -1)
[ -d "$MNT/$APPNAME" ] || { echo "app not found in DMG: $MNT/$APPNAME" >&2; exit 1; }
cp -R "$MNT/$APPNAME" "$TMP/"
hdiutil detach "$MNT" >/dev/null; MNT=""

APP="$TMP/$APPNAME"
xattr -cr "$APP" || true

echo "==> Signing app bundle with Developer ID"
# --deep covers the bundled libSDL3.0.dylib; --options=runtime enables Hardened Runtime.
if [ -n "${ENTITLEMENTS:-}" ]; then
  codesign --force --deep --options=runtime --timestamp \
    --entitlements "$ENTITLEMENTS" --sign "$SIGN_ID" "$APP"
else
  codesign --force --deep --options=runtime --timestamp --sign "$SIGN_ID" "$APP"
fi
codesign --verify --deep --strict --verbose=2 "$APP"

echo "==> Recreating DMG"
ln -s /Applications "$TMP/Applications"
hdiutil create -volname "NFS Porsche 中文版" -srcfolder "$TMP" -ov \
  -format UDBZ -imagekey bzip2-level=9 "$OUT"
codesign --force --timestamp --sign "$SIGN_ID" "$OUT"

echo "==> Submitting for notarization"
xcrun notarytool submit "$OUT" \
  --key-id "$ASC_KEY_ID" --issuer "$ASC_ISSUER_ID" --private-key "$ASC_P8" --wait

echo "==> Stapling notarization ticket"
xcrun stapler staple "$OUT"
xcrun stapler validate "$OUT"
spctl -a -t open --context context:primary-signature -v "$OUT"
hdiutil verify "$OUT"

echo "==> Done: $OUT"
