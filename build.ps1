param(
    [switch]$Tests,
    [string]$Toolchain=$env:LAYERS_LLVM_BIN,
    [ValidateSet('x64','x86')][string]$Arch='x64'
)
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
    $windres="$Toolchain\windres.exe"
    $suffix=''
    $machine=0x8664
    if($Arch -eq 'x86'){
        $suffix='-x86'
        $machine=0x014c
        $compiler="$Toolchain\i686-w64-mingw32-clang++.exe"
        $windres="$Toolchain\i686-w64-mingw32-windres.exe"
        if(!(Test-Path $compiler) -or !(Test-Path $windres)){
            throw 'For x86, set -Toolchain to an LLVM-MinGW bin directory with i686 tools.'
        }
        $clang=$true
    }
    $opts=@('-std=c++17','-s','-static','-fno-exceptions','-fno-rtti','-ffunction-sections','-fdata-sections',
        '-Wl,--gc-sections','-Wall','-Wextra','-Wno-missing-field-initializers','-municode','-mwindows','-finput-charset=UTF-8')
    if($clang){$opts+=@('-Oz','-flto','-Wl,--icf=all')}
    else{$opts[0]='-std=c++14';$opts+='-Os'}
    $oldPath=$env:Path
    $env:Path="$Toolchain;$oldPath"
    $resource="app$suffix.res"
    & $windres app.rc -O coff -o $resource
    if($LASTEXITCODE){throw 'Resource build failed'}
    $out=if($Tests){$opts+='-DLAYERS_TEST';"WindowRankTests$suffix.exe"}else{"WindowRank$suffix.exe"}
    & $compiler @opts main.cpp $resource -o $out -lgdi32 -lshell32 -ladvapi32 -ldwmapi
    if($LASTEXITCODE){throw 'Native build failed'}
    $file=Get-Item $out
    $bytes=[IO.File]::ReadAllBytes($file.FullName)
    $pe=[BitConverter]::ToInt32($bytes,0x3c)
    if([BitConverter]::ToUInt16($bytes,$pe+4) -ne $machine){throw "Wrong target architecture for $Arch"}
    $file | Select-Object Name,Length
} finally {
    if($oldPath){$env:Path=$oldPath}
    Pop-Location
}
