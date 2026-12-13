param([switch]$Uninstall, [string]$InstallDirectory)
$ErrorActionPreference = 'Stop'
$asnoClassId = '{8D8B99B7-E86F-4C2D-97E4-912FD75D6806}'
$asnoClassKey = "HKCU:\Software\Classes\CLSID\$asnoClassId"
$asnoHandlerKeys = @('HKCU:\Software\Classes\*\shellex\ContextMenuHandlers\ASNO', 'HKCU:\Software\Classes\Directory\shellex\ContextMenuHandlers\ASNO')
if (!$InstallDirectory) {
    $asnoSourceRoot = Split-Path -Parent $PSScriptRoot
    $InstallDirectory = if (Test-Path -LiteralPath (Join-Path $asnoSourceRoot 'ASNO.Desktop.exe')) { $asnoSourceRoot } else { Join-Path $asnoSourceRoot 'build\portable' }
}
$asnoInstall = (Resolve-Path -LiteralPath $InstallDirectory).Path
$asnoDll = Join-Path $asnoInstall 'ASNO.Shell.dll'
$asnoExecutable = Join-Path $asnoInstall 'ASNO.Desktop.exe'
function Read-AsnoDefault([string]$RegistryPath) {
    if (Test-Path -LiteralPath $RegistryPath) { return (Get-Item -LiteralPath $RegistryPath).GetValue('') }
    return ''
}
$asnoRegistered = Read-AsnoDefault "$asnoClassKey\InprocServer32"
if ($asnoRegistered -and ![string]::Equals([IO.Path]::GetFullPath($asnoRegistered), $asnoDll, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'A integração pertence a outra instalação. Desative-a a partir daquela pasta antes de trocar.'
}
foreach ($asnoKey in $asnoHandlerKeys) {
    $asnoHandler = Read-AsnoDefault $asnoKey
    if ($asnoHandler -and $asnoHandler -ne $asnoClassId) { throw 'Existe um registro de menu incompatível. Nenhuma alteração foi realizada.' }
}
if ($Uninstall) {
    # Only validated, explicitly named registration keys owned by this installation are removed.
    foreach ($asnoKey in $asnoHandlerKeys) {
        if ((Read-AsnoDefault $asnoKey) -eq $asnoClassId) { Remove-Item -LiteralPath $asnoKey -Recurse }
    }
    if ($asnoRegistered) { Remove-Item -LiteralPath $asnoClassKey -Recurse }
    Write-Output 'Integração clássica do ASNO removida. Dados e quarentena preservados.'
    return
}
if (!(Test-Path -LiteralPath $asnoDll) -or !(Test-Path -LiteralPath $asnoExecutable)) { throw 'Compile o aplicativo e a extensão antes de registrar.' }
New-Item -Path "$asnoClassKey\InprocServer32" -Force | Out-Null
Set-Item -LiteralPath "$asnoClassKey\InprocServer32" -Value $asnoDll
New-ItemProperty -LiteralPath "$asnoClassKey\InprocServer32" -Name ThreadingModel -Value Apartment -Force | Out-Null
foreach ($asnoKey in $asnoHandlerKeys) { New-Item -Path $asnoKey -Force | Out-Null; Set-Item -LiteralPath $asnoKey -Value $asnoClassId }
Write-Output 'Registrado para o usuário atual, sem administrador. No Windows 11, use Mostrar mais opções. O Explorer não foi reiniciado.'
