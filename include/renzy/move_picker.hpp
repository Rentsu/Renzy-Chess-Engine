#ifndef RENZY_MOVE_PICKER_HPP
#define RENZY_MOVE_PICKER_HPP

#include "renzy/chess.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <optional>
#include <vector>

namespace renzy::chess {

// Reusable, deterministic picker. The TT move is first; the next few
// moves are selected lazily, and the remaining tail is sorted only if
// the node survives the early cutoffs. Original indices break all ties.
class MovePicker {
public:
    template<class Rate>
    void reset(const std::vector<Move>& moves, const std::optional<Move>& hint,
               Rate rate) {
        rated_.clear();
        rated_.reserve(moves.size());
        cursor_ = 0;
        for (std::size_t i = 0; i < moves.size(); ++i) {
            const int score = hint == moves[i]
                ? std::numeric_limits<int>::max() : rate(moves[i]);
            rated_.push_back({i, score});
        }
    }

    std::size_t next() {
        auto first = rated_.begin() + static_cast<std::ptrdiff_t>(cursor_);
        if (cursor_ < lazy_count) {
            const auto best = std::min_element(first, rated_.end(), better);
            std::iter_swap(first, best);
        } else if (cursor_ == lazy_count) {
            std::sort(first, rated_.end(), better);
        }
        return rated_[cursor_++].index;
    }

private:
    struct Rated {
        std::size_t index;
        int score;
    };
    static constexpr std::size_t lazy_count = 3;
    static bool better(const Rated& a, const Rated& b) {
        return a.score != b.score ? a.score > b.score : a.index < b.index;
    }
    std::vector<Rated> rated_;
    std::size_t cursor_ = 0;
};

} // namespace renzy::chess

#endif
