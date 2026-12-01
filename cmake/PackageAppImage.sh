#!/usr/bin/env bash
set -euo pipefail

build=$1
output=$2
appdir="$PWD/AppDir"
export APPIMAGE_EXTRACT_AND_RUN=1
export OUTPUT="$output"

DESTDIR="$appdir" cmake --install "$build" --prefix /usr
desktop="$appdir/usr/share/applications/nightreader.desktop"
sed -i 's|^Exec=.*|Exec=nightreader %F|' "$desktop"
desktop-file-validate "$desktop"

qt_plugins="$(pkg-config --variable=libdir Qt6Core)/qt6/plugins/platforms"
mkdir -p "$appdir/usr/plugins/platforms"
cp "$qt_plugins"/{libqxcb,libqoffscreen}.so "$appdir/usr/plugins/platforms/"
printf '[Paths]\nPrefix = ..\nPlugins = plugins\n' > "$appdir/usr/bin/qt.conf"

linuxdeploy="$PWD/linuxdeploy-x86_64.AppImage"
curl --fail --silent --show-error --location --retry 3 -o "$linuxdeploy" \
    https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage
printf 'c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d  %s\n' "$linuxdeploy" | sha256sum -c
chmod +x "$linuxdeploy"
"$linuxdeploy" --appdir "$appdir" --desktop-file "$desktop" \
    --icon-file "$appdir/usr/share/icons/hicolor/128x128/apps/nightreader.png" \
    --deploy-deps-only "$appdir/usr/bin/nightreader" \
    --deploy-deps-only "$appdir/usr/plugins/platforms" --output appimage
