# 第30章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /EHsc /MD main.cpp; cl /nologo /c /EHsc /MT name.cpp; cl /nologo /c /EHsc /MD name.cpp /Foname_md.obj; cl /nologo /c /MD c_main.c; cl /nologo /c /MT c_line.c; cl /nologo /c /EHsc /std:c++latest /MD println.cpp; cl /nologo /c /EHsc /std:c++latest /MT println.cpp /Fomt.obj'
Step 'println' 'minilink println.obj; .\println.exe'
Step 'println-static' 'minilink mt.obj; .\mt.exe'
Step 'directives' '(dumpbin /nologo /directives name.obj) -match "^ +/"'
Step 'mixed'   'minilink main.obj name.obj' -Expect 1
Step 'mixed-c' '& { minilink c_main.obj c_line.obj; .\c_main.exe }'
Step 'same'    'minilink main.obj name_md.obj; .\main.exe'
Step 'link-exe' 'link /nologo main.obj name.obj /OUT:ms.exe' -Expect 1319
Step 'link-c'  'link /nologo c_main.obj c_line.obj /OUT:ms.exe'
Step 'iostream' '& { "#include <iostream>`nint main() { std::cout << 42 << std::endl; }" | Set-Content io.cpp; cl /nologo /c /EHsc /MT io.cpp; minilink io.obj; .\io.exe } | Where-Object { $_ }'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
