<#
  全章で使うサンプルをまとめて作る。
  例: .\samples\build-samples.ps1 -VcVersion 14.52
#>
param(
    [string]$Out = $PSScriptRoot,
    [string]$VcVersion = '',
    [string[]]$Only = @('pe', 'macho', 'elf', 'cs')
)
$ErrorActionPreference = 'Stop'
$source = Join-Path $PSScriptRoot 'source'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -property installationPath
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvarsall.bat'
$llvm = Join-Path $vs 'VC\Tools\Llvm\x64\bin'

function Invoke-Vc([string]$Arch, [string]$Dir, [string[]]$Commands) {
    New-Item -ItemType Directory -Force $Dir | Out-Null
    $ver = if ($VcVersion) { "-vcvars_ver=$VcVersion" } else { '' }
    $lines = @('@echo off', "call `"$vcvars`" $Arch $ver >nul 2>nul", "cd /d `"$Dir`"") +
        ($Commands | ForEach-Object { "$_ || exit /b 1" })
    $cmd = Join-Path $Dir '_build.cmd'
    Set-Content $cmd $lines -Encoding Default
    & cmd.exe /c "`"$cmd`""
    if ($LASTEXITCODE) { throw "$Dir のビルドに失敗しました" }
    Get-ChildItem $Dir | Where-Object Extension -notin '.exe', '.dll' | Remove-Item
}

if ('pe' -in $Only) {
    $cl = 'cl /nologo /utf-8 /MD /EHsc /O2 /Zi /guard:cf'
    $link = '/link /guard:cf /PDBALTPATH:%%_PDB%%'
    foreach ($t in @(@('x64', 'x64'), @('x64_x86', 'x86'), @('x64_arm64', 'arm64'))) {
        Invoke-Vc $t[0] (Join-Path $Out "pe\$($t[1])") @(
            "rc /nologo /fo app.res `"$source\app.rc`"",
            "$cl /LD `"$source\mathlib.cpp`" $link /Brepro",
            "$cl `"$source\app.cpp`" app.res mathlib.lib $link")
    }
    Invoke-Vc 'x64_arm64' (Join-Path $Out 'pe\arm64ec') @(
        "$cl /arm64EC /LD `"$source\mathlib.cpp`" $link /MACHINE:ARM64EC /Brepro")
    Invoke-Vc 'x64_arm64' (Join-Path $Out 'pe\arm64x') @(
        "$cl /c /Foa64.obj `"$source\mathlib.cpp`"",
        "$cl /c /arm64EC /Foec.obj `"$source\mathlib.cpp`"",
        'link /nologo /DLL /MACHINE:ARM64X /guard:cf /Brepro /OUT:mathlib.dll a64.obj ec.obj')
    'PE: OK'
}

if ('macho' -in $Only) {
    $dir = Join-Path $Out 'macho'
    New-Item -ItemType Directory -Force $dir | Out-Null
    Push-Location $dir
    try {
        foreach ($n in 'lib', 'main') {
            & "$llvm\clang.exe" -target arm64-apple-macos13 -g "-ffile-prefix-map=$source=." "-ffile-prefix-map=$dir=." -c "$source\$n.c" -o "$n.o"
        }
        $ld = @('-arch', 'arm64', '-platform_version', 'macos', '13.0', '13.0', '-adhoc_codesign', '-oso_prefix', "$dir\")
        foreach ($v in @(@('-fixup_chains', ''), @('-no_fixup_chains', '-old'))) {
            & "$llvm\ld64.lld.exe" @ld $v[0] -dylib -install_name '@rpath/libadd.dylib' lib.o "$source\stub.tbd" -o "libadd$($v[1]).dylib"
            & "$llvm\ld64.lld.exe" @ld $v[0] main.o "libadd$($v[1]).dylib" "$source\stub.tbd" -o "main$($v[1])"
        }
        if ($LASTEXITCODE) { throw 'Mach-Oのリンクに失敗しました' }
    } finally { Pop-Location }
    'Mach-O: OK'
}

if ('elf' -in $Only) {
    $wslSource = wsl -e wslpath -a ($source -replace '\\', '/')
    New-Item -ItemType Directory -Force (Join-Path $Out 'elf') | Out-Null
    $wslOut = wsl -e wslpath -a ((Join-Path $Out 'elf') -replace '\\', '/')
    wsl -e sh "$wslSource/build-elf.sh" $wslSource $wslOut
}

if ('cs' -in $Only) {
    foreach ($rid in 'win-x64', 'linux-x64', 'osx-arm64') {
        dotnet publish "$source\Hello" -c Release -r $rid --self-contained -o (Join-Path $Out "cs\$rid") --nologo -v q
        if ($LASTEXITCODE) { throw "$rid の発行に失敗しました" }
    }
    Remove-Item "$source\Hello\bin", "$source\Hello\obj" -Recurse -Force
    'C#: OK'
}
