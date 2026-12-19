[CmdletBinding()]
param(
    [string]$InstallDirectory = (Join-Path $env:PUBLIC 'AMBetterSearch'),
    [switch]$NoRestart
)
$ErrorActionPreference = 'Stop'
$sessionId = (Get-Process -Id $PID).SessionId
$wasRunning = [bool](Get-Process AppleMusic -ErrorAction SilentlyContinue | Where-Object { $_.SessionId -eq $sessionId })
$brokerProcs = @(Get-Process bettersearch-broker -ErrorAction SilentlyContinue | Where-Object { $_.SessionId -eq $sessionId })
if ($brokerProcs.Count -gt 0) { $brokerProcs | Stop-Process -Force; $brokerProcs | Wait-Process -Timeout 5 -ErrorAction SilentlyContinue }
if ($wasRunning -and -not $NoRestart) {
    foreach ($n in @('AppleMusic', 'AMPLibraryAgent')) {
        $ps = @(Get-Process $n -ErrorAction SilentlyContinue | Where-Object { $_.SessionId -eq $sessionId })
        if ($ps.Count -gt 0) {
            $ps | Stop-Process -Force
            $ps | Wait-Process -Timeout 5 -ErrorAction SilentlyContinue
        }
    }
}
$sid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$taskName = "AMBetterSearch-Companion-$sid"
Unregister-ScheduledTask -TaskName $taskName -Confirm:$false -ErrorAction SilentlyContinue
Remove-Item -Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\AMBetterSearch' -Recurse -Force -ErrorAction SilentlyContinue
if (Test-Path -LiteralPath $InstallDirectory) {
    Remove-Item -LiteralPath $InstallDirectory -Recurse -Force -ErrorAction SilentlyContinue
}
if ($wasRunning -and -not $NoRestart) {
    Start-Process -FilePath "$env:WINDIR\explorer.exe" -ArgumentList 'shell:AppsFolder\AppleInc.AppleMusicWin_nzyj5cx40ttqa!App'
}
Write-Output "AMBetterSearch uninstalled."
