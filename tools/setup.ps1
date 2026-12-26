# Sets up everything to build and test, without Visual Studio, all inside .tools (nothing is installed system-wide).
#   powershell -ExecutionPolicy Bypass -File tools\setup.ps1              compiler, CMake, SDL3, Python packages
#   powershell -ExecutionPolicy Bypass -File tools\setup.ps1 -Ghidra      also Ghidra and a JDK (about 2 GB), for reading the original code
#   powershell -ExecutionPolicy Bypass -File tools\setup.ps1 -WinUAE      also WinUAE, for comparing with the running original
# Needs uv (https://docs.astral.sh/uv/) or Python 3.12 or newer. Running it again only fetches what is missing.
param([switch]$Ghidra, [switch]$WinUAE)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'  # otherwise Invoke-WebRequest is very slow
$root = Split-Path $PSScriptRoot
$tools = Join-Path $root '.tools'
New-Item -ItemType Directory -Force $tools | Out-Null

function Get-Package([string]$Name, [string]$Url, [string]$Sha256) {
    $target = Join-Path $tools $Name
    if (Test-Path $target) { Write-Host "$Name is already there"; return }
    $part = "$target.part"
    if (Test-Path $part) { throw "$part is left over from an interrupted run, please remove it and start again" }
    New-Item -ItemType Directory $part | Out-Null
    $zip = Join-Path $part 'package.zip'
    Write-Host "Loading $Url"
    Invoke-WebRequest -UseBasicParsing -Uri $Url -OutFile $zip
    if ((Get-FileHash $zip -Algorithm SHA256).Hash -ne $Sha256) { throw "$Name has the wrong checksum: $zip" }
    & (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $zip -C $part
    if ($LASTEXITCODE -ne 0) { throw "$Name could not be unpacked" }
    Remove-Item -LiteralPath $zip
    Move-Item $part $target
}

$python = Join-Path $tools 'venv\Scripts\python.exe'
$requirements = Join-Path $PSScriptRoot 'requirements.txt'
if (Get-Command uv -ErrorAction SilentlyContinue) {
    if (!(Test-Path $python)) { uv venv --python 3.12 (Join-Path $tools 'venv'); if ($LASTEXITCODE -ne 0) { throw 'uv venv failed' } }
    uv pip install --python $python -r $requirements
} else {
    if (!(Test-Path $python)) {
        python -c "import sys; sys.exit(sys.version_info < (3, 12))"
        if ($LASTEXITCODE -ne 0) { throw 'Python 3.12 or newer, or uv, is needed' }
        python -m venv (Join-Path $tools 'venv')
        if ($LASTEXITCODE -ne 0) { throw 'python -m venv failed' }
    }
    & $python -m pip install --disable-pip-version-check -r $requirements
}
if ($LASTEXITCODE -ne 0) { throw 'the Python packages could not be installed' }

$unpacked = Join-Path $tools 'sdl3'
if (!(Test-Path $unpacked)) {
    Get-Package 'sdl3' 'https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-devel-3.4.22-mingw.zip' '18ae5d4d6fd5ee3d2f1b1333d317f849a3e0ac4dc1c607e2d8adc20a652ad24f'
    $inner = Join-Path $unpacked 'SDL3-3.4.22'
    Get-ChildItem $inner -Force | Move-Item -Destination $unpacked
    Remove-Item -LiteralPath $inner
}
if ($Ghidra) {
    Get-Package 'jdk' 'https://github.com/adoptium/temurin25-binaries/releases/download/jdk-25.0.5.1%2B2/OpenJDK25U-jdk_x64_windows_hotspot_25.0.5.1_2.zip' '849d380ab0a64d9098e7d3a2de28beb73841c3b255c8284f019ccd8748c5eb5b'
    Get-Package 'ghidra' 'https://github.com/NationalSecurityAgency/ghidra/releases/download/Ghidra_12.2_build/ghidra_12.2_PUBLIC_20261016.zip' '2c2cd776db3c1f6a097ba418922378ac3649cadd5e844a6f5f088ae628a7be67'
}
if ($WinUAE) {
    Get-Package 'winuae' 'https://download.abime.net/winuae/releases/WinUAE6100_x64.zip' '35d08ccdea0289c9186b550607ec50156c2bffc271a968aa6acb97801fb20eec'
}

$env:PATH = (Join-Path $tools 'venv\Scripts') + ';' + $env:PATH
foreach ($build in @(@('build\release', 'Release'), @('build\zig', 'Debug'))) {
    $folder = Join-Path $root $build[0]
    cmake -S $root -B $folder -G Ninja "-DCMAKE_BUILD_TYPE=$($build[1])" "-DCMAKE_TOOLCHAIN_FILE=$(Join-Path $PSScriptRoot 'zig-toolchain.cmake')"
    if ($LASTEXITCODE -ne 0) { throw 'cmake failed' }
    cmake --build $folder
    if ($LASTEXITCODE -ne 0) { throw 'the build failed' }
}
Write-Host "`nDone: build\release\black-crypt.exe. Next: put your disk images into original\adf, then"
Write-Host '.tools\venv\Scripts\python tools\prepare.py'
