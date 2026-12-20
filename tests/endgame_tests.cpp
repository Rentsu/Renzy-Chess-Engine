#include "renzy/search.hpp"
#include "renzy/endgame.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>

using namespace renzy::chess;

namespace {

unsigned checks = 0;

void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

int distance(int a, int b) {
    return std::max(std::abs(a % 8 - b % 8), std::abs(a / 8 - b / 8));
}

Position make_position(int wk, int bk, int pawn, bool white_turn,
                       bool black_pawn = false) {
    std::array<char, 64> board{};
    board[wk] = 'K';
    board[bk] = 'k';
    board[pawn] = black_pawn ? 'p' : 'P';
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
    return Position::from_fen(fen + (white_turn ? " w - - 0 1" : " b - - 0 1"));
}

// Independent transition verifier using engine legal moves and actual promoted
// positions instead of the retrograde generator's geometric model.
struct Outcome {
    bool win;
    unsigned plies;
};

Outcome child_outcome(const Position& parent, const Move& move) {
    auto child = parent;
    if (!child.play(move)) throw std::runtime_error("Reference move rejected");
    const auto table = probe_kpk(child);
    if (table.applicable) return {table.pawn_wins, table.conversion_plies + 1};
    if (move.promotion != Piece::Queen && move.promotion != Piece::Rook) {
        return {false, 0};
    }
    if (child.status() == Status::Checkmate) return {true, 1};
    if (child.status() == Status::Stalemate) return {false, 0};
    for (const auto& reply : child.legal_moves_reference()) {
        if (reply.to == move.to) return {false, 0};
    }
    return {true, 1};
}

SearchLimits current(unsigned depth) {
    SearchLimits limits{depth};
    limits.advanced = true;
    limits.draw_rules = true;
    limits.see_ordering = true;
    limits.aspiration = true;
    limits.null_move = true;
    limits.clustered_hash = true;
    limits.adaptive_lmr = true;
    limits.positional = true;
    limits.endgame = true;
    limits.fast_picker = true;
    return limits;
}

} // namespace

int main() {
    try {
        unsigned legal = 0, wins = 0, longest = 0;
        for (int rank = 1; rank <= 6; ++rank) {
            for (int file = 0; file < 4; ++file) {
                const int pawn = rank * 8 + file;
                for (int wk = 0; wk < 64; ++wk) {
                    for (int bk = 0; bk < 64; ++bk) {
                        if (wk == pawn || bk == pawn || distance(wk, bk) <= 1) continue;
                        for (bool white : {false, true}) {
                            if (white && bk / 8 == rank + 1 &&
                                std::abs(bk % 8 - file) == 1) continue;
                            const auto position = make_position(wk, bk, pawn, white);
                            const auto result = probe_kpk(position);
                            check(result.applicable && result.pawn_color == Color::White,
                                  "Canonical state recognized");
                            ++legal;
                            if (result.pawn_wins) {
                                ++wins;
                                longest = std::max(longest, result.conversion_plies);
                            }
                            auto moves = position.legal_moves_reference();
                            if (moves.empty()) {
                                check(result.pawn_wins == (!white && position.in_check(Color::Black)),
                                      "Terminal table outcome");
                                if (result.pawn_wins) check(result.conversion_plies == 0, "Mate distance zero");
                                continue;
                            }
                            bool any_win = false, all_win = true;
                            unsigned best = white ? std::numeric_limits<unsigned>::max() : 0;
                            for (const auto& move : moves) {
                                const auto next = child_outcome(position, move);
                                any_win |= next.win;
                                all_win &= next.win;
                                if (next.win) {
                                    best = white ? std::min(best, next.plies) : std::max(best, next.plies);
                                }
                            }
                            const bool expected = white ? any_win : all_win;
                            check(result.pawn_wins == expected, "WDL Bellman equation");
                            if (expected) {
                                check(result.conversion_plies == best, "Distance Bellman equation");
                            }
                        }
                    }
                }
            }
        }
        check(legal == 165676 && wins == 111282 && longest == 38,
              "Canonical table totals");

        std::mt19937 random(11011);
        unsigned mirrored = 0, searched = 0;
        for (unsigned attempt = 0; attempt < 5000 && mirrored < 1000; ++attempt) {
            const int wk = random() % 64, bk = random() % 64;
            const int pawn = 8 + random() % 48;
            const bool white = (random() % 2) != 0;
            if (wk == pawn || bk == pawn || distance(wk, bk) <= 1 ||
                (white && bk / 8 == pawn / 8 + 1 &&
                 std::abs(bk % 8 - pawn % 8) == 1)) continue;
            const auto position = make_position(wk, bk, pawn, white);
            const auto reflected = make_position(wk ^ 7, bk ^ 7, pawn ^ 7, white);
            const auto black = make_position(bk ^ 56, wk ^ 56, pawn ^ 56, !white, true);
            const auto a = probe_kpk(position), b = probe_kpk(reflected), c = probe_kpk(black);
            check(a.applicable && b.applicable && c.applicable &&
                  a.pawn_wins == b.pawn_wins && a.pawn_wins == c.pawn_wins &&
                  a.conversion_plies == b.conversion_plies &&
                  a.conversion_plies == c.conversion_plies &&
                  c.pawn_color == Color::Black, "Horizontal and color symmetry");
            ++mirrored;
            if (searched < 100 && position.has_legal_move() &&
                ((white && a.pawn_wins) || (!white && !a.pawn_wins))) {
                const auto result = search(position, current(3));
                check(result.best_move && result.completed, "KPK search completed");
                const auto next = child_outcome(position, *result.best_move);
                check(next.win == a.pawn_wins, "Search preserves optimal WDL");
                ++searched;
            }
        }
        check(mirrored == 1000 && searched == 100, "KPK sample coverage");

        const auto draw = Position::from_fen("k7/P7/2K5/8/8/8/8/8 w - - 0 1");
        const auto win = Position::from_fen("8/4P1k1/4K3/8/8/8/8/8 w - - 0 1");
        Evaluator evaluator(true, 64, true);
        check(probe_kpk(draw).applicable && !probe_kpk(draw).pawn_wins, "Rook pawn corner draw");
        check(evaluator.score(draw) == 0, "Exact draw evaluation");
        check(probe_kpk(win).pawn_wins && evaluator.score(win) > 0, "Promotion win");
        auto result = search(draw, current(4));
        check(result.score == 0 && result.best_move && result.kpk_draw_cutoffs > 0,
              "Theoretical draw cutoff retains root move");
        check(!probe_kpk(Position::start()).applicable, "KPK rejects middlegame");
        const auto near_clock = Position::from_fen("8/4P1k1/4K3/8/8/8/8/8 w - - 99 51");
        result = search(near_clock, current(2));
        check(result.best_move && result.best_move->from == 52, "Promotion resets 50-move clock");

        const auto underpromotion = Position::from_fen("8/k1P5/2K5/8/8/8/8/8 w - - 0 1");
        auto restricted = current(1);
        restricted.quiescence_depth = 0;
        for (const auto& move : underpromotion.legal_moves()) {
            if (move.promotion != Piece::None) restricted.root_moves.push_back(move);
        }
        result = search(underpromotion, restricted);
        check(result.best_move && result.best_move->uci() == "c7c8r",
              "Rook underpromotion avoids queen stalemate");
        const auto race = Position::from_fen("7k/8/P7/8/8/8/7p/4K3 w - - 0 1");
        const auto race_terms = endgame_terms(race, race.pieces(Color::White, Piece::Pawn),
                                              race.pieces(Color::Black, Piece::Pawn));
        // Black's pawn is closer to promotion unless the defending king intercepts.
        check(race_terms.race >= -90 && race_terms.race <= 90, "Race bonus bounded");
        const auto distant = Position::from_fen("7k/8/P7/8/8/8/7p/6K1 w - - 0 1");
        const auto fast = endgame_terms(distant, distant.pieces(Color::White, Piece::Pawn),
                                       distant.pieces(Color::Black, Piece::Pawn));
        check(fast.race > 0, "Uncatchable passer race rewarded");
        const auto opposition = Position::from_fen("8/8/4kp2/8/3PK3/8/8/8 w - - 0 1");
        check(endgame_terms(opposition, 0, 0).opposition < 0, "Direct opposition preference");
        const auto wrong = Position::from_fen("k7/P7/2K5/8/8/4B3/8/8 w - - 0 1");
        const auto right = Position::from_fen("k7/P7/2K5/8/8/3B4/8/8 w - - 0 1");
        check(endgame_terms(wrong, 0, 0).scale == 10 &&
              endgame_terms(right, 0, 0).scale == 100, "Wrong bishop corner scaling");
        const auto opposite = Position::from_fen("4k1b1/6p1/8/8/8/8/1P6/2B1K3 w - - 0 1");
        check(endgame_terms(opposite, 0, 0).scale == 70, "Opposite bishops scaling");
        EndgameWeights weights;
        weights.race = 0;
        check(endgame_terms(distant, distant.pieces(Color::White, Piece::Pawn),
                            distant.pieces(Color::Black, Piece::Pawn), weights).race == 0,
              "Weights independently tunable");

        std::cout << "PASS: " << checks << " endgame assertions; "
                  << legal << " canonical positions, " << wins << " wins, "
                  << legal - wins << " draws, max DTC " << longest
                  << ", " << searched << " optimal-WDL searches\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
