#include "minilink_core/parallel.h"

#include <algorithm>
#include <atomic>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace minilink {

unsigned choose_thread_count(unsigned requested) {
    // これより増やしても、ほとんど速くならなかった（第40章の計測）。
    constexpr unsigned kMaxDefault = 8;
    if (requested != 0) return requested;
    return std::clamp(std::thread::hardware_concurrency(), 1u, kMaxDefault);
}

void parallel_for(std::size_t count, unsigned threads,
                  const std::function<void(std::size_t)>& work) {
    std::atomic<std::size_t> next = 0;
    std::exception_ptr error;
    std::mutex error_mutex;
    // 早く終わったスレッドが、残っている仕事を取っていく。
    auto run = [&] {
        try {
            for (std::size_t i = next++; i < count; i = next++) work(i);
        } catch (...) {
            next = count;  // 残りの仕事は始めない
            const std::scoped_lock lock(error_mutex);
            if (!error) error = std::current_exception();
        }
    };
    {
        std::vector<std::jthread> workers;  // 壊されるときに、終わるのを待つ
        const std::size_t extra = std::min<std::size_t>(threads, count);
        for (std::size_t i = 1; i < extra; ++i) workers.emplace_back(run);
        run();  // 呼び出したスレッドも働く
    }
    if (error) std::rethrow_exception(error);
}

}  // namespace minilink
