$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\setup.ps1"
function Assert($condition, $why) { if (!$condition) { throw $why } }
$hack = [pscustomobject]@{ DeviceID='USB\VID_1D50&PID_6089\123'; Service='WINUSB'; ConfigManagerErrorCode=0; CompatibleID=@('USB\MS_COMP_WINUSB') }
Assert ((Get-Plan @($hack)).Action -eq 'Skip') 'Healthy HackRF must be skipped'
$hack.ConfigManagerErrorCode=28
Assert ((Get-Plan @($hack)).Action -eq 'Install') 'Missing WinUSB'
$hack.CompatibleID=@()
Assert ((Get-Plan @($hack)).Action -eq 'Manual') 'Legacy firmware'
$hack.ConfigManagerErrorCode=22
Assert ((Get-Plan @($hack)).Action -eq 'Manual') 'Disabled device'
$p = [pscustomobject]@{ DeviceID='USB\VID_0456&PID_B673&MI_05\1'; Service=''; ConfigManagerErrorCode=28 }
Assert ((Get-Plan @($p)).Action -eq 'Install') 'Missing IIO driver'
$p.ConfigManagerErrorCode=0; $p.Service='WinUSB'
Assert ((Get-Plan @($p)).Action -eq 'Skip') 'Healthy Pluto'
foreach ($id in @('0456&PID_B673&MI_00','0456&PID_B672&MI_05','1D50&PID_60890')) {
    $p.DeviceID="USB\VID_$id\1"
    Assert (@(Get-Plan @($p)).Count -eq 0) "Wrong ID: $id"
}
'PASS: device selection'
Assert ((Get-VerifiedInf 'HackRF One') -like '*\winusb.inf') 'Windows signature'
Assert ((Get-VerifiedInf 'ADALM Pluto') -like '*\pluto-usbd.inf') 'ADI package'
$failed=$false
try { Assert-Hash "$PSScriptRoot\adi\LICENSE" ('0'*64) } catch { $failed=$_.Exception.Message -like '*SHA256*' }
Assert $failed 'Hash mismatch was accepted'
Initialize-Installer
Assert ($null -ne ('UsbSetup.Native' -as [type])) 'Native wrapper compilation'
'PASS: signature, hash, wrapper (no install)'
function Start-Process { throw 'Unexpected UAC' }
function Install-Driver { throw 'Unexpected install' }
function Get-CurrentPlan { Get-Plan @($hack) }
$hack.CompatibleID=@('USB\MS_COMP_WINUSB'); $hack.ConfigManagerErrorCode=28
Assert ((Invoke-Setup -Inspect) -eq 2) 'Check-only must not install'
$hack.ConfigManagerErrorCode=0
Assert ((Invoke-Setup) -eq 0) 'No elevation for working device'
'PASS: no-op and check-only'
