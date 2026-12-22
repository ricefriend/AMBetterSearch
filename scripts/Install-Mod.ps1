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

Write-Output '[1/4] Checking Apple Music environment...'
$baselineVersion = '1.1795.14598.0'
$pkg = Get-AppxPackage -Name AppleInc.AppleMusicWin -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $pkg) {
    Write-Output '[WARN] Apple Music (AppleInc.AppleMusicWin) not found for the current user.'
} else {
    Write-Output "[OK] Apple Music version: $($pkg.Version)"
    if ($pkg.Version -ne $baselineVersion) {
        Write-Output "[WARN] Verified baseline is $baselineVersion; newer/older versions may need ABI updates. Check bettersearch.log if attach fails."
    }
}

$channelInfo = & wevtutil.exe gl 'Microsoft-Windows-AppModel-Runtime/Admin' 2>$null | Out-String
$channelEnabled = $channelInfo -match '(?im)^\s*enabled:\s*true\s*$'
if ($channelEnabled) {
    Write-Output '[OK] AppModel-Runtime/Admin event trigger channel is enabled.'
} else {
    Write-Output '[WARN] AppModel-Runtime/Admin channel appears disabled or unreadable; companion task may not auto-start.'
}

Write-Output '[2/4] Stopping running processes and preserving config...'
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

Write-Output '[3/4] Installing files and registering companion task...'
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
Set-ItemProperty -Path $uninstallKey -Name DisplayVersion -Value '0.3.2'
Set-ItemProperty -Path $uninstallKey -Name Publisher -Value 'AMBetterSearch'
Set-ItemProperty -Path $uninstallKey -Name InstallLocation -Value $install
Set-ItemProperty -Path $uninstallKey -Name UninstallString -Value $cmd
Set-ItemProperty -Path $uninstallKey -Name QuietUninstallString -Value ($cmd + ' -NoRestart')
New-ItemProperty -Path $uninstallKey -Name NoModify -Value 1 -PropertyType DWord -Force | Out-Null
New-ItemProperty -Path $uninstallKey -Name NoRepair -Value 1 -PropertyType DWord -Force | Out-Null

Write-Output '[4/4] Verifying launch...'
if ($wasRunning -and -not $NoRestart) {
    Start-Process -FilePath 'shell:AppsFolder\AppleInc.AppleMusicWin_nzyj5cx40ttqa!App'
    $brokerUp = $false
    for ($i = 0; $i -lt 8; $i++) {
        Start-Sleep -Milliseconds 500
        if (Get-Process bettersearch-broker -ErrorAction SilentlyContinue | Where-Object { $_.SessionId -eq $sessionId }) {
            $brokerUp = $true
            break
        }
    }
    if ($brokerUp) {
        Write-Output '[OK] Companion broker started automatically with Apple Music.'
    } else {
        Write-Output '[WARN] Event trigger did not start broker within 4s; starting broker manually as fallback.'
        Start-Process -FilePath (Join-Path $install 'bettersearch-broker.exe') -WorkingDirectory $install
        Start-Sleep -Seconds 2
        if (Get-Process bettersearch-broker -ErrorAction SilentlyContinue | Where-Object { $_.SessionId -eq $sessionId }) {
            Write-Output '[OK] Fallback broker launch succeeded.'
        } else {
            Write-Output "[WARN] Broker is not running; inspect $(Join-Path $install 'broker.log')."
        }
    }
    $uiLog = Join-Path $install 'bettersearch.log'
    if (Test-Path -LiteralPath $uiLog -PathType Leaf) {
        Write-Output "[OK] UI log detected: $uiLog"
    } else {
        Write-Output "[INFO] UI log not written yet; wait ~10s after Apple Music finishes opening and check $uiLog"
    }
} elseif (-not $wasRunning) {
    Write-Output '[INFO] Apple Music was not running. Open Apple Music, open a playlist, and search in Filter.'
}
Write-Output "AMBetterSearch installed to $install"
