<#
.SYNOPSIS
    Original32 (32x32 タイルセット) をリリース配布物向けに取得する。

.DESCRIPTION
    CC0 1.0 で提供される original32.png とその付属文書 (LICENSE / README) を、
    hengband/hengband.xtra の固定 commit からダウンロードして lib/xtra/graf/ へ配置する。
    各ファイルは SHA-256 で照合し、不一致ならビルドを失敗させる。既に正しいファイルが
    あればダウンロードを省く (冪等)。

    これらのファイルはリポジトリにコミットせず、リリースビルド時にのみ取得する
    (git 履歴を肥大させないため)。上流の方針と同じく lib/xtra/graf/Makefile.am の
    配布・インストール対象にも加えない。

.NOTES
    このファイルは UTF-8 (BOM 付き) で保存すること。
    BOM を外すと Windows PowerShell 5.1 が CP932 として読むため、日本語のメッセージが
    文字化けして構文エラーになる (Build-Windows-Release-Package.ps1 と同じ理由)。

.EXAMPLE
    .\tools\release\fetch-original32-tiles.ps1
#>
Param(
    # 配置先ディレクトリ (既定: リポジトリルートの lib/xtra/graf)
    [string]$Destination
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

# 取得元: hengband/hengband.xtra の固定 commit (再現性のため SHA を直書きする)
$commit = '7b37122f76bdde07ae39b97b923c0d0a49a35ad8'
$baseUrl = "https://raw.githubusercontent.com/hengband/hengband.xtra/$commit/graf"

# 取得するファイルと期待する SHA-256。
# 値は当該 commit の実ファイルから算出したもの。README 記載のハッシュは旧版のもので
# 現物と一致しないため使わない。
$files = @(
    @{ Name = 'original32.png';         Sha256 = '99ebcc82619294a4524be3c7c298c87e64b05c8359a5d4e3369312ae15515553' },
    @{ Name = 'original32.LICENSE.txt'; Sha256 = '186e4cb575e306b01d0594c43cb8533609d7f79b13a5f6fc20c39986a2146e00' },
    @{ Name = 'original32.README.txt';  Sha256 = '28bce531b883354b3dc4e7ec13cbc9ba26ccc06351d499b687e7ac0f732ece62' }
)

if (-not $Destination) {
    # カレントディレクトリに依存しないよう、スクリプトの位置からリポジトリルートを求める
    $repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
    $Destination = Join-Path $repoRoot 'lib\xtra\graf'
}
if (-not (Test-Path -LiteralPath $Destination -PathType Container)) {
    throw "配置先ディレクトリがありません: $Destination"
}

function Test-ExpectedHash ($path, $expected) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        return $false
    }
    $actual = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    return ($actual -ieq $expected)
}

foreach ($file in $files) {
    $target = Join-Path $Destination $file.Name
    if (Test-ExpectedHash $target $file.Sha256) {
        Write-Host "既に最新: $($file.Name) (ダウンロードを省略)"
        continue
    }

    $url = "$baseUrl/$($file.Name)"
    Write-Host "ダウンロード: $url"
    Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $target

    if (-not (Test-ExpectedHash $target $file.Sha256)) {
        $actual = (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash
        Remove-Item -LiteralPath $target -Force -ErrorAction SilentlyContinue
        throw "SHA-256 が一致しません: $($file.Name)`n  期待: $($file.Sha256)`n  実際: $actual"
    }
    Write-Host "照合 OK: $($file.Name)"
}

Write-Host 'Original32 タイルの取得が完了しました。'
