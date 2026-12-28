#!/bin/bash
# Signs, notarises and checks the Mac app as a disk image in ../dist. Publishes nothing. Expects a finished build in build/.
set -euo pipefail
cd "$(dirname "$0")/.."; NAME="Audio by Fintonlabs"
die() { echo "FAILED: $*" >&2; exit 1; }
[ -z "$(git status --porcelain)" ] || die "working tree is dirty"
VER=$(sed -nE 's/^project\([A-Za-z]+ VERSION ([0-9.]+).*/\1/p' CMakeLists.txt); APP="build/Installer_artefacts/Release/$NAME.app"
[ "$(python3 -c 'import json; print(json.load(open("products.json"))["app"]["version"])')" = "$VER" ] || die "products.json names another app version"
[ "$(defaults read "$PWD/$APP/Contents/Info.plist" CFBundleShortVersionString)" = "$VER" ] || die "the build is another version"
[ -z "$(find src assets CMakeLists.txt third_party -newer "$APP/Contents/MacOS/$NAME" -type f)" ] || die "the build is older than its source"
[ "$(lipo -archs "$APP/Contents/MacOS/$NAME" | tr ' ' '\n' | sort | xargs)" = "arm64 x86_64" ] || die "not universal"
! strings -a "$APP/Contents/MacOS/$NAME" | grep "/Users/$(id -un)" >/dev/null || die "the build names a folder on this Mac"
ID=$(security find-identity -v -p codesigning | sed -nE 's/.*"(Developer ID Application: .*)"/\1/p' | head -1); [ -n "$ID" ] || die "no Developer ID certificate"
W=$(mktemp -d); M="$W/mnt"; mkdir -p "$W/stage" "$M" ../dist; trap 'hdiutil detach -quiet "$M" 2>/dev/null || hdiutil detach -force -quiet "$M" 2>/dev/null || true; /bin/rm -rf "$W"' EXIT
notarise() { local o; o=$(xcrun notarytool submit "$1" --keychain-profile notarytool --wait </dev/null 2>&1) || { echo "$o"; die notarytool; }; grep -q 'status: Accepted' <<<"$o" || { echo "$o"; die "Apple rejected $1"; }; }
B="$W/stage/$NAME.app"; ditto "$APP" "$B"; xattr -cr "$B"
codesign --force --options runtime --timestamp --sign "$ID" "$B"; codesign --verify --strict --deep "$B"
ditto -c -k --keepParent "$B" "$W/a.zip"; notarise "$W/a.zip"; xcrun stapler staple -q "$B"
DMG="$PWD/../dist/Audio-by-Fintonlabs-$VER-macOS.dmg"; /bin/rm -f "$DMG"
hdiutil create -quiet -volname "$NAME $VER" -srcfolder "$W/stage" -format UDZO "$DMG"
codesign --timestamp --sign "$ID" "$DMG"; notarise "$DMG"; xcrun stapler staple -q "$DMG"
cp "$DMG" "$W/q.dmg"; xattr -w com.apple.quarantine "0083;00000000;Safari;" "$W/q.dmg" # as a browser would leave it
spctl -a -vv -t open --context context:primary-signature "$W/q.dmg" 2>&1 | grep 'source=Notarized Developer ID' >/dev/null || die "Gatekeeper rejects the image"
hdiutil attach -quiet -nobrowse -readonly -mountpoint "$M" "$W/q.dmg"
spctl -a -vv -t exec "$M/$NAME.app" 2>&1 | grep 'source=Notarized Developer ID' >/dev/null || die "Gatekeeper rejects the app"
xcrun stapler validate -q "$M/$NAME.app"; git rev-parse HEAD > "$DMG.commit"
echo "OK $DMG $(du -h "$DMG" | cut -f1)"
