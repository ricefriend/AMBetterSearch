[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [string]$BuildDirectory = 'build',
    [string]$WinUIMetadataDirectory
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$build = if ([IO.Path]::IsPathRooted($BuildDirectory)) { $BuildDirectory } else { Join-Path $root $BuildDirectory }
$cmakePath = (Get-Command cmake.exe -ErrorAction SilentlyContinue).Source
$clPath = (Get-Command cl.exe -ErrorAction SilentlyContinue).Source
if (-not $clPath) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $vsRoot = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($vsRoot) {
            & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
            $clPath = (Get-Command cl.exe -ErrorAction SilentlyContinue).Source
            if (-not $cmakePath) {
                $bundled = Join-Path $vsRoot 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
                if (Test-Path -LiteralPath $bundled) { $cmakePath = $bundled }
            }
        }
    }
}
if (-not $cmakePath) { throw 'cmake.exe not found' }
if (-not $clPath) { throw 'cl.exe not found' }

if ($WinUIMetadataDirectory) {
    $metadataDirectory = (Resolve-Path -LiteralPath $WinUIMetadataDirectory).Path
} else {
    $pkg = Get-AppxPackage -Name AppleInc.AppleMusicWin -ErrorAction Stop
    $metadataDirectory = $pkg.InstallLocation
}

& $cmakePath -S $root -B $build -A x64 "-DAPPLE_MUSIC_PACKAGE_DIR=$metadataDirectory"
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed: $LASTEXITCODE" }
& $cmakePath --build $build --config $Configuration --parallel
if ($LASTEXITCODE -ne 0) { throw "CMake build failed: $LASTEXITCODE" }

$dist = Join-Path $build 'dist'
if (Test-Path -LiteralPath $dist) { Remove-Item -LiteralPath $dist -Recurse -Force }
New-Item -ItemType Directory -Path $dist -Force | Out-Null
Copy-Item -LiteralPath (Join-Path (Join-Path $build $Configuration) 'BetterSearch-Setup.exe') -Destination (Join-Path $dist 'BetterSearch-Setup.exe') -Force
Write-Output "Built: $(Join-Path $dist 'BetterSearch-Setup.exe')"
