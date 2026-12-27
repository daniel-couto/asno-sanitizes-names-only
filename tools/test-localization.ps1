$ErrorActionPreference = 'Stop'
$asnoWorkspace = Split-Path -Parent $PSScriptRoot
$env:DOTNET_CLI_HOME = Join-Path $asnoWorkspace '.tools/dotnet-home'
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH = 'false'
$env:DOTNET_CLI_TELEMETRY_OPTOUT = '1'
$asnoDotnet = Join-Path $asnoWorkspace '.tools/dotnet-10.0.404/dotnet.exe'
$asnoProject = Join-Path $asnoWorkspace 'tests/localization/Localization.Tests.csproj'
& $asnoDotnet build $asnoProject -c Release "-p:RestoreSources=$asnoWorkspace/.deps/nuget" -p:NuGetAudit=false
if ($LASTEXITCODE -ne 0) { throw 'Localization test build failed.' }
$asnoTestOutput = Join-Path $asnoWorkspace 'tests/localization/bin/Release/net10.0-windows'
Copy-Item -LiteralPath (Join-Path $asnoWorkspace 'build/cmake-llvm/ASNO.Core.dll') -Destination $asnoTestOutput -Force
Push-Location $asnoWorkspace
try {
    & $asnoDotnet (Join-Path $asnoTestOutput 'Localization.Tests.dll')
    if ($LASTEXITCODE -ne 0) { throw 'Localization tests failed.' }
} finally { Pop-Location }
