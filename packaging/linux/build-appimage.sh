#!/usr/bin/env bash
# Builds FlipX-<version>-x86_64.AppImage from a configured+built release tree.
#   packaging/linux/build-appimage.sh build/linux-release
# Uses linuxdeploy + its Qt plugin (downloaded to the build dir on first use,
# pinned by version). Requires FUSE or APPIMAGE_EXTRACT_AND_RUN=1.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
SOURCE_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
BUILD_DIR="$(cd "${1:?usage: build-appimage.sh <build-dir>}" && pwd)"
APPDIR="$BUILD_DIR/AppDir"
TOOLS="$BUILD_DIR/appimage-tools"
LINUXDEPLOY_VERSION="1-alpha-20250213-2"
LINUXDEPLOY_QT_VERSION="1-alpha-20250213-1" # the Qt plugin is tagged separately
mkdir -p "$TOOLS"

fetch() { # url dest
  [ -x "$2" ] || { curl -fL --retry 3 -o "$2" "$1"; chmod +x "$2"; }
}
fetch "https://github.com/linuxdeploy/linuxdeploy/releases/download/$LINUXDEPLOY_VERSION/linuxdeploy-x86_64.AppImage" \
      "$TOOLS/linuxdeploy-x86_64.AppImage"
fetch "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/$LINUXDEPLOY_QT_VERSION/linuxdeploy-plugin-qt-x86_64.AppImage" \
      "$TOOLS/linuxdeploy-plugin-qt-x86_64.AppImage"

rm -rf "$APPDIR"
DESTDIR="$APPDIR" cmake --install "$BUILD_DIR" --prefix /usr

# FlipX only uses the SQLite driver. linuxdeploy-plugin-qt bundles every SQL
# driver in the Qt installation and fails on those whose client libraries are
# not installed (Mimer, ODBC, PostgreSQL, MySQL). Drop them from the AppDir and
# hide them in the Qt installation while linuxdeploy runs; they are put back
# when this script exits.
find "$APPDIR/usr/plugins/sqldrivers" -name 'libqsql*.so' ! -name 'libqsqlite.so' -delete 2>/dev/null || true
QMAKE_BIN="${QMAKE:-$(command -v qmake6 || command -v qmake || true)}"
if [ -n "$QMAKE_BIN" ]; then
  QT_SQLDRIVERS="$("$QMAKE_BIN" -query QT_INSTALL_PLUGINS)/sqldrivers"
  HIDDEN="$BUILD_DIR/appimage-hidden-sqldrivers"
  if [ -d "$QT_SQLDRIVERS" ] && [ -w "$QT_SQLDRIVERS" ]; then
    mkdir -p "$HIDDEN"
    restore_sqldrivers() { mv -f "$HIDDEN"/*.so "$QT_SQLDRIVERS"/ 2>/dev/null || true; }
    trap restore_sqldrivers EXIT
    find "$QT_SQLDRIVERS" -maxdepth 1 -name 'libqsql*.so' ! -name 'libqsqlite.so' -exec mv -f {} "$HIDDEN"/ \;
  fi
fi

# QML imports are already deployed into $APPDIR/usr/qml by `cmake --install`
# (qt_generate_deploy_qml_app_script). QML_SOURCES_PATHS is deliberately not
# set: the plugin's import scanner would fail on FlipX.Backend, a module the
# application registers from C++ at runtime and which has no qmldir.
export EXTRA_QT_MODULES="svg"
export LD_LIBRARY_PATH="$APPDIR/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export APPIMAGE_EXTRACT_AND_RUN=1
VERSION="$(awk '/^ *VERSION [0-9.]+$/ { print $2; exit }' "$SOURCE_DIR/CMakeLists.txt")"
export VERSION="${VERSION:-1.0.0}"

cd "$BUILD_DIR"
PATH="$TOOLS:$PATH" "$TOOLS/linuxdeploy-x86_64.AppImage" \
  --appdir "$APPDIR" \
  --desktop-file "$APPDIR/usr/share/applications/io.github.flipx.FlipX.desktop" \
  --icon-file "$APPDIR/usr/share/icons/hicolor/256x256/apps/io.github.flipx.FlipX.png" \
  --plugin qt \
  --output appimage
for f in FlipX*.AppImage; do
  [ "$f" = "FlipX-$VERSION-x86_64.AppImage" ] || mv -f "$f" "FlipX-$VERSION-x86_64.AppImage"
done
echo "AppImage written to $BUILD_DIR/FlipX-$VERSION-x86_64.AppImage"
