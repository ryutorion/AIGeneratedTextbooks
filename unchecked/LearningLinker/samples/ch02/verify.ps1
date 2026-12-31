# 第2章の動作確認。tools/verify.ps1 から呼ばれる。
$installed = "$root\vcpkg_installed\x64-windows-static\x64-windows-static"
$flags = "/nologo /std:c++23 /utf-8 /EHsc /O2 /DNDEBUG /I$root\src /I$installed\include"
$gtest = "$installed\lib\gtest.lib"
$benchmark = "$installed\lib\benchmark.lib shlwapi.lib"

Step 'build-debug'   '& "$root\tools\build.ps1" -NoTest | Select-String "->|warning|error"'
Step 'build-release' '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "->|warning|error"'

# 仮実装に対するテストの失敗
Step 'stub-build' 'cl $flags.Split() /MT /Festub.exe align_stub.cpp $root\tests\main.cpp $root\tests\align_test.cpp $gtest /link /subsystem:console'
Step 'stub-run'   '.\stub.exe --gtest_brief=1' -Expect 1

# 本実装
Step 'test-debug'   '& "$root\build\Debug\minilink_tests.exe"'
Step 'test-release' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
Step 'run'          '& "$root\build\Debug\minilink.exe"'

# CRTの種類が違うオブジェクトを混ぜた場合
Step 'crt-compile'  'cl $flags.Split() /c /MD $root\tests\main.cpp $root\tests\align_test.cpp $root\src\minilink_core\align.cpp'
Step 'crt-mismatch' '(link /nologo /subsystem:console /out:mixed.exe main.obj align_test.obj align.obj $gtest) | Select-String "LNK2038" | Select-Object -First 2' -Expect 1169

# BENCHMARK_STATIC_DEFINE を付けない場合
Step 'dllimport-compile' 'cl $flags.Split() /c /MT $root\benchmarks\align_benchmark.cpp $root\benchmarks\main.cpp'
Step 'dllimport-link'    '(link /nologo /out:bench.exe align_benchmark.obj main.obj align.obj $benchmark.Split()) | Select-String "LNK2019" | Select-Object -First 1' -Expect 1120

Step 'benchmark' '& "$root\build\Release\minilink_benchmarks.exe" --benchmark_repetitions=5 --benchmark_report_aggregates_only'
