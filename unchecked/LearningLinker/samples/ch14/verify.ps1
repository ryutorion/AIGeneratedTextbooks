# 第14章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'      '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile'    'cl /nologo /c /O1 /GS- /Zl stack.cpp floating.cpp initialize.cpp nocrt.cpp'
Step 'assemble'   'ml64 /nologo /c chkstk.asm'
Step 'missing'    'minilink stack.obj /ENTRY:entry' -Expect 1
Step 'stack'      'minilink stack.obj chkstk.obj /ENTRY:entry; .\stack.exe' -Expect 42
Step 'floating'   'minilink floating.obj nocrt.obj /ENTRY:entry; .\floating.exe' -Expect 42
Step 'initialize' 'minilink initialize.obj nocrt.obj chkstk.obj /ENTRY:entry; .\initialize.exe' -Expect 42
Step 'disasm'     '(dumpbin /nologo /disasm stack.obj) -match "^  0" | Select-Object -First 4'

# __chkstk を「何もしない関数」にすると、どうなるか
[IO.File]::WriteAllText("$PWD\bad.asm", ".code`n__chkstk proc`n    ret`n__chkstk endp`nend`n")
Step 'bad-assemble' 'ml64 /nologo /c bad.asm'
Step 'bad'          'minilink stack.obj bad.obj /ENTRY:entry /OUT:bad.exe; .\bad.exe' -Expect -1073741819

# どの最適化で、memset と memcpy の呼び出しになるか
foreach ($option in '/Od', '/O1', '/O2') {
    Step "calls$($option.Replace('/', '-'))" "cl /nologo /c $option /GS- /Zl /Foopt.obj initialize.cpp; (dumpbin /nologo /symbols opt.obj) -match 'UNDEF'"
}

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
