#include "minilink_core/stage_timer.h"

#include <algorithm>
#include <format>
#include <iterator>

namespace minilink {

void StageTimer::start(std::string_view name) {
    stop();
    const auto it = std::ranges::find(stages_, name, &Stage::name);
    current_ = static_cast<std::size_t>(it - stages_.begin());
    if (it == stages_.end()) stages_.push_back({std::string(name)});
    started_ = Clock::now();
}

void StageTimer::stop() {
    if (current_ == SIZE_MAX) return;
    stages_[current_].time += Clock::now() - started_;
    current_ = SIZE_MAX;
}

std::string StageTimer::report() {
    stop();
    using Milliseconds = std::chrono::duration<double, std::milli>;
    std::string out;
    Clock::duration total{};
    for (const Stage& stage : stages_) {
        total += stage.time;
        std::format_to(std::back_inserter(out), "{:<20}{:>9.1f} ms\n", stage.name,
                       Milliseconds(stage.time).count());
    }
    std::format_to(std::back_inserter(out), "{:<20}{:>9.1f} ms\n", "total",
                   Milliseconds(total).count());
    return out;
}

}  // namespace minilink
