#!/bin/sh
# AppImage・Flatpak 用の起動スクリプト。
#
# パッケージの中の lib は読み取り専用なので、ゲームが書き込むディレクトリ (save・bone・data・apex) だけを
# 利用者のデータディレクトリ ($XDG_DATA_HOME/<BAKABAKABAND_VARIANT>) に向けて本体を起動する。
# 設定やダンプを置くユーザーディレクトリは、通常のインストールと同じく ~/.angband 以下を使う。
#
# 配置は次を前提とする (<prefix> は AppImage では AppDir/usr、Flatpak では /app)。
#   <prefix>/bin/bakabakaband                     このスクリプト (AppImage では AppDir/AppRun)
#   <prefix>/libexec/bakabakaband/bakabakaband    本体
#   <prefix>/share/bakabakaband/lib               ゲームデータ
#   <prefix>/share/bakabakaband/variant           データディレクトリの名前 (bakabakaband または bakabakaband-en)
set -eu

here=$(dirname "$(readlink -f "$0")")
if [ -d "$here/usr/share/bakabakaband" ]; then
    # AppImage の AppRun として置いたとき
    prefix="$here/usr"
else
    prefix=$(dirname "$here")
fi
binary="$prefix/libexec/bakabakaband/bakabakaband"
libdir="$prefix/share/bakabakaband/lib"

if [ -z "${BAKABAKABAND_VARIANT:-}" ]; then
    BAKABAKABAND_VARIANT=$(cat "$prefix/share/bakabakaband/variant" 2>/dev/null || echo bakabakaband)
fi

if [ -z "${HOME:-}" ]; then
    echo "bakabakaband: HOME is not set." >&2
    exit 1
fi

vardir="${BAKABAKABAND_VAR_DIR:-${XDG_DATA_HOME:-$HOME/.local/share}/$BAKABAKABAND_VARIANT}"
for d in save bone data apex; do
    mkdir -p "$vardir/$d"
done

# スコアの初期ファイルを、まだ無ければ置く
for f in "$libdir"/apex/*; do
    [ -f "$f" ] || continue
    [ -e "$vardir/apex/${f##*/}" ] || cp "$f" "$vardir/apex/"
done

export ANGBAND_PATH="$libdir/"
exec "$binary" \
    "-ds=$vardir/save" \
    "-db=$vardir/bone" \
    "-dd=$vardir/data" \
    "-da=$vardir/apex" \
    "$@"
