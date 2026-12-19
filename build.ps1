$ErrorActionPreference = "Stop"

$root = $PSScriptRoot
$gpp = "D:\software\Dev-Cpp\MinGW32\bin\g++.exe"
if (-not (Test-Path $gpp)) {
    $cmd = Get-Command g++ -ErrorAction SilentlyContinue
    if ($null -eq $cmd) {
        Write-Host "出错了，因为没有找到g++。可以试试安装 MinGW-w64 或编辑 build.ps1。" -ForegroundColor Red
        exit 1
    }
    $gpp = $cmd.Source
}

$gppDir = Split-Path -Parent $gpp
$env:PATH = "$gppDir;$env:PATH"

$src = Join-Path $root "PenguinToolbox.cpp"
$exe = Join-Path $root "PenguinToolbox.exe"

Write-Host "企鹅工具箱编译中......" -ForegroundColor Cyan
& $gpp -std=c++17 -O2 -static -static-libgcc -static-libstdc++ `
    -finput-charset=UTF-8 -fexec-charset=UTF-8 `
    -o $exe $src

if ($LASTEXITCODE -ne 0) {
    Write-Host "出错了，错误代码为 $LASTEXITCODE" -ForegroundColor Red
    exit $LASTEXITCODE
}

Write-Host "编译已完成喵！路径： $exe" -ForegroundColor Green
Write-Host "运行PenguinToolbox.exe即可，这是对企鹅事业的什么。？" -ForegroundColor Green
