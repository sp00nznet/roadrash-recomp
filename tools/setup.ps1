# One-click setup for the Road Rash (1996) static recompilation.
# Run it by double-clicking Setup.cmd in the repo folder; the README's "Build"
# section is the same thing by hand.
#
# It checks the tools, takes your own disc (its unpacked folder, or the
# BIN/CUE, unpacked into work\disc), copies its ROADRASH folder to game\ (a
# full install, and where saves go), finds every function, lifts them to C,
# builds build\roadrash.exe and leaves a shortcut. Each step is skipped
# when its output already exists (-Force redoes them). Everything goes to
# setup.log.
#
#   -Disc <the CD drive, e.g. E:\, its .cue or .iso, or a folder with
#          the disc's files or its image in it>  your disc
#   -Cue  <the .cue or .iso>                     the disc image
#   -Yes                                         answer yes to every install question
#
# The toolkit is ..\pcrecomp (PCRECOMP overrides it), on main.
param([switch]$Force, [switch]$Yes, [string]$Disc = "", [string]$Cue = "")

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Toolkit = $env:PCRECOMP
if (-not $Toolkit) {
  $Toolkit = Join-Path (Split-Path -Parent $Root) 'pcrecomp'
}
$env:PCRECOMP = $Toolkit   # the Python steps read it too
$Log = Join-Path $Root 'setup.log'
Set-Location $Root
function Log($t) { Add-Content -Path $Log -Value $t -Encoding UTF8 }
Log "==== setup $(Get-Date -Format s)"

function Say($t, $c = 'Gray') { Write-Host $t -ForegroundColor $c; Log $t }
function Step($n, $t) { Write-Host ""; Say "[$n/6] $t" 'Cyan' }
function Pause-End { if (-not $Yes -and $env:RECOMP_LAUNCHER -ne '1') { Read-Host "Press Enter to close" | Out-Null } }
function Fail($t) {
  Say ""; Say "Setup stopped: $t" 'Red'
  Say "The details are in $Log. Fix that and run Setup.cmd again; finished steps are skipped." 'Yellow'
  Pause-End; exit 1
}
trap { Fail "$_" }
function Ask($q) { if ($Yes) { Say "$q yes"; return $true }; $a = Read-Host "$q [Y/n]"; return -not ($a -match '^[nN]') }
function Refresh-Path {
  $env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User')
}
# Run a program with its output in the log. Windows PowerShell turns a native
# program's stderr into errors, so 'Stop' is off while it runs.
function Exec([string[]]$cmd) {
  $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
  $rest = @($cmd | Select-Object -Skip 1)   # @(): a one-element slice would splat as characters
  & $cmd[0] @rest 2>&1 | ForEach-Object { Log "$_" }
  $code = $LASTEXITCODE
  $ErrorActionPreference = $old
  return $code
}
function Run($what, [string[]]$cmd) {
  Say "  $what..."
  $code = Exec $cmd
  if ($code -ne 0) { Fail "$what failed (exit code $code)." }
}

if ($env:RECOMP_LAUNCHER -ne '1') { Clear-Host }
Say "Road Rash: static recompilation setup" 'White'
Say "You need your own Road Rash disc for Windows 95 (the CD, its files, or a .cue or .iso image), and about 2 GB free."

# ---------------------------------------------------------------- tools
Step 1 "Checking the tools"
# A Python that answers "Python 3.x". The Store's placeholder "python" (the
# one that opens the Store) answers nothing, so asking is the reliable test.
function Find-Python {
  # The per-user install winget makes, before PATH has it.
  $user = @(Get-ChildItem "$env:LOCALAPPDATA\Programs\Python\Python3*\python.exe" -ErrorAction SilentlyContinue | Sort-Object FullName -Descending | ForEach-Object { ,@($_.FullName) })
  foreach ($c in (@(@('py', '-3'), @('python'), @('python3')) + $user)) {
    if (-not (Get-Command $c[0] -ErrorAction SilentlyContinue)) { continue }
    $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    $rest = @($c | Select-Object -Skip 1)
    $v = (& $c[0] @rest --version 2>&1 | Out-String).Trim()
    $ErrorActionPreference = $old
    if ($v -match '^Python 3\.(\d+)' -and [int]$Matches[1] -ge 10) { return ,$c }
  }
  return $null
}
$pyargs = Find-Python
if (-not $pyargs) {
  Say "  Python 3.10 or newer is not installed."
  if (-not (Ask "  Install Python 3.12 now (winget, for your user only, about 30 MB)?")) { Fail "Python 3 is required." }
  if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
    Fail "winget is missing. Install 'App Installer' from the Microsoft Store, or install Python yourself."
  }
  Exec @('winget', 'install', '-e', '--id', 'Python.Python.3.12', '--scope', 'user', '--accept-package-agreements', '--accept-source-agreements') | Out-Null
  Refresh-Path
  $pyargs = Find-Python
  if (-not $pyargs) { Fail "Python installed, but it can't be found. Install Python 3.12 from python.org yourself." }
}
Say "  Python: $($pyargs -join ' ')"

if ((Exec ($pyargs + @('-c', 'import pefile, capstone'))) -ne 0) {
  Say "  The Python packages pefile and capstone are missing (about 30 MB)."
  if (-not (Ask "  Install them now (pip, for your user only)?")) { Fail "pefile and capstone are required." }
  Run "Installing pefile and capstone" ($pyargs + @('-m', 'pip', 'install', '--user', 'pefile', 'capstone'))
}

if (-not (Test-Path (Join-Path $Toolkit 'tools\lift\lift32.py'))) {
  Say "  The pcrecomp toolkit is not beside this folder ($Toolkit)."
  if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    if (-not (Ask "  git is needed to fetch it. Install Git for Windows now (winget, about 60 MB)?")) { Fail "git is needed to fetch pcrecomp." }
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) { Fail "winget is missing. Install Git for Windows yourself." }
    Exec @('winget', 'install', '-e', '--id', 'Git.Git', '--accept-package-agreements', '--accept-source-agreements') | Out-Null
    Refresh-Path
    if (-not (Get-Command git -ErrorAction SilentlyContinue)) { Fail "Git did not install. Install Git for Windows yourself." }
  }
  if (-not (Ask "  Download it now (git, about 20 MB)?")) { Fail "pcrecomp is required at $Toolkit." }
  Run "Cloning pcrecomp" @('git', 'clone', '--depth', '1', 'https://github.com/sp00nznet/pcrecomp', $Toolkit)
}
# The toolkit changes this game needs (in pcrecomp main),
# each found by a line it adds.
$need = @(@('the multi-module loader (modules32)', 'runtime\native32\modules32.c', 'native32_modules_map'),
          @('the presenter (runtime/present)', 'cmake\pcrecomp_present.cmake', 'pcrecomp_present'),
          @('the virtual cursor placed by the host', 'runtime\native32\dinput32.c', 'native32_input_cursor'),
          @('RegFlushKey in the private registry', 'runtime\native32\reg32.c', 'reg_FlushKey'),
          @('a pointer of the title''s own in the presenter', 'runtime\present\present.h', '(*cursor)(void)'),
          @('the controller on the window''s desktop', 'runtime\present\pad.c', 'GetThreadDesktop'),
          @('PAUSE on a controller', 'runtime\present\pad.c', '"PAUSE"'))
function Missing { @($need | Where-Object {
  $f = Join-Path $Toolkit $_[1]
  -not ((Test-Path $f) -and (Select-String -Path $f -Pattern $_[2] -SimpleMatch -Quiet)) } | ForEach-Object { $_[0] }) }
$missing = Missing
if ($missing) {
  Fail "your pcrecomp at $Toolkit is missing $($missing -join ', '). Update it (git -C `"$Toolkit`" pull), or point PCRECOMP at a checkout that has it."
}
Say "  pcrecomp: $Toolkit"

# Visual Studio 2022 or its Build Tools, with the C++ x86 compiler; CMake and
# Ninja ship inside that workload, so build.cmd needs nothing else.
function Find-VS {
  foreach ($p in @("${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe",
                   "$env:ProgramFiles\Microsoft Visual Studio\Installer\vswhere.exe")) {
    if (Test-Path $p) {
      $vs = & $p -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
      if ($vs) { return $vs }
    }
  }
  foreach ($d in (Get-ChildItem "$env:ProgramFiles\Microsoft Visual Studio\2022", "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022" -Directory -ErrorAction SilentlyContinue)) {
    if (Test-Path "$($d.FullName)\VC\Auxiliary\Build\vcvarsall.bat") { return $d.FullName }
  }
  return $null
}
if (-not (Find-VS)) {
  Say "  Visual Studio 2022 with the C++ tools is not installed. The recompiled game is C, and this is the compiler."
  if (-not (Ask "  Install the Visual Studio 2022 Build Tools with the C++ workload now (winget, about 3 GB)?")) { Fail "a C compiler (Visual Studio 2022 C++) is required." }
  if (-not (Get-Command winget -ErrorAction SilentlyContinue)) { Fail "winget is missing. Install Visual Studio 2022 Build Tools with 'Desktop development with C++' yourself." }
  Exec @('winget', 'install', '-e', '--id', 'Microsoft.VisualStudio.2022.BuildTools', '--accept-package-agreements', '--accept-source-agreements',
         '--override', '--quiet --wait --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended') | Out-Null
  if (-not (Find-VS)) { Fail "the Build Tools did not install. Install Visual Studio 2022 with 'Desktop development with C++' yourself." }
}
Say "  C compiler: $(Find-VS)"

# ---------------------------------------------------------------- the disc
# cd\disc is your disc's files (a link to them, or unpacked from the BIN/CUE);
# game\ is a copy of its ROADRASH folder, which the game writes to.
Step 2 "Taking the game from your disc"
function Is-RR($d) { $d -and (Test-Path (Join-Path $d 'ROADRASH\ROADRASH.EXE')) -and (Test-Path (Join-Path $d 'ROADRASH\TEXT\ENU.DLL')) }
New-Item -ItemType Directory -Force 'cd', 'work' | Out-Null
if ((Is-RR 'cd\disc') -and (Test-Path 'game\ROADRASH.EXE') -and -not $Force) {
  Say "  Already there (skipping)."
} else {
  $Disc = $Disc.Trim('"', ' '); $Cue = $Cue.Trim('"', ' ')
  if (-not $Disc -and -not $Cue) {
    foreach ($l in [IO.DriveInfo]::GetDrives() | Where-Object { $_.DriveType -eq 'CDRom' -and $_.IsReady }) {
      if (Is-RR $l.RootDirectory.FullName) { $Disc = $l.RootDirectory.FullName; Say "  Found the disc in $Disc"; break }
    }
  }
  if (-not $Disc -and -not $Cue -and $Yes) { Fail "no disc found. Give -Disc <drive, folder, .cue or .iso>." }
  while (-not $Disc -and -not $Cue) {
    $Disc = (Read-Host "  Where is your disc? Its folder (with ROADRASH\), or its .cue or .iso").Trim('"', ' ')
  }
  if ($Disc -match '\.(cue|iso)$') { $Cue = $Disc; $Disc = '' }
  # A folder holding the image (the launcher's pick): the image in it.
  if ($Disc -and -not (Is-RR $Disc)) {
    $img = @('*.cue', '*.iso') | ForEach-Object { Get-ChildItem $Disc -Recurse -Depth 2 -Filter $_ -ErrorAction SilentlyContinue } | Select-Object -First 1
    if ($img) { $Cue = $img.FullName; $Disc = ''; Say "  The image: $Cue" }
  }
  if (Test-Path 'cd\disc') { Run "Removing the old disc link" @('cmd', '/d', '/c', 'rmdir', 'cd\disc') }
  if ($Cue) {
    if (-not (Test-Path $Cue)) { Fail "$Cue is not there." }
    Run "Unpacking the disc" ($pyargs + @('tools\disc.py', $Cue, 'work\disc'))
    Run "Linking cd\disc" @('cmd', '/d', '/c', 'mklink', '/J', 'cd\disc', (Join-Path $Root 'work\disc'))
  } else {
    if (-not (Is-RR $Disc)) { Fail "$Disc has no ROADRASH\ROADRASH.EXE, and no .cue or .iso either. Choose the Road Rash disc or its image." }
    Run "Linking cd\disc -> $Disc" @('cmd', '/d', '/c', 'mklink', '/J', 'cd\disc', $Disc)
  }
  if (Test-Path 'game\ROADRASH.EXE') { Say "  game\ already holds a copy (kept: your saves are in it)." }
  else { Run "Copying ROADRASH to game\ (about 470 MB)" @('cmd', '/d', '/c', 'robocopy cd\disc\ROADRASH game /E /NFL /NDL /NJH /NJS /R:1 /W:1 & if errorlevel 8 (exit 1) else (exit 0)') }
  if (-not (Test-Path 'game\ROADRASH.EXE')) { Fail "the copy to game\ did not finish." }
  Get-ChildItem game -Recurse -File | ForEach-Object { $_.IsReadOnly = $false }   # files from a CD are read-only
}

# ---------------------------------------------------------------- rebase
Step 3 "Gathering the modules (a few seconds)"
if ((Test-Path 'work\rebased\ROADRASH.EXE') -and -not $Force) { Say "  Already done (skipping)." }
else { Run "Gathering" ($pyargs + @('tools\rebase.py')) }

# ---------------------------------------------------------------- catalog
Step 4 "Finding every function (a few minutes)"
if ((Test-Path 'work\ROADRASH.EXE.functions.json') -and -not $Force) { Say "  Already done (skipping)." }
else { Run "Disassembling ROADRASH.EXE" ($pyargs + @('tools\catalog.py')) }

# ---------------------------------------------------------------- lift
Step 5 "Recompiling to C, then building build\roadrash.exe (several minutes)"
if ((Test-Path 'src\recomp\gen\recomp_dispatch.c') -and -not $Force) { Say "  Lift already done (skipping)." }
else { Run "Lifting" ($pyargs + @('run_lift.py')) }
if ((Test-Path 'build\roadrash.exe') -and -not $Force) { Say "  Already built (skipping)." }
else {
  $env:CMAKE_ARGS = "-DPCRECOMP=$($Toolkit -replace '\\', '/')"
  Run "Compiling" @('cmd', '/d', '/c', "`"$Root\build.cmd`"")
}

# ---------------------------------------------------------------- shortcut
Step 6 "Making the shortcut"
$lnk = Join-Path $Root "Road Rash.lnk"
$sh = New-Object -ComObject WScript.Shell
$s = $sh.CreateShortcut($lnk)
$s.TargetPath = Join-Path $Root 'build\roadrash.exe'
$s.Arguments = '--run'
$s.WorkingDirectory = $Root
$s.IconLocation = (Join-Path $Root 'game\ROADRASH.EXE') + ',0'
$s.Save()
Say "  $lnk"

if (-not (Test-Path $lnk)) { Fail "the shortcut was not made." }
Write-Host ""
Say "Done. Double-click 'Road Rash' in this folder to play." 'Green'
Pause-End
exit 0
