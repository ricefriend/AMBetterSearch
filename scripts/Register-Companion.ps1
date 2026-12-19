[CmdletBinding()]
param(
    [string]$InstallDirectory = (Join-Path $env:PUBLIC 'AMBetterSearch')
)
$ErrorActionPreference = 'Stop'
$install = [IO.Path]::GetFullPath($InstallDirectory)
$broker = Join-Path $install 'bettersearch-broker.exe'
if (-not (Test-Path -LiteralPath $broker -PathType Leaf)) { throw "Broker missing: $broker" }
$sid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$taskName = "AMBetterSearch-Companion-$sid"
$service = New-Object -ComObject Schedule.Service
$service.Connect()
$folder = $service.GetFolder('\')
$task = $service.NewTask(0)
$task.RegistrationInfo.Description = 'Start AMBetterSearch companion with Apple Music.'
$task.Principal.UserId = $sid
$task.Principal.LogonType = 3
$task.Principal.RunLevel = 0
$task.Settings.MultipleInstances = 3
$task.Settings.Hidden = $true
$task.Settings.AllowHardTerminate = $true
$task.Settings.DisallowStartIfOnBatteries = $false
$task.Settings.StopIfGoingOnBatteries = $false
$task.Settings.ExecutionTimeLimit = 'PT0S'
$task.Settings.StartWhenAvailable = $false
$task.Settings.AllowDemandStart = $true
$trigger = $task.Triggers.Create(0)
$trigger.Enabled = $true
$trigger.Subscription = @'
<QueryList><Query Id="0" Path="Microsoft-Windows-AppModel-Runtime/Admin"><Select Path="Microsoft-Windows-AppModel-Runtime/Admin">*[System[Provider[@Name='Microsoft-Windows-AppModel-Runtime'] and EventID=201] and EventData[Data[@Name='ImageName']='AppleMusic.exe' and Data[@Name='ApplicationName']='AppleInc.AppleMusicWin_nzyj5cx40ttqa!App']]</Select></Query></QueryList>
'@
$action = $task.Actions.Create(0)
$action.Path = $broker
$action.WorkingDirectory = $install
$null = $folder.RegisterTaskDefinition($taskName, $task, 6, $sid, $null, 3, $null)
Write-Output "Registered companion task: $taskName"
