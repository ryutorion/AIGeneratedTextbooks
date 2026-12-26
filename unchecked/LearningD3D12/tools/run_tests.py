"""章の単体テストを、一時フォルダーでビルドして実行する。使い方: python tools/run_tests.py ch15 [step1 …]"""
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).parent.parent
VSWHERE = r'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'


def find(pattern):
    found = subprocess.run([VSWHERE, '-latest', '-prerelease', '-find', pattern], capture_output=True, text=True)
    return found.stdout.splitlines()[0]


MSBUILD = find(r'MSBuild\**\Bin\amd64\MSBuild.exe')
VSTEST = find(r'Common7\IDE\Extensions\TestPlatform\vstest.console.exe')


def run(job):
    name, source, configuration = job
    work = ROOT / 'code' / f'_test_{name}_{configuration}'
    if work.exists():
        shutil.rmtree(work)
    shutil.copytree(source, work, ignore=shutil.ignore_patterns('bin', 'obj', '.vs'))
    try:
        build = subprocess.run([MSBUILD, str(work / 'Tests/Tests.vcxproj'), f'-p:Configuration={configuration}',
                                '-p:Platform=x64', '-restore', '-v:q', '-nologo'], capture_output=True)
        if build.returncode:
            return f'{name} {configuration}: ビルド失敗\n' + build.stdout.decode('utf-8', 'replace')[:3000]
        dll = work / 'Tests/bin' / configuration / 'Tests.dll'
        # 一時ファイルを、並列に動く別の構成と取り合わないようにする。
        temp = work / 'temp'
        temp.mkdir()
        environment = os.environ | {'TEMP': str(temp), 'TMP': str(temp)}
        test = subprocess.run([VSTEST, str(dll), '/Platform:x64'], capture_output=True, cwd=work, env=environment)
        text = test.stdout.decode('utf-8', 'replace')
        if '\ufffd' in text:
            text = test.stdout.decode('cp932', 'replace')
        lines = [line for line in text.splitlines() if line.strip()]
        if '-v' not in sys.argv:
            lines = [line for line in lines if re.match(r'\s*(失敗|Failed|合計|Total|成功:|Passed:|Expected|Assert)', line)]
        return f'===== {name} {configuration} 終了コード {test.returncode}\n' + '\n'.join(lines)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    chapter = sys.argv[1]
    steps = [a for a in sys.argv[2:] if a.startswith('step')]
    sources = [(s, ROOT / 'book/src' / chapter / s) for s in steps] or [(chapter, ROOT / 'code' / chapter)]
    jobs = [(name, path, c) for name, path in sources for c in ('Debug', 'Release')]
    with ThreadPoolExecutor(6) as executor:
        for text in executor.map(run, jobs):
            print(text)


if __name__ == '__main__':
    sys.stdout.reconfigure(encoding='utf-8')
    main()
