#!/usr/bin/env bash
# macOS package of a built LYNX.app, shipped as Scattah Studio.app (CFBundleName: Scattah Studio): ad-hoc signature (LYNX has no Apple Developer ID, so it is NOT notarized) and a
# compressed .dmg with the app and a link to /Applications (the read-me, licences and demo are inside the app, Contents/Resources/Extras).
#
# usage: scripts/package-macos.sh <LYNX.app> <label> <output folder> [Demo.lynx]
set -euo pipefail
cd "$(dirname "$0")/.."

APP="$1"; LABEL="$2"; OUTDIR="$3"; DEMO="${4:-}"
NAME="Scattah-Studio-$LABEL-macos-intel"
STAGE="$(mktemp -d)/Scattah Studio"
mkdir -p "$STAGE" "$OUTDIR"

ditto "$APP" "$STAGE/Scattah Studio.app"
# project files get their own icon (the mango in its ring) instead of the app's
cp resources/macos/ScattahProject.icns "$STAGE/Scattah Studio.app/Contents/Resources/"
for i in 0 1 2 3; do
    /usr/libexec/PlistBuddy -c "Set :CFBundleDocumentTypes:$i:CFBundleTypeIconFile ScattahProject" "$STAGE/Scattah Studio.app/Contents/Info.plist" 2>/dev/null || true
done
/usr/libexec/PlistBuddy -c "Set :CFBundleDocumentTypes:0:CFBundleTypeName Scattah Studio project" "$STAGE/Scattah Studio.app/Contents/Info.plist" 2>/dev/null || true
./scripts/fetch-onnxruntime.sh macos "$STAGE/Scattah Studio.app/Contents/Frameworks"
# 1.7.2: the .dmg shows only Scattah Studio and the Applications link; the demo project, the read-me, the licence and
# the third-party notices travel inside the app (Contents/Resources/Extras), so they are signed with it
EXTRAS="$STAGE/Scattah Studio.app/Contents/Resources/Extras"
mkdir -p "$EXTRAS"
[[ -n "$DEMO" && -f "$DEMO" ]] && cp "$DEMO" "$EXTRAS/Demo.lynx"
cp LICENSE "$EXTRAS/LICENSE.txt"
# third-party notices and licence texts, as in the Windows and Linux packages (round 190nk; 0.1.29's .dmg had LICENSE only)
cp THIRD_PARTY.md PRIVACY.md "$EXTRAS/"
./scripts/collect-licenses.sh "$EXTRAS/licenses"
cat > "$EXTRAS/Read me first.txt" <<'EOF'
Scattah Studio for macOS (Intel, macOS 11 or newer)

1. Drag Scattah Studio into the Applications folder.
2. Scattah Studio is not from the App Store, so macOS asks once before opening it:
     - Open Scattah Studio once, then go to System Settings > Privacy & Security and click "Open Anyway".
     - On older macOS: Control-click (or right-click) Scattah Studio in Applications, choose Open, then Open again.
   Or, in Terminal:   xattr -dr com.apple.quarantine "/Applications/Scattah Studio.app"
   After that it opens normally.
3. macOS asks for the microphone the first time you record.

Scattah Studio by Mohammed Osmani, built on LYNX SHARE by Ka1-S (https://github.com/Ka1-S/LYNX-SHARE), free software under the GNU
AGPL 3.0 (LICENSE.txt).
EOF

# ad-hoc signature over the whole bundle: Apple Silicon refuses to run unsigned code, and a consistent bundle
# signature turns "LYNX is damaged" into the normal "unidentified developer" prompt
# the Sk@H Music Engine's and Sk@H brain's helper programs (Contents/Helpers/ace and llm, cmake/SkahEngine.cmake and
# cmake/SkahBrain.cmake) are signed first, as nested code
for helper in "$STAGE/Scattah Studio.app/Contents/Helpers/ace/"* "$STAGE/Scattah Studio.app/Contents/Helpers/llm/"* "$STAGE/Scattah Studio.app/Contents/Helpers/voice/"*; do
    [[ -f "$helper" ]] && codesign --force --sign - "$helper"
done
codesign --force --deep --sign - "$STAGE/Scattah Studio.app"
codesign --verify --deep --strict "$STAGE/Scattah Studio.app"
ln -s /Applications "$STAGE/Applications"

rm -f "$OUTDIR/$NAME.dmg"
# hdiutil sometimes fails with "Resource busy" on CI runners (a transient lock on the image); retry a few times
for attempt in 1 2 3 4 5; do
    hdiutil create -volname "Scattah Studio $LABEL" -srcfolder "$STAGE" -fs HFS+ -format UDZO -imagekey zlib-level=9 -ov \
        "$OUTDIR/$NAME.dmg" && break
    [[ $attempt -lt 5 ]] || exit 1
    echo "hdiutil create failed (attempt $attempt), retrying"; sleep $((attempt * 10))
done
hdiutil verify "$OUTDIR/$NAME.dmg"
ls -la "$OUTDIR/$NAME.dmg"
