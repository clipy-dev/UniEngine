# UniEngine 啟動腳本（Windows）：第一次執行時自動下載 Zig 並編譯 uni.exe
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$Root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$Uni  = Join-Path $Root '.uni'
$ZigDir = Join-Path $Uni 'zig'
$Zig = Join-Path $ZigDir 'zig.exe'

# ---- Zig（固定版本 + SHA-256 驗證）----
$ZigVersion = '0.17.1'
if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') {
    $ZigUrl = 'https://files.pythonhosted.org/packages/70/34/a1d775ceaf325b08c3aca909865e057919d0fe1355e2b59081500ef230a1/ziglang-0.17.1-py3-none-win_arm64.whl'
    $ZigSha = '27a8da5f8eaa0e76ebbc7c2594130ed4646c1101ada2ce0aa86fe580c74154b9'
} else {
    $ZigUrl = 'https://files.pythonhosted.org/packages/c8/6c/2013114fa780f0cf490cdc98bdd5bf7dce706a5dbd86e50ec4132cf7d4b1/ziglang-0.17.1-py3-none-win_amd64.whl'
    $ZigSha = '69c3dfc3aff6a297ec4017aa904782c0e450eb988982d7f675d83edce27526fb'
}

if (-not (Test-Path $Zig)) {
    Write-Host "==> 第一次使用：下載 Zig $ZigVersion 編譯器（約 100MB，只需要一次）" -ForegroundColor Green
    $Dl = Join-Path $Uni 'download'
    New-Item -ItemType Directory -Force -Path $Dl | Out-Null
    $Zip = Join-Path $Dl 'zig.zip'
    Invoke-WebRequest -Uri $ZigUrl -OutFile $Zip -UseBasicParsing
    $Hash = (Get-FileHash -Algorithm SHA256 $Zip).Hash.ToLower()
    if ($Hash -ne $ZigSha) { Remove-Item $Zip; throw "Zig 下載檔案的 SHA-256 不符（$Hash），已刪除，請重試" }
    Write-Host '==> 解壓縮…' -ForegroundColor Green
    $Tmp = Join-Path $Dl 'zig-extract'
    if (Test-Path $Tmp) { Remove-Item -Recurse -Force $Tmp }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [System.IO.Compression.ZipFile]::ExtractToDirectory($Zip, $Tmp)
    if (Test-Path $ZigDir) { Remove-Item -Recurse -Force $ZigDir }
    Move-Item (Join-Path $Tmp 'ziglang') $ZigDir
    Remove-Item -Recurse -Force $Tmp, $Zip
}

# ---- 編譯 uni.exe（原始碼有更新時自動重編）----
$Bin = Join-Path $Uni 'bin'
$Exe = Join-Path $Bin 'uni.exe'
$Sources = @(Get-ChildItem (Join-Path $Root 'tools\uni') -File) + @(Get-Item (Join-Path $Root 'engine\uni\core\pak_format.h'))
$Stale = -not (Test-Path $Exe)
if (-not $Stale) {
    $ExeTime = (Get-Item $Exe).LastWriteTimeUtc
    foreach ($s in $Sources) { if ($s.LastWriteTimeUtc -gt $ExeTime) { $Stale = $true; break } }
}
if ($Stale) {
    Write-Host '==> 編譯 uni 命令列工具' -ForegroundColor Green
    $Obj = Join-Path $Uni 'cli-obj'
    New-Item -ItemType Directory -Force -Path $Bin, $Obj | Out-Null
    $Inc = @('-I', "$Root\engine", '-I', "$Root\third_party\micro-ecc", '-I', "$Root\third_party\stb")
    & $Zig cc -O2 -w @Inc -c "$Root\third_party\micro-ecc\uECC.c" -o "$Obj\uECC.o"; if ($LASTEXITCODE) { exit 1 }
    & $Zig cc -O2 -w @Inc -c "$Root\tools\uni\stb_zlib.c" -o "$Obj\stb_zlib.o"; if ($LASTEXITCODE) { exit 1 }
    $Cpp = Get-ChildItem (Join-Path $Root 'tools\uni') -Filter *.cpp | ForEach-Object { $_.FullName }
    & $Zig c++ -std=c++20 -O2 @Inc @Cpp "$Obj\uECC.o" "$Obj\stb_zlib.o" -lbcrypt -o $Exe; if ($LASTEXITCODE) { exit 1 }
}
