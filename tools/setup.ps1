# Windows setup: double-click Setup.cmd. From your own copy of Dustbowl (the Steam release,
# app 367110) to the recompiled game:
#   1. the tools (Python with pefile and capstone, pcrecomp, the Visual Studio Build Tools)
#   2. your game copied into game\ (found in your Steam libraries, or -Game DIR), its
#      acsetup.cfg set to the engine's DirectDraw driver (the copy's only: never your install)
#   3. the engine's image cut from Dustbowl.exe into work\Dustbowl.exe (tools\clib.py --engine)
#   4. catalogued (work\functions.json) and 5. lifted to C (src\recomp\gen)
#   6. built (build\dustbowl.exe) and a shortcut, "Dustbowl (recomp).cmd"
#
#   Setup.cmd [-Game DIR] [-Yes] [-Force]
# RECOMP_LAUNCHER=1 (the recomp launcher) skips the "Press Enter" at the end. Every step that is
# already done is skipped; -Force does them again. Nothing from the game leaves this folder.
param([switch]$Force, [switch]$Yes, [Alias('GameDir')][string]$Game = "", [string]$Targets = 'pc')

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Pcr = if ($env:PCRECOMP) { $env:PCRECOMP } else { Join-Path (Split-Path -Parent $Root) 'pcrecomp' }
$Log = Join-Path $Root 'setup.log'
Set-Location $Root
$Steps = 7
$AppId = 367110
$Files = 'Dustbowl.exe', 'audio.vox', 'acsetup.cfg', 'agsteam.dll', 'steam_api.dll'

function Log($t) { try { Add-Content -Path $Log -Value $t -Encoding UTF8 -ErrorAction Stop } catch {} }
function Say($t, $c = 'Gray') { Write-Host $t -ForegroundColor $c; Log $t }
function Pause-End { if (-not $env:RECOMP_LAUNCHER) { Read-Host "Press Enter to close" | Out-Null } }
function Step($n, $t) { Write-Host ""; Say "[$n/$Steps] $t" 'Cyan' }
function Fail($t) {
  Say ""; Say "Setup stopped: $t" 'Red'
  Say "The details are in $Log. Fix that and run Setup.cmd again; finished steps are skipped." 'Yellow'
  Pause-End; exit 1
}
function Ask($q) { if ($Yes) { Say "$q yes"; return $true }; $a = Read-Host "$q [Y/n]"; return -not ($a -match '^[nN]') }
function Refresh-Path { $env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User') }
function Exec([string[]]$cmd) {
  $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
  $rest = @($cmd | Select-Object -Skip 1)
  & $cmd[0] @rest 2>&1 | ForEach-Object { Log "$_"; if ("$_" -match '^Setup stopped|^  |^\[\*\]|error|=====') { Write-Host "$_" } }
  $code = $LASTEXITCODE
  $ErrorActionPreference = $old
  return $code
}
function Winget($id, $what) {
  if (-not (Get-Command winget -ErrorAction SilentlyContinue)) { Fail "$what is needed and winget is missing: install it yourself, then run Setup.cmd again." }
  if (-not (Ask "  Install $what now (winget)?")) { Fail "$what is required." }
  Exec @('winget', 'install', '-e', '--id', $id, '--accept-package-agreements', '--accept-source-agreements') | Out-Null
  Refresh-Path
}

Log "==== setup $(Get-Date -Format s)"
Say "Dustbowl - static recompilation setup" 'White'

# ---------------------------------------------------------------- tools
Step 1 "Checking the tools"
function Find-Python {
  foreach ($c in @(@('py', '-3'), @('python'), @('python3'))) {
    if (-not (Get-Command $c[0] -ErrorAction SilentlyContinue)) { continue }
    $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    $rest = @($c | Select-Object -Skip 1)
    $v = (& $c[0] @rest --version 2>&1 | Out-String).Trim()
    $ErrorActionPreference = $old
    if ($v -match '^Python 3\.(\d+)' -and [int]$Matches[1] -ge 8) { return ,$c }
  }
  return $null
}
$py = Find-Python
if (-not $py) { Winget 'Python.Python.3.12' 'Python 3.12 (about 30 MB)'; $py = Find-Python; if (-not $py) { Fail "Python installed, but Windows has not picked it up yet: run Setup.cmd again." } }
Say "  Python: $($py -join ' ')"
if ((Exec ($py + @('-c', 'import pefile, capstone'))) -ne 0) {
  Say "  The Python packages pefile and capstone are missing (about 20 MB)."
  if (-not (Ask "  Install them now (pip, for your user only)?")) { Fail "pefile and capstone are required." }
  if ((Exec ($py + @('-m', 'pip', 'install', '--user', 'pefile', 'capstone'))) -ne 0) { Fail "pip could not install pefile and capstone." }
}
if (-not (Test-Path (Join-Path $Pcr 'tools\lift\drive32.py'))) {
  if (Test-Path (Join-Path $Pcr '.git')) {
    Say "  Updating pcrecomp in $Pcr (it is older than this game needs)"
    if ((Exec @('git', '-C', $Pcr, 'pull', '-q', '--ff-only')) -ne 0) { Fail "could not update pcrecomp in $Pcr." }
  } else {
    if (-not (Get-Command git -ErrorAction SilentlyContinue)) { Winget 'Git.Git' 'Git (about 60 MB)' }
    Say "  Fetching pcrecomp into $Pcr"
    if ((Exec @('git', 'clone', '-q', '--depth', '1', 'https://github.com/sp00nznet/pcrecomp', $Pcr)) -ne 0) { Fail "could not clone pcrecomp." }
  }
  if (-not (Test-Path (Join-Path $Pcr 'tools\lift\drive32.py'))) { Fail "pcrecomp in $Pcr has no tools\lift\drive32.py: it needs a newer pcrecomp." }
}
Say "  pcrecomp: $Pcr"
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$findVs = { if (Test-Path $vswhere) { & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath } }
if (-not (& $findVs)) {
  if (-not (Ask "  Install the Visual Studio 2022 Build Tools with the C++ workload now (winget, about 3 GB, asks for admin)?")) { Fail "Visual Studio 2022 with 'Desktop development with C++' is needed." }
  Exec @('winget', 'install', '-e', '--id', 'Microsoft.VisualStudio.2022.BuildTools', '--accept-package-agreements', '--accept-source-agreements',
         '--override', '--quiet --wait --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended') | Out-Null
  if (-not (& $findVs)) { Fail "the Visual Studio Build Tools did not install." }
}
Say "  Visual Studio: $(& $findVs) (its CMake and Ninja build the game)"

# ---------------------------------------------------------------- the game
Step 2 "Copying your copy of Dustbowl into game\"
function Is-Install([string]$d) { return ($d -and -not ($Files | Where-Object { -not (Test-Path (Join-Path $d $_)) })) }
function Find-Steam {
  $roots = @()
  foreach ($k in 'HKCU:\Software\Valve\Steam', 'HKLM:\SOFTWARE\WOW6432Node\Valve\Steam') {
    try { $roots += (Get-ItemProperty $k -ErrorAction Stop).SteamPath } catch {}
    try { $roots += (Get-ItemProperty $k -ErrorAction Stop).InstallPath } catch {}
  }
  foreach ($r in ($roots | Where-Object { $_ } | Select-Object -Unique)) {
    $libs = @($r)
    $vdf = Join-Path $r 'steamapps\libraryfolders.vdf'
    if (Test-Path $vdf) {
      $libs += (Select-String -Path $vdf -Pattern '"path"\s+"([^"]+)"' | ForEach-Object { $_.Matches[0].Groups[1].Value -replace '\\\\', '\' })
    }
    foreach ($l in ($libs | Select-Object -Unique)) {
      $d = Join-Path $l 'steamapps\common\Dustbowl'
      if ((Test-Path (Join-Path $l "steamapps\appmanifest_$AppId.acf")) -and (Is-Install $d)) { return $d }
    }
  }
  return ""
}
if ((Is-Install 'game') -and -not $Force) {
  Say "  Already in game\ (skipping; -Force to copy again)."
} else {
  $Game = $Game.Trim('"', ' ')
  if (-not (Is-Install $Game)) {
    $Game = Find-Steam
    if ($Game) { Say "  Found it in your Steam library: $Game" }
  }
  while (-not (Is-Install $Game)) {
    if ($Yes) { Fail "Dustbowl was not found in Steam. Install it there (app $AppId), or give its folder with -Game." }
    $Game = (Read-Host "  The Dustbowl folder (the one holding Dustbowl.exe and audio.vox)").Trim('"', ' ')
  }
  New-Item -ItemType Directory -Force 'game' | Out-Null
  foreach ($f in $Files) { Copy-Item -Path (Join-Path $Game $f) -Destination 'game' -Force }   # not Soundtrack\ (the OST)
  Say "  Copied $Game"
}
# The engine's DirectDraw driver (Allegro/DX5), in a window, unscaled: its frames reach the
# presenter, which does the scaling. Only the copy in game\ is changed.
$cfg = Get-Content 'game\acsetup.cfg'
$cfg = $cfg -replace '^(default)?gfxdriver=.*', '$1gfxdriver=DX5' -replace '^gfxfilter=.*', 'gfxfilter=None' -replace '^windowed=.*', 'windowed=1'
Set-Content -Path 'game\acsetup.cfg' -Value $cfg -Encoding ASCII

# ---------------------------------------------------------------- the engine
Step 3 "Cutting the engine's image from Dustbowl.exe (work\Dustbowl.exe)"
New-Item -ItemType Directory -Force 'work' | Out-Null
if ((Test-Path 'work\Dustbowl.exe') -and -not $Force) { Say "  Already done (skipping)." }
elseif ((Exec ($py + @('tools\clib.py', '--engine', 'game\Dustbowl.exe', 'work\Dustbowl.exe'))) -ne 0) {
  Fail "game\Dustbowl.exe is not the Dustbowl this needs (see the log)."
}

# ---------------------------------------------------------------- catalog, lift
$env:PCRECOMP = $Pcr
Step 4 "Cataloguing its functions (one to three minutes)"
if ((Test-Path 'work\functions.json') -and -not $Force) { Say "  Already done (skipping)." }
elseif ((Exec ($py + @("$Pcr\tools\disasm\disasm32.py", 'work\Dustbowl.exe', '-o', 'work\functions.json'))) -ne 0) { Fail "the catalog failed." }
Step 5 "Lifting it to C (under a minute)"
if ((Test-Path 'src\recomp\gen\recomp_dispatch.c') -and -not $Force) { Say "  Already done (skipping)." }
elseif ((Exec ($py + @('run_lift.py'))) -ne 0) { Fail "the lift failed (see above)." }

# ---------------------------------------------------------------- build
Step 6 "Building build\dustbowl.exe (5 to 20 minutes the first time)"
$env:CMAKE_ARGS = "-DPCRECOMP=$Pcr -DPCRECOMP_GEN_OPT=ON"
if ((Exec @('cmd', '/d', '/c', "`"$Root\build.cmd`"")) -ne 0) { Fail "the build failed." }

# ---------------------------------------------------------------- shortcut
Step 7 "Done"
$lnk = Join-Path $Root 'Dustbowl (recomp).cmd'
Set-Content -Path $lnk -Encoding ASCII -Value @('@echo off', 'cd /d "%~dp0"', 'start "" build\dustbowl.exe --run --game game --exe work\Dustbowl.exe --saves saves %*')
Say "  $lnk" 'Green'
Pause-End
