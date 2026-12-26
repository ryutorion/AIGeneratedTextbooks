#!/bin/sh
# 使い方: BINLENS_WORK=… BINLENS_BUILDS=… sh 生成.sh [章番号 ...]
export PYTHONUTF8=1
python "$(dirname "$0")/generate.py" "$@"
