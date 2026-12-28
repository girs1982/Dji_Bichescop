#requires -Version 5.1
param([switch]$CheckOnly)
$ErrorActionPreference = 'Stop'
function Get-Plan($Devices) {
    foreach ($d in $Devices) {
        if ($d.DeviceID -match '^(USB\\VID_1D50&PID_6089)\\') {
            $name='HackRF One'; $compatible=$d.CompatibleID -contains 'USB\MS_COMP_WINUSB'
        } elseif ($d.DeviceID -match '^(USB\\VID_0456&PID_B67[36]&MI_05)\\') {
            $name='ADALM Pluto'; $compatible=$true
        } else { continue }
        $action='Manual'
        if ($d.ConfigManagerErrorCode -eq 0 -and $d.Service -in 'WinUSB','libusbK','libusb0') { $action='Skip' }
        if ($d.ConfigManagerErrorCode -eq 28 -and $compatible) { $action='Install' }
        [pscustomobject]@{Name=$name; Action=$action; Id=$Matches[1]; Service=$d.Service; Code=$d.ConfigManagerErrorCode}
    }
}

function Assert-Hash($File, $Expected) {
    if ((Get-FileHash -LiteralPath $File -Algorithm SHA256).Hash -ne $Expected) { throw "SHA256: повреждён файл $File" }
}
function Get-VerifiedInf($Name) {
    if ($Name -eq 'HackRF One') {
        $inf = Join-Path ([Environment]::GetFolderPath('Windows')) 'INF\winusb.inf'
        $signed = $inf
        $publisher = 'Microsoft Windows'
    } elseif ($Name -eq 'ADALM Pluto') {
        $inf = "$PSScriptRoot\adi\pluto-usbd.inf"
        $signed = "$PSScriptRoot\adi\pluto-usbd.cat"
        Assert-Hash $inf '0B6B4B8C102B706F770C371836C126E759CB5904A20E77892C3124A684AEBFA7'
        Assert-Hash $signed '2F5939EC8D56AA041690FF4C64F91B1B0788222A2A2BBF8C7C72E9827248E89A'
        $publisher = 'Analog Devices International UC'
    } else { throw "Неизвестная модель: $Name" }
    $sig = Get-AuthenticodeSignature -LiteralPath $signed
    if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.GetNameInfo('SimpleName',$false) -ne $publisher) {
        throw "Не подтверждена подпись $publisher ($($sig.Status)): $signed"
    }
    return $inf
}

function Initialize-Installer {
    if ('UsbSetup.Native' -as [type]) { return }
    Add-Type -Namespace UsbSetup -Name Native -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("newdev.dll", CharSet=System.Runtime.InteropServices.CharSet.Unicode, SetLastError=true)]
[System.Runtime.InteropServices.DefaultDllImportSearchPaths(System.Runtime.InteropServices.DllImportSearchPath.System32)]
public static extern bool UpdateDriverForPlugAndPlayDevices(IntPtr hwnd, string hardwareId, string inf, uint flags, out bool reboot);
'@
}
function Install-Driver($Item) {
    Initialize-Installer
    $inf = Get-VerifiedInf $Item.Name
    $reboot = $false
    # No INSTALLFLAG_FORCE: preserve Windows ranking and publisher prompts.
    if (![UsbSetup.Native]::UpdateDriverForPlugAndPlayDevices([IntPtr]::Zero,$Item.Id,$inf,0,[ref]$reboot)) {
        $err = [Runtime.InteropServices.Marshal]::GetLastWin32Error()
        throw [ComponentModel.Win32Exception]::new($err)
    }
    return $reboot
}
function Get-CurrentPlan {
    Get-Plan (Get-CimInstance Win32_PnPEntity -Filter 'Present = TRUE')
}
function Invoke-Setup([switch]$Inspect) {
    $plan = @(Get-CurrentPlan)
    $labels = @{Skip='готов'; Manual='нужна ручная проверка'; Install='нет драйвера'}
    foreach ($name in 'HackRF One','ADALM Pluto') {
        if ($name -notin $plan.Name) { Write-Host "${name}: USB-интерфейс не обнаружен" }
    }
    foreach ($item in $plan) {
        Write-Host "$($item.Name): $($labels[$item.Action]) (код $($item.Code), $($item.Service))"
        if ($Inspect) { $null = Get-VerifiedInf $item.Name }
    }
    if (!($plan | Where-Object Action -ne Skip)) { return 0 }
    # Newdev targets all instances with this hardware ID. Never touch healthy siblings.
    $pending = @($plan | Group-Object Id | Where-Object { !($_.Group | Where-Object Action -ne Install) } | ForEach-Object { $_.Group[0] })
    if ($Inspect -or !$pending.Count) { return 2 }
    $user = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
    if (!$user.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        $child = Start-Process "$PSHOME\powershell.exe" -ArgumentList "-NoProfile -File `"$PSCommandPath`"" -Verb RunAs -PassThru -Wait
        return $child.ExitCode
    }
    if ([Environment]::Is64BitOperatingSystem -and ![Environment]::Is64BitProcess) { throw 'Запустите 64-разрядный PowerShell.' }
    $restart = $false
    foreach ($item in $pending) {
        Write-Host "Установка: $($item.Name)"
        if (Install-Driver $item) { $restart = $true }
    }
    if ($restart) { Write-Host 'Требуется перезагрузка Windows.'; return 3010 }
    Start-Sleep -Seconds 2
    $after = @(Get-CurrentPlan)
    foreach ($item in $plan) {
        if ($item.Id -notin $after.Id) { throw "Устройство отключено: $($item.Name)" }
    }
    if ($after | Where-Object Action -ne Skip) { Write-Host 'Проверьте устройства в диспетчере устройств.'; return 2 }
    Write-Host 'Драйверы готовы.'
    return 0
}
if ($MyInvocation.InvocationName -ne '.') {
    try { exit (Invoke-Setup -Inspect:$CheckOnly) }
    catch { [Console]::Error.WriteLine("Ошибка: $($_.Exception.Message)"); exit 1 }
}
