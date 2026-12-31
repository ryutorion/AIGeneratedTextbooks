#pragma once

#include <chrono>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace minilink {

// 処理の段階ごとに、かかった時間を合計する。
class StageTimer {
public:
    // 今の段階を終えて、name の段階を始める。同じ名前の時間は合計する。
    void start(std::string_view name);

    // 今の段階を終えて、始めた順に並べた表を作る。
    std::string report();

private:
    using Clock = std::chrono::steady_clock;

    struct Stage {
        std::string name;
        Clock::duration time{};
    };

    void stop();

    std::vector<Stage> stages_;
    std::size_t current_ = SIZE_MAX;
    Clock::time_point started_;
};

}  // namespace minilink
