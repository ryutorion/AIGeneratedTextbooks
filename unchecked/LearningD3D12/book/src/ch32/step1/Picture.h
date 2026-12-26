#pragma once

#include "Image.h"
#include "WorkerPool.h"

// 番号を大きく描いた、正方形の絵を作る。番号ごとに色と模様が違う。
// 同じ番号なら、sizeを変えても同じ絵になる。
Image MakePicture(int number, UINT size, WorkerPool& workers);
