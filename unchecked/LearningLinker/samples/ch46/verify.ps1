# 第46章の動作確認と計測。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;${env:VCINSTALLDIR}Tools\Llvm\x64\bin;$env:PATH"
. "$root\tools\measure.ps1"
function Get-Code([string]$File) {
    dumpbin /nologo /disasm $File | Select-String '^  0' | Where-Object { $_ -notmatch 'int +3' }
}

Step 'build' '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'

# リンク時の最適化
Step 'gl'    '& { cl /nologo /c /O2 /Zl /GS- /GL sum.c entry.c; minilink sum.obj entry.obj /ENTRY:entry }' -Expect 1
Step 'ltcg'  '& { link /NOLOGO /LTCG sum.obj entry.obj /ENTRY:entry /SUBSYSTEM:CONSOLE /OUT:ltcg.exe; Get-Code ltcg.exe; .\ltcg.exe }' -Expect 42
Step 'plain' '& { cl /nologo /c /O2 /Zl /GS- sum.c entry.c; minilink sum.obj entry.obj /ENTRY:entry /OUT:plain.exe; Get-Code plain.exe; .\plain.exe }' -Expect 42
Step 'clang-lto' '& { clang-cl /c /O2 /Zl /GS- -flto sum.c entry.c; minilink sum.obj entry.obj /ENTRY:entry }' -Expect 1
Step 'lld-lto'   '& { lld-link sum.obj entry.obj /ENTRY:entry /SUBSYSTEM:CONSOLE /OUT:lto.exe; Get-Code lto.exe; .\lto.exe }' -Expect 42

# 大きな入力のうち、1つのオブジェクトだけを変えてリンクし直す
Step 'generate' 'minilink_benchmarks --generate gen 400'
Set-Location gen
$same = '/ENTRY:entry', '/SUBSYSTEM:CONSOLE', '/OPT:NOREF', '/OPT:NOICF', '/NOLOGO'
foreach ($n in 1, 2) { "int extra(void) { return $n; }" | Set-Content "extra$n.c" }
cl /nologo /c /O2 /Zl /GS- extra1.c extra2.c | Out-Null
$script:turn = 0
function Switch-Input { $script:turn = 1 - $script:turn; Copy-Item "extra$($script:turn + 1).obj" extra.obj }
Step 'incremental' '& { Measure-Process 9 "link /INC" { Switch-Input; link "@files.rsp" extra.obj $same /INCREMENTAL /OUT:inc.exe }; Measure-Process 9 "link" { Switch-Input; link "@files.rsp" extra.obj $same /INCREMENTAL:NO /OUT:full.exe }; Measure-Process 9 "lld-link" { Switch-Input; lld-link "@files.rsp" extra.obj $same /OUT:lld.exe }; Measure-Process 9 "minilink" { Switch-Input; minilink "@files.rsp" extra.obj $same /OUT:mini.exe } }'
Step 'incremental-files' '& { Get-Item inc.exe, inc.ilk, full.exe, lld.exe, mini.exe | ForEach-Object { "{0,-10}{1,10} bytes" -f $_.Name, $_.Length } }'
Step 'incremental-run' '.\inc.exe' -Expect 42
Set-Location ..

# 同じプログラムを、複数のリンカーで処理する
cl /nologo /c /MT /EHsc /std:c++latest "$root\samples\ch30\println.cpp" | Out-Null
$common = 'println.obj', '/SUBSYSTEM:CONSOLE', '/OPT:REF,ICF', '/NOLOGO'
function Show-Result([string]$Name) {
    $h = dumpbin /nologo /headers "$Name.exe"
    $sections = @($h | Select-String '^SECTION HEADER').Count
    '{0,-10}{1,8} bytes {2,2} sections  {3}' -f $Name, (Get-Item "$Name.exe").Length, $sections, ((& ".\$Name.exe") -join ' ')
}
Step 'versions' '& { (link 2>&1)[0].ToString(); lld-link --version }'
Step 'compare'  '& { minilink $common /OUT:minilink.exe; lld-link $common /OUT:lld-link.exe; link $common /INCREMENTAL:NO /OUT:link.exe.exe; Rename-Item link.exe.exe ms-link.exe; "minilink", "lld-link", "ms-link" | ForEach-Object { Show-Result $_ } }'

# ほかの形式
Step 'elf'      '& { clang --target=x86_64-linux-gnu -O2 -c sum.c start.c; ld.lld sum.o start.o -o prog; llvm-readobj --elf-output-style=GNU -r start.o; llvm-readobj --elf-output-style=GNU -h -l prog }'
Step 'macho'    '& { clang --target=x86_64-apple-macos13 -O2 -c entry.c -o entry.o; llvm-readobj --file-headers -r entry.o }'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
