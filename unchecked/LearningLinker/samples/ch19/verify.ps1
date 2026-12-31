# 第19章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

function Show-Hex([string]$Path, [int]$Offset, [int]$Count) {
    $bytes = [IO.File]::ReadAllBytes("$PWD\$Path")
    for ($i = $Offset; $i -lt $Offset + $Count; $i += 16) {
        $row = $bytes[$i..([Math]::Min($i + 15, $Offset + $Count - 1))]
        '{0:X4}  {1,-47}  {2}' -f $i, (($row | % { $_.ToString('X2') }) -join ' '), (-join ($row | % { $_ -ge 32 -and $_ -lt 127 ? [char]$_ : '.' }))
    }
}

# dumpbin /linkermember:2 と minilink --dump の索引を比べる
function Compare-Index([string]$Path) {
    # dumpbin は「メンバーの番号と位置」「シンボルとメンバーの番号」の順に表示する。番号は16進数
    $offsets = @{}; $expected = [Collections.Generic.List[string]]::new(); $part = ''
    foreach ($line in dumpbin /nologo /linkermember:2 $Path) {
        if ($line -match '^ +\d+ (offsets|public symbols)$') { $part = $Matches[1] }
        elseif ($part -eq 'offsets' -and $line -match '^ +([0-9A-F]+) +([0-9A-F]+)$') { $offsets[$Matches[1]] = $Matches[2] }
        elseif ($part -eq 'public symbols' -and $line -match '^ +([0-9A-F]+) (\S+)$') { $expected.Add("$($offsets[$Matches[1]]) $($Matches[2])") }
        elseif ($line -match 'Archive member name|Summary') { $part = '' }
    }
    $actual = [Collections.Generic.List[string]]::new(); $inIndex = $false
    foreach ($line in minilink --dump $Path) {
        if ($line -match '^index:') { $inIndex = $true }
        elseif ($inIndex -and $line -match '^ +([0-9A-F]+)  (\S+)$') { $actual.Add("$($Matches[1]) $($Matches[2])") }
    }
    '{0}: {1} symbols, same as dumpbin: {2}' -f (Split-Path $Path -Leaf), $actual.Count, (($expected -join "`n") -ceq ($actual -join "`n"))
}

$vclib = "$env:VCToolsInstallDir\lib\x64"
$umlib = "$env:WindowsSdkDir\Lib\$env:WindowsSDKLibVersion\um\x64"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /O1 /GS- /Zl add.cpp a_function_with_long_name.cpp'
Step 'lib'     'lib /nologo /OUT:math.lib add.obj a_function_with_long_name.obj'
Step 'dump'    'minilink --dump math.lib'
Step 'hex'     'Show-Hex math.lib 0 0x82'
Step 'dumpbin' '(dumpbin /nologo /linkermember:2 math.lib) -match "^ +[0-9A-F]+ +\S+$|offsets|public"'
Step 'llvm'    '& "${env:VCINSTALLDIR}Tools\Llvm\x64\bin\llvm-lib.exe" /nologo /out:llvm.lib add.obj a_function_with_long_name.obj; (minilink --dump llvm.lib) -match "obj|\?"'
Step 'compare' 'Compare-Index "$vclib\libcmt.lib"; Compare-Index "$vclib\libcpmt.lib"; Compare-Index "$umlib\kernel32.lib"'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
