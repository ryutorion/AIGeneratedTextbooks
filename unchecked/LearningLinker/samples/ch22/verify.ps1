# 第22章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"
$umlib = "$env:WindowsSdkDir\Lib\$env:WindowsSDKLibVersion\um\x64"
Copy-Item "$umlib\kernel32.lib", "$umlib\ws2_32.lib" .

function Show-Section([string]$Path, [string]$Name) {
    (dumpbin /nologo /section:$Name /rawdata:bytes $Path) -match '^  [0-9A-F]{16}:' -replace '^ +0000000', ''
}

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /O1 /GS- /Zl hello.cpp exit.cpp ordinal.cpp'
Step 'link'    'minilink hello.obj exit.obj kernel32.lib /ENTRY:entry'
Step 'run'     '.\hello.exe' -Expect 42
Step 'imports' '(dumpbin /nologo /imports hello.exe) -match "\S" | Select-Object -Skip 2 | Select-Object -SkipLast 6'
Step 'directory' '(dumpbin /nologo /headers hello.exe) -match "RVA \[size\] of Import"'
Step 'raw'     'Show-Section hello.exe .idata'
Step 'thunk'   '$t = dumpbin /nologo /disasm hello.exe; $t -match "ExitProcess|jmp|call"'
Step 'ordinal' 'minilink ordinal.obj ws2_32.lib /ENTRY:entry; .\ordinal.exe' -Expect 42
Step 'ordinal-imports' '(dumpbin /nologo /imports ordinal.exe) -match "Ordinal|dll"'
Step 'twice'   'minilink hello.obj exit.obj kernel32.lib /ENTRY:entry /OUT:twice.exe; (Get-FileHash hello.exe).Hash -eq (Get-FileHash twice.exe).Hash'
Step 'link-exe' 'link /nologo hello.obj exit.obj kernel32.lib /ENTRY:entry /SUBSYSTEM:CONSOLE /OUT:ms.exe; (dumpbin /nologo /headers ms.exe) -match "RVA \[size\] of Import|^ +\S+ name"; .\ms.exe' -Expect 42

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
