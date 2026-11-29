# Builds reaper_tabeditor.dll with MSVC + NMake and optionally installs it.
#   .\build.ps1            build and run the model tests
#   .\build.ps1 -Install   also copy the DLL into REAPER's UserPlugins (close REAPER first)
param([switch]$Install)
$ErrorActionPreference = 'Stop'

# Build outside the source folder: MSBuild/NMake fail on very long paths.
$build = Join-Path $env:TEMP 'reaper_tabeditor_build'
# A build folder configured for another checkout location can't be reused.
$cache = Join-Path $build 'CMakeCache.txt'
if (Test-Path $cache) {
  $home_ = (Select-String -Path $cache -Pattern '^CMAKE_HOME_DIRECTORY:INTERNAL=(.*)$').Matches.Groups[1].Value
  if ($home_ -and ((Resolve-Path $home_ -ErrorAction SilentlyContinue).Path -ne (Resolve-Path $PSScriptRoot).Path)) {
    Remove-Item -Recurse -Force $build
  }
}
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'MSVC build tools not found (install "Desktop development with C++").' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

# vcvars may print harmless messages to stderr; judge success by the exit code only.
$env:PATH = "$(Split-Path $vswhere);$env:PATH"
$ErrorActionPreference = 'Continue'
cmd /c "`"$vcvars`" >nul 2>&1 && cmake -S `"$PSScriptRoot`" -B `"$build`" -G `"NMake Makefiles`" -DCMAKE_BUILD_TYPE=Release && cmake --build `"$build`" && `"$build\tab_model_test.exe`""
if ($LASTEXITCODE -ne 0) { throw 'Build or tests failed.' }
$ErrorActionPreference = 'Stop'

$dll = Join-Path $build 'reaper_tabeditor.dll'
Write-Host "Built $dll"

if ($Install) {
  if (Get-Process reaper -ErrorAction SilentlyContinue) { throw 'Close REAPER before installing.' }
  $dest = Join-Path $env:APPDATA 'REAPER\UserPlugins'
  Copy-Item $dll $dest -Force
  Write-Host "Installed to $dest"
}
