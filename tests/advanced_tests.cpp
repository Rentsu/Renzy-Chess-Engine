#include "renzy/search.hpp"

#include <iostream>
#include <random>
#include <stdexcept>
#include <unordered_set>

using namespace renzy::chess;

namespace {

unsigned checks = 0;

void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void check_pv(Position position, const SearchResult& result) {
    check(!result.pv.empty() && result.best_move == result.pv.front(),
          "PV starts with best move");
    for (const auto& move : result.pv) {
        check(position.play(move), "Every PV move is legal");
    }
}

// Exhaustive forced-mate oracle; independent of evaluation and search pruning.
bool forced_mate(const Position& position, Color attacker, unsigned plies) {
    const auto moves = position.legal_moves();
    if (moves.empty()) {
        return position.turn() != attacker &&
               position.in_check(position.turn());
    }
    if (plies == 0) return false;
    for (const auto& move : moves) {
        auto child = position;
        child.play(move);
        const bool wins = forced_mate(child, attacker, plies - 1);
        if (position.turn() == attacker && wins) return true;
        if (position.turn() != attacker && !wins) return false;
    }
    return position.turn() != attacker;
}

} // namespace

int main() {
    try {
        const auto start = Position::start();
        SearchLimits limits{6};
        auto legacy = search(start, limits);
        limits.advanced = true;
        auto advanced = search(start, limits);
        check(legacy.completed && advanced.completed, "Depth six complete");
        check(advanced.nodes < legacy.nodes, "Opening reduction effective");
        check(advanced.score == legacy.score, "Opening score preserved");
        check(advanced.best_move == legacy.best_move, "Opening move preserved");
        check(advanced.reductions > 0 && advanced.reduction_researches > 0,
              "LMR and verification exercised");
        check_pv(start, advanced);

        for (const auto& fen : {
            "r1bqkb1r/pp2p3/2np4/5p1p/1PNP2n1/P1P1B2N/4P1PP/R2QKB1R b Qkq - 0 13",
            "rnbqkb1r/pp1ppppp/2p4n/8/2B5/4PN2/PPPP1PPP/RNBQK2R b KQkq - 3 3"
        }) {
            const auto pos = Position::from_fen(fen);
            SearchLimits shallow{1, 100000, 0, 1};
            const auto baseline = search(pos, shallow);
            shallow.advanced = true;
            const auto improved = search(pos, shallow);
            shallow.advanced = false;
            shallow.quiescence_depth = 6;
            const auto reference = search(pos, shallow);
            check(improved.check_extensions > 0, "Check extension exercised");
            check(!(baseline.best_move == reference.best_move),
                  "Shallow baseline differs from deeper reference");
            check(improved.best_move == reference.best_move &&
                  improved.score == reference.score,
                  "Extension recovers deeper quiescence result");
            check_pv(pos, improved);
        }

        // Generate KQK positions from legal king/queen placements. Confirm
        // forced mate in two with an exhaustive independent oracle.
        std::mt19937 rng(7007);
        unsigned mates = 0;
        std::unordered_set<std::string> fixtures;
        for (unsigned attempt = 0; attempt < 20000 && mates < 60; ++attempt) {
            std::array<char, 64> board{};
            const auto wk = rng() % 64;
            const auto bk = rng() % 64;
            const auto q = rng() % 64;
            if (wk == bk || wk == q || bk == q) continue;
            board[wk] = 'K'; board[bk] = 'k'; board[q] = 'Q';
            std::string fen;
            for (int rank = 7; rank >= 0; --rank) {
                unsigned empty = 0;
                for (int file = 0; file < 8; ++file) {
                    const char piece = board[rank * 8 + file];
                    if (!piece) { ++empty; continue; }
                    if (empty) fen += std::to_string(empty);
                    empty = 0;
                    fen += piece;
                }
                if (empty) fen += std::to_string(empty);
                if (rank) fen += '/';
            }
            fen += " w - - 0 1";
            try {
                const unsigned plies = mates < 48 ? 3 : 5;
                if (fixtures.count(fen)) continue;
                const auto pos = Position::from_fen(fen);
                if (pos.in_check(Color::Black) || pos.in_check(Color::White) ||
                    forced_mate(pos, Color::White, plies - 2) ||
                    !forced_mate(pos, Color::White, plies)) continue;
                SearchLimits mate_limits{plies};
                mate_limits.advanced = true;
                mate_limits.draw_rules = true;
                mate_limits.see_ordering = true;
                mate_limits.aspiration = true;
                mate_limits.null_move = true;
                mate_limits.clustered_hash = true;
                mate_limits.adaptive_lmr = true;
                mate_limits.positional = true;
                mate_limits.endgame = true;
                mate_limits.continuation = true;
                mate_limits.singular = true;
                mate_limits.late_prune = true;
                mate_limits.q_prune = true;
                mate_limits.mate_safety = true;
                mate_limits.fast_picker = true;
                mate_limits.hash_age = true;
                const auto result = search(pos, mate_limits);
                if (!result.completed || result.score != mate_score - static_cast<int>(plies))
                    std::cerr << "Fixture " << fen << " plies " << plies
                              << " score " << result.score << " nodes " << result.nodes
                              << " depth " << result.completed_depth << '\n';
                check(result.completed && result.score == mate_score - static_cast<int>(plies),
                      "Shortest forced mate scored exactly");
                auto child = pos;
                check(result.best_move && child.play(*result.best_move) &&
                      forced_mate(child, Color::White, plies - 1),
                      "Selected move forces shortest mate");
                check_pv(pos, result);
                fixtures.insert(fen);
                ++mates;
            } catch (const std::invalid_argument&) {
                // Random placement may be structurally illegal.
            }
        }
        check(mates == 60, "60 distinct independent mate fixtures");

        std::atomic<bool> stop{false};
        limits.stop = &stop;
        unsigned callbacks = 0;
        SearchResult last;
        limits.on_iteration = [&](const SearchResult& result) {
            ++callbacks;
            last = result;
            if (result.completed_depth == 3) stop.store(true);
        };
        const auto interrupted = search(start, limits);
        check(callbacks == 3 && !interrupted.completed &&
              interrupted.completed_depth == 3 &&
              interrupted.best_move == last.best_move &&
              interrupted.score == last.score, "Stop preserves iteration");
        check_pv(start, interrupted);
        limits.on_iteration = {};
        auto fallback = search(start, limits);
        check(fallback.completed_depth == 0 && fallback.best_move.has_value(),
              "Pre-cancelled legal fallback");
        limits.stop = nullptr;
        limits.nodes = 100;
        auto capped = search(start, limits);
        check(capped.nodes == 100 && !capped.completed, "Advanced exact node cap");
        limits.nodes = 1000000;
        limits.time_limit = std::chrono::milliseconds(1);
        auto timed = search(start, limits);
        check(timed.best_move.has_value() && !timed.completed, "Deadline");
        check_pv(start, timed);

        std::cout << "PASS: " << checks << " advanced assertions; "
                  << mates << " oracle-verified mate positions (48 mate-in-two, 12 mate-in-three)\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
