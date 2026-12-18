param([switch]$Tests,[string]$Toolchain=$env:LAYERS_LLVM_BIN)
$ErrorActionPreference='Stop'
Push-Location $PSScriptRoot
try {
    if(!$Toolchain){
        $portable=Join-Path $env:TEMP 'Layers-llvm-20261215\llvm-mingw-20261215-ucrt-x86_64\bin'
        if(Test-Path "$portable\clang++.exe"){$Toolchain=$portable}
        elseif(Get-Command x86_64-w64-mingw32-clang++.exe -ErrorAction SilentlyContinue){$Toolchain=Split-Path (Get-Command x86_64-w64-mingw32-clang++.exe).Source}
        else{$Toolchain='C:\Dev-Cpp\MinGW64\bin'}
    }
    $clang=Test-Path "$Toolchain\clang++.exe"
    $compiler=if($clang){"$Toolchain\clang++.exe"}else{"$Toolchain\g++.exe"}
    $opts=@('-std=c++17','-s','-static','-fno-exceptions','-fno-rtti','-ffunction-sections','-fdata-sections',
        '-Wl,--gc-sections','-Wall','-Wextra','-Wno-missing-field-initializers','-municode','-mwindows','-finput-charset=UTF-8')
    if($clang){$opts+=@('-Oz','-flto','-Wl,--icf=all')}
    else{$opts[0]='-std=c++14';$opts+='-Os'}
    $oldPath=$env:Path
    $env:Path="$Toolchain;$oldPath"
    & "$Toolchain\windres.exe" app.rc -O coff -o app.res
    if($LASTEXITCODE){throw 'Resource build failed'}
    $out=if($Tests){$opts+='-DLAYERS_TEST';'WindowRankTests.exe'}else{'WindowRank.exe'}
    & $compiler @opts main.cpp app.res -o $out -lgdi32 -lshell32 -ladvapi32 -ldwmapi
    if($LASTEXITCODE){throw 'Native build failed'}
    Get-Item $out | Select-Object Name,Length
} finally {
    if($oldPath){$env:Path=$oldPath}
    Pop-Location
}
