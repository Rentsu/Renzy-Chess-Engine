#ifndef RENZY_TIME_CONTROL_HPP
#define RENZY_TIME_CONTROL_HPP

#include <algorithm>
#include <chrono>
#include <cstdint>

namespace renzy::chess {

struct TimeBudget {
    std::chrono::milliseconds soft{0};
    std::chrono::milliseconds hard{0};
};

// All inputs are milliseconds. Bound arithmetic for malformed UCI clocks.
inline TimeBudget clock_budget(std::uint64_t remaining, std::uint64_t increment,
                               std::uint64_t moves_to_go, unsigned overhead) {
    constexpr std::uint64_t maximum = 86400000;
    remaining = std::min(remaining, maximum);
    increment = std::min(increment, maximum);
    moves_to_go = std::clamp<std::uint64_t>(moves_to_go, 1, 1000);
    if (remaining <= 1) return {std::chrono::milliseconds(1),
                                std::chrono::milliseconds(1)};
    const auto reserve = std::min(remaining - 1,
        std::max<std::uint64_t>(overhead, std::min<std::uint64_t>(100, remaining / 20)));
    const auto available = remaining - reserve;
    const auto target = std::clamp(available / moves_to_go + increment / 2,
                                   std::uint64_t{1}, available);
    const auto hard = std::min(available, target * 3);
    return {std::chrono::milliseconds(target), std::chrono::milliseconds(hard)};
}

inline std::chrono::milliseconds adjusted_soft(TimeBudget budget,
                                               unsigned stable, bool volatile_score) {
    if (budget.soft.count() <= 0) return std::chrono::milliseconds(0);
    const auto target = volatile_score || stable == 0
        ? (budget.soft > budget.hard / 2 ? budget.hard : budget.soft * 2)
        : stable >= 3 ? budget.soft - budget.soft / 4 : budget.soft;
    return std::min(budget.hard, std::max(std::chrono::milliseconds(1), target));
}

} // namespace renzy::chess

#endif
