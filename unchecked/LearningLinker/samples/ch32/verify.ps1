# 第32章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /MD math.cpp; cl /nologo /c /MT math.cpp /Fomt.obj; cl /nologo /c /MD host.cpp'
Step 'dll'     'minilink math.obj /DLL'
Step 'host'    'minilink host.obj; .\host.exe'
Step 'exports' '(dumpbin /nologo /exports math.dll) | Select-Object -Skip 5 -First 18'
Step 'headers' '(dumpbin /nologo /headers math.dll) -match "^ +(DLL|\S+ image base|\S+ entry point|\S+ subsystem)"'
Step 'ms'      'link /nologo /DLL math.obj /OUT:ms.dll /IMPLIB:ms.lib; (dumpbin /nologo /exports ms.dll) -match "^ +\d+ +[0-9A-F]+ +[0-9A-F]{8}"; (dumpbin /nologo /headers ms.dll) -match "^ +(DLL|\S+ image base|\S+ entry point|\S+ subsystem)"'
Step 'static'  'Rename-Item math.dll md.dll; minilink mt.obj /DLL /OUT:math.dll; .\host.exe'
Step 'options' '& { minilink math.obj /DLL /OUT:more.dll "/EXPORT:sum=add,@10" "/EXPORT:secret=hidden,@20,NONAME" "/EXPORT:beep=KERNEL32.Beep"; (dumpbin /nologo /exports more.dll) -match "^ +\d+ +([0-9A-F]+ +[0-9A-F]{8}| )|ordinal base|number of" }'
Step 'options-ms' '& { link /nologo math.obj /DLL /OUT:ms2.dll /IMPLIB:ms2.lib "/EXPORT:sum=add,@10" "/EXPORT:secret=hidden,@20,NONAME" "/EXPORT:beep=KERNEL32.Beep"; (dumpbin /nologo /exports ms2.dll) -match "^ +\d+ +([0-9A-F]+ +[0-9A-F]{8}| )|ordinal base|number of" }'
Step 'missing' 'minilink math.obj /DLL /EXPORT:nothing /OUT:x.dll' -Expect 1

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
