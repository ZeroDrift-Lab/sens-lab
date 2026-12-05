# Sens Lab one-click setup for Windows 10/11.
# Installs the build tools if they're missing (Git, CMake, Visual Studio 2022 Build Tools via winget),
# builds senslab.exe, installs it to %LOCALAPPDATA%\Programs\Sens Lab, adds Start menu and desktop
# shortcuts, and launches it. If Inno Setup 6 is installed it also builds dist\SensLab-Setup.exe.
# Run it with Setup.bat (double-click).

$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot

function Step($msg) { Write-Host ""; Write-Host "==> $msg" -ForegroundColor Cyan }
function Have($cmd) { [bool](Get-Command $cmd -ErrorAction SilentlyContinue) }
function RefreshPath {
    $env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User')
}
function WingetInstall($id, $extra) {
    $wa = @('install', '--id', $id, '-e', '--source', 'winget', '--accept-package-agreements', '--accept-source-agreements') + $extra
    & winget @wa
    # winget returns non-zero for "already installed"; only stop if the tool is still missing afterwards.
    RefreshPath
}
function Run($exe, [string[]]$argList) {
    & $exe @argList
    if ($LASTEXITCODE -ne 0) { throw "$exe failed (exit code $LASTEXITCODE)" }
}

Write-Host "Sens Lab setup" -ForegroundColor Red

Step "Checking build tools"
if (-not (Have 'winget')) {
    throw "winget isn't available. Install 'App Installer' from the Microsoft Store, then run Setup.bat again."
}
if (-not (Have 'git'))   { Step "Installing Git";   WingetInstall 'Git.Git' @() }
if (-not (Have 'cmake')) { Step "Installing CMake"; WingetInstall 'Kitware.CMake' @() }
if (-not (Have 'cmake')) {
    $cm = Join-Path $env:ProgramFiles 'CMake\bin'
    if (Test-Path $cm) { $env:Path += ";$cm" } else { throw "CMake didn't install. Install it from https://cmake.org/download/ and run Setup.bat again." }
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
function HasMsvc {
    if (-not (Test-Path $vswhere)) { return $false }
    $p = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    return [bool]$p
}
if (-not (HasMsvc)) {
    Step "Installing Visual Studio 2022 Build Tools (C++). This is a large download and can take 10-20 minutes."
    WingetInstall 'Microsoft.VisualStudio.2022.BuildTools' @('--override', '--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended')
    if (-not (HasMsvc)) { throw "The C++ build tools didn't install. Install 'Visual Studio 2022 Build Tools' with 'Desktop development with C++', then run Setup.bat again." }
}

Step "Building Sens Lab (the first build downloads raylib)"
Run 'cmake' @('-S', '.', '-B', 'build', '-A', 'x64')
Run 'cmake' @('--build', 'build', '--config', 'Release', '--parallel')
$exe = Join-Path $PSScriptRoot 'build\Release\senslab.exe'
if (-not (Test-Path $exe)) { throw "Build finished but $exe is missing." }

Step "Installing"
$dest = Join-Path $env:LOCALAPPDATA 'Programs\Sens Lab'
New-Item -ItemType Directory -Path $dest -Force | Out-Null
Copy-Item $exe $dest -Force
Copy-Item (Join-Path $PSScriptRoot 'README.md') $dest -Force
$target = Join-Path $dest 'senslab.exe'
$shell = New-Object -ComObject WScript.Shell
$links = @(
    (Join-Path ([Environment]::GetFolderPath('Programs')) 'Sens Lab.lnk'),
    (Join-Path ([Environment]::GetFolderPath('Desktop')) 'Sens Lab.lnk')
)
foreach ($l in $links) {
    $s = $shell.CreateShortcut($l); $s.TargetPath = $target; $s.WorkingDirectory = $dest; $s.IconLocation = "$target,0"; $s.Save()
}
Write-Host "Installed to $dest, with Start menu and desktop shortcuts."

$iscc = Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'
if (Test-Path $iscc) {
    Step "Building the installer"
    Run $iscc @("/DExePath=$exe", 'installer\senslab.iss')
    Write-Host "Installer: $(Join-Path $PSScriptRoot 'dist\SensLab-Setup.exe')"
}

Step "Launching Sens Lab"
Start-Process -FilePath $target -WorkingDirectory $dest
