#!/bin/sh
# ビルド済みの src/hengband から AppImage を作る。
#
# 使い方: build-appimage.sh <app-id> [出力先ディレクトリ]
#   <app-id>  io.github.sikabane_works.Bakabakaband (日本語版) または
#             io.github.sikabane_works.BakabakabandEn (英語版)
#
# リポジトリのトップで、configure と make を済ませてから実行する。
# 共有ライブラリの同梱には linuxdeploy と linuxdeploy-plugin-appimage を、RUNPATH の設定には patchelf を使う。
# PATH に無ければ、環境変数 LINUXDEPLOY に linuxdeploy (AppImage 版) のパスを渡す。
set -eu

if [ $# -lt 1 ] || [ $# -gt 2 ]; then
    echo "usage: $0 <app-id> [output-dir]" >&2
    exit 2
fi

app_id=$1
outdir=$(mkdir -p "${2:-.}" && cd "${2:-.}" && pwd)
pkgdir=$(cd "$(dirname "$0")" && pwd)
linuxdeploy=${LINUXDEPLOY:-linuxdeploy}
# 後でディレクトリを移るので、スラッシュを含む相対パスは絶対パスにする (スラッシュの無いコマンド名は PATH から探す)
case "$linuxdeploy" in
/*) ;;
*/*) linuxdeploy="$(cd "$(dirname "$linuxdeploy")" && pwd)/$(basename "$linuxdeploy")" ;;
esac

case "$app_id" in
io.github.sikabane_works.Bakabakaband) name=Bakabakaband ;;
io.github.sikabane_works.BakabakabandEn) name=Bakabakaband-en ;;
*)
    echo "$0: unknown app-id: $app_id" >&2
    exit 2
    ;;
esac

version=$(sed -n 's/^AC_INIT(bakabakaband, *\([^)]*\))/\1/p' configure.ac)
arch=$(uname -m)
appdir="build-appimage/$app_id.AppDir"

rm -rf "$appdir"
sh "$pkgdir/install-tree.sh" "$appdir/usr" "$app_id"
# linuxdeploy は usr/bin のファイルをすべて ELF として扱い、シェルスクリプトがあると失敗する。
# AppImage では起動スクリプトを AppRun として置き、usr/bin は使わない
rm -rf "$appdir/usr/bin"
# 本体は usr/libexec/bakabakaband に置くので、linuxdeploy が usr/lib に同梱したライブラリを探せるよう RUNPATH を設定する
# (linuxdeploy は usr/bin の外の実行ファイルには設定しない)
patchelf --set-rpath '$ORIGIN/../../lib' "$appdir/usr/libexec/bakabakaband/bakabakaband"

# linuxdeploy は --icon-file のファイル名を .desktop の Icon= と照らし合わせる
icon="build-appimage/$app_id.png"
cp "$pkgdir/bakabakaband.png" "$icon"

cd "$(dirname "$appdir")"
appdir_name=$(basename "$appdir")
ARCH=$arch OUTPUT="$outdir/$name-$version-$arch.AppImage" "$linuxdeploy" \
    --appdir "$appdir_name" \
    --executable "$appdir_name/usr/libexec/bakabakaband/bakabakaband" \
    --desktop-file "$appdir_name/usr/share/applications/$app_id.desktop" \
    --icon-file "$app_id.png" \
    --custom-apprun "$pkgdir/bakabakaband-launcher.sh" \
    --output appimage
