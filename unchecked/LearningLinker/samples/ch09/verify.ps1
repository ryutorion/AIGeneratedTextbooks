# 第9章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"
Copy-Item "$root\samples\ch07\many_functions.cpp", "$root\samples\ch06\addend.cpp" .

# セクション表から、大きさ、RVA、ファイル上の位置だけを取り出す
function Show-Sections([string]$Path) {
    $row = @()
    foreach ($line in dumpbin /nologo /headers $Path) {
        if ($line -match '^ *(\S+) name$') { $row = @($Matches[1]) }
        elseif ($row -and $line -match '^ *([0-9A-F]+) (virtual size|virtual address|size of raw data|file pointer to raw data)') { $row += $Matches[1] }
        elseif ($row -and $line -match '^([0-9A-F]{8}) flags') { '{0,-8} size {1,5}  rva {2,5}  raw size {3,4}  raw offset {4,4}  flags {5}' -f ($row + $Matches[1]); $row = @() }
    }
}

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /O1 /GS- /Zl sections.cpp'
Step 'dump'    '(minilink --dump sections.obj) | Select-Object -First 13'

Step 'link'     'minilink sections.obj /ENTRY:entry /OUT:sections.exe'
Step 'run'      '.\sections.exe' -Expect 42
Step 'sections' 'Show-Sections sections.exe'
Step 'image-size' '(dumpbin /nologo /headers sections.exe) -match "size of (code|init|uninit|image|headers)|entry point"; (Get-Item sections.exe).Length'
Step 'text'     '(dumpbin /nologo /disasm sections.exe) -match "^  0"'
Step 'rawdata'  '(Format-Hex sections.exe -Offset 0x200 | Out-String) -split "\r?\n" | Select-String "^0000" | % { $_.Line.Substring(8, 56) } | ? { $_ -notmatch "^\w+( 00)+$" }'
Step 'link-exe' 'link /nologo sections.obj /ENTRY:entry /SUBSYSTEM:CONSOLE /FIXED /DYNAMICBASE:NO /OPT:NOREF /OUT:ms.exe; Show-Sections ms.exe'
Step 'lld'      '& "${env:VCINSTALLDIR}Tools\Llvm\x64\bin\lld-link.exe" sections.obj /entry:entry /subsystem:console /fixed /dynamicbase:no /opt:noref /out:lld.exe; Show-Sections lld.exe'

# 7万個の関数。最初と最後の関数を、それぞれエントリーポイントにする
Step 'many-compile' 'cl /nologo /c /Gy /bigobj /GS- /Zl many_functions.cpp'
Step 'many-link'    'minilink many_functions.obj "/ENTRY:?f79999@@YAHXZ" /OUT:many.exe; Show-Sections many.exe'
Step 'many-run'     '.\many.exe' -Expect 0x79999

# 2GBを超える変数
Step 'huge-compile' 'cl /nologo /c /O1 /GS- /Zl huge.cpp'
Step 'huge'         'minilink huge.obj /ENTRY:entry' -Expect 1
Step 'huge-link'    'link /nologo huge.obj /ENTRY:entry /SUBSYSTEM:CONSOLE' -Expect 1248

# 再配置が必要なプログラムは、まだ正しく動かない
Step 'reloc-compile' 'cl /nologo /c /O1 /Gy- /GS- /Zl addend.cpp'
Step 'reloc'         'minilink addend.obj "/ENTRY:?read_second@@YAHXZ"'
Step 'reloc-run'     '.\addend.exe; "expected 20, got $LASTEXITCODE"; cmd /c exit 0'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
