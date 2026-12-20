#include "renzy/move_picker.hpp"
#include "renzy/search.hpp"
#include "renzy/time_control.hpp"
#include "renzy/transposition.hpp"

#include <algorithm>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>

using namespace renzy::chess;
using namespace std::chrono_literals;

namespace {
unsigned checks = 0;
void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

SearchLimits configured(unsigned depth) {
    SearchLimits limits{depth, 3000000};
    limits.advanced = true;
    limits.draw_rules = true;
    limits.see_ordering = true;
    limits.aspiration = true;
    limits.null_move = true;
    limits.clustered_hash = true;
    limits.adaptive_lmr = true;
    limits.positional = true;
    limits.endgame = true;
    limits.continuation = true;
    limits.mate_safety = true;
    return limits;
}

void verify_pv(Position position, const SearchResult& result) {
    check(result.best_move && !result.pv.empty() &&
          result.best_move == result.pv.front(), "PV starts with best move");
    for (const auto& move : result.pv) check(position.play(move), "Legal PV");
}
} // namespace

int main() {
    try {
        // Equal-score ties keep generated order, even after lazy selection.
        std::mt19937 rng(13013);
        MovePicker picker;
        for (unsigned test = 0; test < 500; ++test) {
            const unsigned n = rng() % 300;
            std::vector<Move> moves;
            std::vector<int> scores;
            for (unsigned i = 0; i < n; ++i) {
                moves.push_back({static_cast<int>(i / 64), static_cast<int>(i % 64)});
                scores.push_back(static_cast<int>(rng() % 13) - 6);
            }
            std::vector<std::size_t> reference;
            for (unsigned i = 0; i < n; ++i) reference.push_back(i);
            const auto rating = [&](const Move& m) { return scores[m.from * 64 + m.to]; };
            std::stable_sort(reference.begin(), reference.end(), [&](auto a, auto b) {
                return scores[a] > scores[b];
            });
            std::optional<Move> hint;
            if (n && test % 2) {
                const auto index = rng() % n;
                hint = moves[index];
                const auto found = std::find(reference.begin(), reference.end(), index);
                std::rotate(reference.begin(), found, found + 1);
            }
            picker.reset(moves, hint, rating);
            for (auto expected : reference) check(picker.next() == expected, "Picker matches stable sort");
        }

        // Random positions, multiple searches, identical result and node counts.
        auto position = Position::start();
        for (unsigned i = 0; i < 60; ++i) {
            if (position.legal_moves().empty()) position = Position::start();
            auto moves = position.legal_moves();
            check(position.play(moves[rng() % moves.size()]), "Generated move legal");
            if (position.legal_moves().empty()) position = Position::start();
            auto limits = configured(3);
            const auto legacy = search(position, limits);
            limits.fast_picker = true;
            const auto fast = search(position, limits);
            check(legacy.nodes == fast.nodes && legacy.score == fast.score &&
                  legacy.best_move == fast.best_move && legacy.pv == fast.pv,
                  "Fast picker preserves nodes, score, move and PV");
            verify_pv(position, fast);
        }
        auto limits = configured(7);
        const auto start = Position::start();
        const auto legacy = search(start, limits);
        limits.fast_picker = true;
        const auto fast = search(start, limits);
        check(fast.completed && fast.nodes == legacy.nodes && fast.score == legacy.score &&
              fast.best_move == legacy.best_move && fast.picker_nodes > 0 &&
              fast.picker_moves > 0, "Deep picker equivalence");
        verify_pv(start, fast);

        const auto fixed = clock_budget(1000, 100, 20, 20);
        check(fixed.soft == 97ms && fixed.hard == 291ms, "Clock target and hard limit");
        check(adjusted_soft(fixed, 0, false) == 194ms, "Unstable move extends soft");
        check(adjusted_soft(fixed, 3, false) == 73ms, "Stable move reduces soft");
        check(adjusted_soft(fixed, 5, true) == 194ms, "Score volatility extends soft");
        for (std::uint64_t remaining : {0, 1, 2, 10, 100, 1000, 60000, 86400000}) {
            for (std::uint64_t moves : {0, 1, 10, 30, 1000, 10000}) {
                for (std::uint64_t inc : {0, 50, 1000, 86400000}) {
                    const auto budget = clock_budget(remaining, inc, moves, 20);
                    check(budget.soft.count() > 0 && budget.soft <= budget.hard &&
                          budget.hard.count() <= static_cast<std::int64_t>(std::max<std::uint64_t>(1, remaining)),
                          "Bounded clock allocation");
                    check(adjusted_soft(budget, 0, true) <= budget.hard,
                          "Adjusted soft bounded by hard");
                }
            }
        }
        // Deterministic soft stop using the callback to consume time.
        limits = configured(12);
        limits.fast_picker = true;
        limits.soft_time_limit = 1ms;
        limits.time_limit = 500ms;
        limits.on_iteration = [](const SearchResult&) {
            const auto until = std::chrono::steady_clock::now() + 4ms;
            while (std::chrono::steady_clock::now() < until) {}
        };
        const auto soft = search(start, limits);
        check(soft.soft_stopped && soft.completed_depth == 1 && !soft.completed,
              "Soft stop preserves completed iteration");
        verify_pv(start, soft);
        limits.on_iteration = {};
        limits.soft_time_limit = 0ms;
        limits.time_limit = 1ms;
        const auto hard = search(start, limits);
        check(!hard.completed && hard.best_move && !hard.soft_stopped, "Hard fallback");
        verify_pv(start, hard);

        // A fresh deep entry survives a low-quality collision; after aging,
        // a useful new entry may replace it. Context still must match.
        TranspositionTable table(2 * (sizeof(HashEntry) + 1), true, true);
        table.store({0, 10, 8, Bound::Exact, false, true, Move{0, 1}, 1});
        table.store({2, 20, 8, Bound::Exact, false, true, Move{0, 2}, 2});
        table.store({4, 30, 1, Bound::Upper, true, true, std::nullopt, 3});
        check(table.find(0, 1) && table.find(2, 2) && !table.find(4, 3) &&
              table.rejections() == 1, "Fresh strong hash entries protected");
        for (unsigned i = 0; i < 16; ++i) table.new_generation();
        table.store({4, 40, 2, Bound::Exact, false, true, Move{0, 3}, 3});
        check(table.find(4, 3) && table.find(4, 3)->score == 40,
              "Old entry replaced by fresh candidate");
        check(table.bytes() <= 2 * (sizeof(HashEntry) + 1), "Age bytes budgeted");
        limits = configured(6);
        limits.fast_picker = limits.hash_age = true;
        const auto aged = search(start, limits);
        check(aged.completed && aged.hash_rejections > 0, "Age-aware hash exercised");
        verify_pv(start, aged);

        std::cout << "PASS: " << checks << " mobile search assertions\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
