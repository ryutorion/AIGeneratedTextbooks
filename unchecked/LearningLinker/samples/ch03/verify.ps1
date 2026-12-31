# 第3章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build' '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c ..\..\..\samples\ch01\main.cpp ..\..\..\samples\ch01\add.cpp'

# link.exe は最初の1件で止まり、未知のオプションは警告にとどめる
Step 'link-missing' 'link /nologo nofile1.obj nofile2.obj' -Expect 1181
Step 'link-unknown' 'link /nologo /BOGUS main.obj add.obj'

# minilink はまとめて報告する
Step 'missing'  'minilink nofile1.obj nofile2.obj' -Expect 1
Step 'mixed'    'minilink nofile.obj /BOGUS /OUT: main.obj' -Expect 1
Step 'folder'   'minilink . main.obj' -Expect 1
Step 'response' 'minilink "@build.rsp"' -Expect 1
Step 'none'     'minilink' -Expect 1
Step 'help'     'minilink /?'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
