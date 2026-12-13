param([switch]$Publish, [switch]$TestApp, [switch]$NoRestore, [switch]$Store)
$ErrorActionPreference = 'Stop'
if ($Store -and $TestApp) { throw 'Store e TestApp são modos distintos.' }
$asnoWorkspace = Split-Path -Parent $PSScriptRoot
$asnoDotnet = Join-Path $asnoWorkspace '.tools\dotnet-10.0.404\dotnet.exe'
if (!(Test-Path -LiteralPath $asnoDotnet)) { throw 'Execute python tools/bootstrap-ui.py primeiro.' }
$env:DOTNET_CLI_HOME = Join-Path $asnoWorkspace '.tools\dotnet-home'
$env:NUGET_PACKAGES = Join-Path $asnoWorkspace '.deps\nuget'
$env:DOTNET_CLI_TELEMETRY_OPTOUT = '1'
$env:DOTNET_GENERATE_ASPNET_CERTIFICATE = 'false'
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH = 'false'
$env:DOTNET_NOLOGO = '1'
$asnoProject = Join-Path $asnoWorkspace 'src\desktop-winui\ASNO.WinUI.csproj'
$asnoUiArguments = @()
if ($NoRestore) { $asnoUiArguments += '--no-restore' }
$asnoOutput = Join-Path $asnoWorkspace 'build\winui'
if ($Store) { $asnoUiArguments += '-p:AsnoStore=true'; $asnoOutput = Join-Path $asnoWorkspace 'build\winui-store' }
if ($TestApp) { $asnoUiArguments += '-p:AsnoUiTest=true'; $asnoOutput = Join-Path $asnoWorkspace 'build\winui-test' }
if ($Publish) {
    & $asnoDotnet publish $asnoProject -c Release --self-contained true @asnoUiArguments -o $asnoOutput
} else {
    & $asnoDotnet build $asnoProject -c Release @asnoUiArguments
}
if ($LASTEXITCODE -ne 0) { throw 'Falha no build da interface WinUI.' }
if ($Publish) {
    $asnoNative = Join-Path $asnoWorkspace 'build\cmake-llvm'
    foreach ($asnoName in @('asno.exe', 'ASNO.Core.dll', 'ASNO.Shell.dll')) {
        $asnoSource = Join-Path $asnoNative $asnoName
        if (!(Test-Path -LiteralPath $asnoSource)) { throw 'Compile o motor pelo preset llvm-portable antes de publicar a interface.' }
        Copy-Item -LiteralPath $asnoSource -Destination (Join-Path $asnoOutput $asnoName) -Force
    }
}
