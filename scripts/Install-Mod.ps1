[CmdletBinding()]
param(
    [string]$SourceDirectory = $PSScriptRoot,
    [string]$InstallDirectory = (Join-Path $env:PUBLIC 'AMBetterSearch'),
    [switch]$NoRestart
)
$ErrorActionPreference = 'Stop'
$install = [IO.Path]::GetFullPath($InstallDirectory)
$expected = [IO.Path]::GetFullPath((Join-Path $env:PUBLIC 'AMBetterSearch'))
if ($install -ne $expected) { throw "Unexpected install directory: $install" }

$sessionId = (Get-Process -Id $PID).SessionId
$wasRunning = [bool](Get-Process AppleMusic -ErrorAction SilentlyContinue | Where-Object { $_.SessionId -eq $sessionId })
foreach ($name in @('bettersearch-broker', 'AppleMusic', 'AMPLibraryAgent')) {
    $procs = @(Get-Process $name -ErrorAction SilentlyContinue | Where-Object { $_.SessionId -eq $sessionId })
    if ($procs.Count -gt 0) {
        $procs | Stop-Process -Force
        $procs | Wait-Process -Timeout 5 -ErrorAction SilentlyContinue
    }
}
Start-Sleep -Seconds 2

$preservedKeys = @{}
$existingIni = Join-Path $install 'config.ini'
if (Test-Path -LiteralPath $existingIni -PathType Leaf) {
    foreach ($line in [IO.File]::ReadAllLines($existingIni)) {
        if ($line -match '^\s*(auto_lookup|storefront|lookup_scripts|lookup_interval_ms|ui_lang)\s*=\s*(.+?)\s*$') {
            $preservedKeys[$Matches[1]] = $Matches[2]
        }
    }
}

New-Item -ItemType Directory -Path $install -Force | Out-Null
$userSid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
& icacls.exe $install /inheritance:r /grant:r "*$userSid`:(OI)(CI)(F)" '*S-1-5-18:(OI)(CI)(F)' '*S-1-15-2-1:(OI)(CI)(RX)' | Out-Null
if ($LASTEXITCODE -ne 0) { throw "icacls failed: $LASTEXITCODE" }

foreach ($file in @('bettersearch-broker.exe', 'bettersearch-ui.dll', 'config.ini', 'Install-Mod.ps1', 'Uninstall-Mod.ps1', 'Register-Companion.ps1', 'Uninstall.cmd', 'LICENSE')) {
    Copy-Item -LiteralPath (Join-Path $SourceDirectory $file) -Destination (Join-Path $install $file) -Force
}
if ($preservedKeys.Count -gt 0) {
    $iniText = [IO.File]::ReadAllText($existingIni)
    foreach ($k in $preservedKeys.Keys) {
        $v = $preservedKeys[$k]
        $iniText = [regex]::Replace($iniText, "(?m)^\s*$k\s*=[^\r\n]*", "$k=$v")
    }
    [IO.File]::WriteAllText($existingIni, $iniText, [Text.UTF8Encoding]::new($false))
}

& (Join-Path $install 'Register-Companion.ps1') -InstallDirectory $install

$uninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\AMBetterSearch'
New-Item -Path $uninstallKey -Force | Out-Null
$uninstallScript = Join-Path $install 'Uninstall-Mod.ps1'
$cmd = "powershell.exe -NoProfile -ExecutionPolicy Bypass -File `"$uninstallScript`""
Set-ItemProperty -Path $uninstallKey -Name DisplayName -Value 'AMBetterSearch'
Set-ItemProperty -Path $uninstallKey -Name DisplayVersion -Value '0.3.1'
Set-ItemProperty -Path $uninstallKey -Name Publisher -Value 'AMBetterSearch'
Set-ItemProperty -Path $uninstallKey -Name InstallLocation -Value $install
Set-ItemProperty -Path $uninstallKey -Name UninstallString -Value $cmd
Set-ItemProperty -Path $uninstallKey -Name QuietUninstallString -Value ($cmd + ' -NoRestart')
New-ItemProperty -Path $uninstallKey -Name NoModify -Value 1 -PropertyType DWord -Force | Out-Null
New-ItemProperty -Path $uninstallKey -Name NoRepair -Value 1 -PropertyType DWord -Force | Out-Null

if ($wasRunning -and -not $NoRestart) {
    Start-Process -FilePath 'shell:AppsFolder\AppleInc.AppleMusicWin_nzyj5cx40ttqa!App'
}
Write-Output "AMBetterSearch installed to $install"
