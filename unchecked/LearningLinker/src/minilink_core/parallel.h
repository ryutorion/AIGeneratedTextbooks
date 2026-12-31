#pragma once

#include <cstddef>
#include <functional>

namespace minilink {

// 使うスレッドの数を決める。requested が0なら、CPUに合わせる。
unsigned choose_thread_count(unsigned requested);

// 0 から count-1 までの i について、work(i) を1回ずつ呼ぶ。
// 呼ぶ順序は決まっていない。複数のスレッドから同時に呼ぶので、
// work は i ごとに別の場所だけに書き込むこと。
// すべて終わるまで戻らない。work が例外を投げたら、1つを呼び出し元に投げ直す。
void parallel_for(std::size_t count, unsigned threads,
                  const std::function<void(std::size_t)>& work);

}  // namespace minilink
