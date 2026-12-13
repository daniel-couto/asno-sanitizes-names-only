param([switch]$Test)
$ErrorActionPreference = 'Stop'
$asnoRoot = Split-Path -Parent $PSScriptRoot
$asnoToolchain = Join-Path $asnoRoot '.tools\llvm-mingw-20261117-ucrt-x86_64\bin'
$asnoCMake = Join-Path $asnoRoot '.tools\python-tools\cmake\data\bin\cmake.exe'
$asnoCTest = Join-Path $asnoRoot '.tools\python-tools\cmake\data\bin\ctest.exe'
$asnoNinja = Join-Path $asnoRoot '.tools\python-tools\bin\ninja.exe'
foreach ($asnoCandidate in @('ninja\data\bin\ninja.exe', 'Scripts\ninja.exe')) {
    if (!(Test-Path -LiteralPath $asnoNinja)) { $asnoNinja = Join-Path (Join-Path $asnoRoot '.tools\python-tools') $asnoCandidate }
}
foreach ($asnoRequired in @($asnoCMake, $asnoCTest, $asnoNinja, (Join-Path $asnoToolchain 'clang++.exe'))) {
    if (!(Test-Path -LiteralPath $asnoRequired)) { throw 'Prepare as ferramentas locais conforme README.md antes de compilar.' }
}
$asnoBuild = Join-Path $asnoRoot 'build\portable'
$asnoTests = if ($Test) { 'ON' } else { 'OFF' }
$asnoCCompiler = (Join-Path $asnoToolchain 'clang.exe').Replace('\', '/')
$asnoCppCompiler = (Join-Path $asnoToolchain 'clang++.exe').Replace('\', '/')
$asnoResourceCompiler = (Join-Path $asnoToolchain 'llvm-windres.exe').Replace('\', '/')
$asnoNinjaPath = $asnoNinja.Replace('\', '/')
& $asnoCMake --fresh -S $asnoRoot -B $asnoBuild -G Ninja "-DCMAKE_MAKE_PROGRAM=$asnoNinjaPath" `
    "-DCMAKE_C_COMPILER=$asnoCCompiler" `
    "-DCMAKE_CXX_COMPILER=$asnoCppCompiler" `
    "-DCMAKE_RC_COMPILER=$asnoResourceCompiler" `
    -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DBUILD_TESTING=$asnoTests"
if ($LASTEXITCODE -ne 0) { throw 'Falha ao configurar o build portátil.' }
& $asnoCMake --build $asnoBuild --parallel 3
if ($LASTEXITCODE -ne 0) { throw 'Falha ao compilar o build portátil.' }
if ($Test) {
    & $asnoCTest --test-dir $asnoBuild --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw 'As verificações do build portátil falharam.' }
}
