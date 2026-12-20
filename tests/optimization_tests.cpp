#include "renzy/search.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <random>
#include <stdexcept>

using namespace renzy::chess;

namespace {

unsigned checks = 0;

void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void compare(const Position& position, unsigned depth, unsigned hash,
             unsigned quiet_depth, std::uint32_t seed = 0) {
    SearchLimits limits{depth, 1000000, seed, quiet_depth, true, hash, false};
    auto baseline = search(position, limits);
    limits.optimized = true;
    auto optimized = search(position, limits);
    check(baseline.completed && optimized.completed, "Both modes complete");
    check(baseline.score == optimized.score, "PVS preserves exact root score");
    check(baseline.quiet_cutoffs == 0 && baseline.killer_cutoffs == 0 &&
          baseline.pvs_researches == 0, "Baseline disables heuristics");
    check(optimized.killer_cutoffs <= optimized.quiet_cutoffs &&
          optimized.quiet_cutoffs <= optimized.nodes, "Cutoff accounting");

    if (optimized.best_move) {
        auto child = position;
        check(child.play(*optimized.best_move), "Optimized move legal");
        // Search chosen child with identical main/quiet horizon, no heuristics.
        limits.depth = depth - 1;
        limits.optimized = false;
        limits.iterative = false;
        auto reply = search(child, limits);
        int expected = -reply.score;
        if (expected > mate_score - 1000) --expected;
        if (expected < -mate_score + 1000) ++expected;
        check(reply.completed && expected == optimized.score,
              "Selected move attains root score");
    } else {
        check(position.legal_moves().empty(), "Terminal has no move");
    }
}

} // namespace

int main() {
    try {
        const auto start = Position::start();
        for (unsigned hash : {0u, 4u}) {
            for (unsigned quiet : {0u, 3u}) {
                for (const auto& fen : {
                    Position::start_fen,
                    std::string_view("7k/8/2p5/3r4/4Q3/8/8/K7 w - - 0 1"),
                    std::string_view("4k3/8/8/8/8/8/4r3/4K3 w - - 0 1"),
                    std::string_view("7k/5Q2/6K1/8/8/8/8/8 w - - 0 1"),
                    std::string_view("7k/P7/8/8/8/8/8/4K3 w - - 0 1"),
                    std::string_view("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1")
                }) {
                    compare(Position::from_fen(fen), 3, hash, quiet, 17);
                }
            }
        }
        std::mt19937 rng(6006);
        auto position = start;
        for (unsigned i = 0; i < 30; ++i) {
            auto moves = position.legal_moves();
            if (moves.empty()) position = start;
            else position.play(moves[rng() % moves.size()]);
            compare(position, 3, i % 2 ? 1 : 0, 2, i);
        }

        auto baseline = search(start, {6, 1000000, 0, 6, true, 4, false});
        auto optimized = search(start, {6, 1000000, 0, 6, true, 4, true});
        check(baseline.completed && optimized.completed, "Benchmark complete");
        check(baseline.score == optimized.score, "Benchmark score identical");
        check(optimized.nodes < baseline.nodes, "Opening node reduction");
        check(optimized.killer_cutoffs > 0 && optimized.pvs_researches > 0,
              "Heuristics exercised");

        for (unsigned depth = 1; depth <= 4; ++depth) {
            auto done = search(start, {depth});
            for (unsigned extra : {0u, 1u, 3u, 13u}) {
                auto cap = done.nodes + extra;
                auto partial = search(start, {depth + 1, cap});
                check(!partial.completed && partial.nodes == cap,
                      "Aborted re-search obeys node budget");
                check(partial.completed_depth == depth &&
                      partial.best_move == done.best_move &&
                      partial.score == done.score,
                      "Aborted search keeps last iteration");
            }
        }

        std::cout << "Baseline depth 6: " << baseline.nodes << " nodes\n"
                  << "Optimized depth 6: " << optimized.nodes << " nodes\n"
                  << "Quiet cutoffs: " << optimized.quiet_cutoffs << '\n'
                  << "Killer cutoffs: " << optimized.killer_cutoffs << '\n'
                  << "PVS re-searches: " << optimized.pvs_researches << '\n'
                  << "PASS: " << checks << " optimization assertions\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
