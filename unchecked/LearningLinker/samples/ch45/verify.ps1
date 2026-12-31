# 第45章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

# ソリューション全体を、link.exe の代わりに minilink でリンクする。
function Build-WithMinilink([string]$Configuration) {
    msbuild "$root\LearningLinker.slnx" -nologo -m -v:minimal `
        "-p:Configuration=$Configuration;Platform=x64;MinilinkFolder=$root\build\Release" `
        "-p:BuildRoot=$root\build\with-minilink\" | Select-String 'warning|error|\.exe$'
}

$vcpkg = "$root\vcpkg_installed\x64-windows-static\x64-windows-static"
$gtest = "$vcpkg\lib\gtest.lib", "$vcpkg\lib\manual-link\gtest_main.lib"

# テストの実行ファイルを、いろいろなオプションでリンクし、テストを動かす。
$objects = { (Get-ChildItem "$root\build\obj\minilink_tests\Release\*.obj").FullName }
function Test-Options([string[]]$Options) {
    minilink (& $objects) "$root\build\Release\minilink_core.lib" $gtest[0] kernel32.lib `
        /SUBSYSTEM:CONSOLE /OUT:t.exe $Options
    if ($LASTEXITCODE) { return "$Options : link failed" }
    $result = (.\t.exe --gtest_brief=1 | Select-String 'PASSED|FAILED') -join ' '
    '{0,-34}{1,9} bytes {2}' -f "$Options", (Get-Item t.exe).Length, $result
}

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'release' '& { Build-WithMinilink Release }'
Step 'release-tests' '& "$root\build\with-minilink\Release\minilink_tests.exe" --gtest_brief=1'
Step 'debug'   '& { Build-WithMinilink Debug }'
Step 'debug-tests' '& "$root\build\with-minilink\Debug\minilink_tests.exe" --gtest_brief=1'
Step 'gtest-main' '& { cl /nologo /c /MT /EHsc /std:c++latest "/I$vcpkg\include" one_test.cpp; minilink one_test.obj $gtest }' -Expect 1
Step 'gtest-main-console' '& { minilink one_test.obj $gtest /SUBSYSTEM:CONSOLE; .\one_test.exe }'
Step 'options' '& { Test-Options; Test-Options /OPT:NOREF; Test-Options /OPT:NOICF; Test-Options "/OPT:NOREF,NOICF"; Test-Options /DEBUG; Test-Options /DEBUG, "/OPT:REF,ICF"; Test-Options /THREADS:1; Test-Options /DYNAMICBASE:NO; Test-Options /MAP }'
Step 'selfhost' '& "$root\tools\selfhost.ps1"'
Step 'selfhost-plain' '& "$root\tools\selfhost.ps1" -Options "/OPT:NOREF,NOICF", /DYNAMICBASE:NO, /THREADS:1'
Step 'chain'   '& "$root\build\selfhost\gen3\minilink.exe" /HELP | Select-Object -First 3'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
