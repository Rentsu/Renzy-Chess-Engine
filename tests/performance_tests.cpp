#include "renzy/search.hpp"
#include "renzy/transposition.hpp"

#include <algorithm>
#include <iostream>
#include <random>
#include <stdexcept>

using namespace renzy::chess;

namespace {

unsigned checks = 0;
unsigned positions = 0;

void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

bool tactical(const Position& position, const Move& move) {
    const Bitboard from = Bitboard{1} << move.from;
    const Bitboard to = Bitboard{1} << move.to;
    const bool pawn = position.pieces(position.turn(), Piece::Pawn) & from;
    return move.promotion != Piece::None ||
           ((position.occupied(Color::White) | position.occupied(Color::Black)) & to) ||
           (pawn && move.from % 8 != move.to % 8);
}

void verify(const Position& position) {
    ++positions;
    const auto reference = position.legal_moves_reference();
    const auto fast = position.legal_moves();
    check(fast == reference, "Fast legal moves equal copy-and-check reference");
    check(position.has_legal_move() == !reference.empty(), "Legal existence");
    auto expected = reference;
    expected.erase(std::remove_if(expected.begin(), expected.end(), [&](const Move& m) {
        return !tactical(position, m);
    }), expected.end());
    check(position.legal_tactical_moves() == expected, "Tactical generation equality");
    const auto a = evaluate_details(position);
    const auto b = evaluate_details_reference(position);
    check(a.material == b.material && a.placement == b.placement &&
          a.phase == b.phase, "Incremental base components exact");
    check(a.pawns == b.pawns && a.mobility == b.mobility &&
          a.bishop_pair == b.bishop_pair && a.rook_activity == b.rook_activity &&
          a.king_safety == b.king_safety && a.white_score() == b.white_score(),
          "Full evaluation exact");
    for (auto color : {Color::White, Color::Black}) {
        Bitboard occupied = 0;
        for (unsigned i = 0; i < 6; ++i) {
            occupied |= position.pieces(color, static_cast<Piece>(i));
        }
        check(occupied == position.occupied(color), "Incremental occupancy exact");
    }
    const auto restored = Position::from_fen(position.fen());
    check(restored.key() == position.key() &&
          restored.base_evaluation().phase == position.base_evaluation().phase &&
          restored.base_evaluation().material == position.base_evaluation().material &&
          restored.base_evaluation().placement == position.base_evaluation().placement,
          "FEN rebuild matches incremental state");
}

SearchLimits modern(unsigned depth) {
    SearchLimits limits{depth};
    limits.advanced = true;
    limits.draw_rules = true;
    limits.see_ordering = true;
    limits.aspiration = true;
    limits.null_move = true;
    return limits;
}

void pv(Position position, const SearchResult& result) {
    check(result.best_move.has_value() && !result.pv.empty() &&
          result.pv.front() == *result.best_move, "PV root");
    for (auto move : result.pv) check(position.play(move), "Legal PV");
}

} // namespace

int main() {
    try {
        for (const auto& fen : {
            "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
            "k3r3/8/8/3pP3/8/8/8/4K3 w - d6 0 1",
            "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1",
            "4k3/P6P/8/8/8/8/p6p/4K3 w - - 0 1",
            "7k/6Q1/6K1/8/8/8/8/8 b - - 0 1",
            "7k/5Q2/6K1/8/8/8/8/8 b - - 0 1",
            "4k3/8/8/8/1b6/8/4r3/4K3 w - - 0 1",
            "3qk3/4b3/8/8/4R3/8/8/4K3 b - - 0 1",
            "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"
        }) {
            const auto position = Position::from_fen(fen);
            verify(position);
            for (const auto& move : position.legal_moves_reference()) {
                auto child = position;
                check(child.play(move), "Special move legal");
                verify(child);
            }
        }

        std::mt19937 random(9009);
        for (unsigned game = 0; game < 100; ++game) {
            auto position = Position::start();
            for (unsigned ply = 0; ply < 100; ++ply) {
                verify(position);
                const auto moves = position.legal_moves_reference();
                if (moves.empty()) break;
                check(position.play(moves[random() % moves.size()]), "Random move legal");
            }
        }

        // A two-entry bucket can retain different history contexts for one key.
        TranspositionTable table(2 * sizeof(HashEntry), true);
        table.store({1, 100, 8, Bound::Exact, false, true, {}, 11});
        table.store({1, 200, 2, Bound::Lower, true, true, {}, 22});
        check(table.find(1, 11) && table.find(1, 11)->score == 100 &&
              table.find(1, 22) && table.find(1, 22)->score == 200,
              "Cluster retains both contexts");
        check(table.bytes() == 2 * sizeof(HashEntry), "Cluster memory budget");
        table.store({2, 300, 3, Bound::Exact, false, true, {}, 33});
        check(table.find(1, 11) && table.find(1, 11)->context == 11 &&
              table.find(2, 33) && table.find(2, 33)->score == 300,
              "Replacement keeps stronger entry");
        check(!table.find(3), "No false hit");
        check(table.find(1, 22)->context != 22, "Wrong context is only hint");
        table.store({1, 10, 3, Bound::Upper, false, true, {}, 11});
        check(table.find(1, 11)->score == 100, "Protect deeper exact bound");

        auto limits = modern(7);
        const auto start = Position::start();
        auto baseline = search(start, limits);
        limits.clustered_hash = true;
        limits.adaptive_lmr = true;
        auto improved = search(start, limits);
        check(improved.completed && baseline.completed, "Depth seven completed");
        check(improved.nodes < baseline.nodes, "Node reduction on opening");
        check(improved.score == baseline.score && improved.best_move == baseline.best_move,
              "Opening result unchanged");
        check(improved.deep_reductions > 0, "Adaptive LMR exercised");
        pv(start, improved);

        const auto middle = Position::from_fen(
            "r1bq1rk1/ppp2ppp/2n2n2/2bp4/3P4/2N1PN2/PPQ1BPPP/R1B2RK1 w - - 0 9");
        limits.depth = 5;
        limits.futility = true;
        auto pruned = search(middle, limits);
        check(pruned.completed && pruned.futility_skips > 0, "Experimental futility exercised");
        pv(middle, pruned);
        limits.depth = 7;
        limits.nodes = 200;
        auto partial = search(start, limits);
        check(!partial.completed && partial.nodes == 200, "Exact shared node cap");
        pv(start, partial);

        std::cout << "PASS: " << checks << " performance assertions on "
                  << positions << " differential positions\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
