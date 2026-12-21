#!/usr/bin/env bash
set -euo pipefail

APP_SRC="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd -- "$APP_SRC/../.." && pwd)"
OUT_DIR="$PROJECT_DIR/artifacts/macos-app"
APP_BUNDLE="$OUT_DIR/Deck Micro.app"
CONTENTS="$APP_BUNDLE/Contents"
MACOS_DIR="$CONTENTS/MacOS"
RES_DIR="$CONTENTS/Resources"
ICONSET_DIR="$OUT_DIR/AppIcon.iconset"

INSTALL=0
if [[ "${1:-}" == "--install" ]]; then
    INSTALL=1
fi

rm -rf "$APP_BUNDLE" "$ICONSET_DIR"
mkdir -p "$MACOS_DIR" "$RES_DIR"

echo "Generating app icon..."
swift "$APP_SRC/generate_icon.swift" "$ICONSET_DIR"
iconutil -c icns "$ICONSET_DIR" -o "$RES_DIR/AppIcon.icns"
rm -rf "$ICONSET_DIR"

echo "Compiling Deck Micro..."
swiftc \
    -swift-version 5 \
    -O \
    -framework AppKit \
    -framework Foundation \
    "$APP_SRC/Sources/AppConfig.swift" \
    "$APP_SRC/Sources/SerialPort.swift" \
    "$APP_SRC/Sources/DeckClient.swift" \
    "$APP_SRC/Sources/StatusWindowController.swift" \
    "$APP_SRC/Sources/main.swift" \
    -o "$MACOS_DIR/DeckMicro"

cat > "$CONTENTS/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleDevelopmentRegion</key>
  <string>en</string>
  <key>CFBundleExecutable</key>
  <string>DeckMicro</string>
  <key>CFBundleIconFile</key>
  <string>AppIcon</string>
  <key>CFBundleIdentifier</key>
  <string>au.bespoke.cyd.deckmicro</string>
  <key>CFBundleInfoDictionaryVersion</key>
  <string>6.0</string>
  <key>CFBundleName</key>
  <string>Deck Micro</string>
  <key>CFBundleDisplayName</key>
  <string>Deck Micro</string>
  <key>CFBundlePackageType</key>
  <string>APPL</string>
  <key>CFBundleShortVersionString</key>
  <string>0.1.0</string>
  <key>CFBundleVersion</key>
  <string>1</string>
  <key>LSMinimumSystemVersion</key>
  <string>13.0</string>
  <key>NSHighResolutionCapable</key>
  <true/>
</dict>
</plist>
PLIST

echo "Signing bundle (ad-hoc)..."
codesign --force --deep --sign - "$APP_BUNDLE"
codesign --verify --deep --strict "$APP_BUNDLE"
echo "Built: $APP_BUNDLE"

if [[ "$INSTALL" -eq 1 ]]; then
    DEST="/Applications/Deck Micro.app"
    echo "Installing to $DEST..."
    rm -rf "$DEST"
    ditto "$APP_BUNDLE" "$DEST"
    codesign --verify --deep --strict "$DEST"
    echo "Installed: $DEST"
fi
