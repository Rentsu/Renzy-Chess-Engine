#include "renzy/transposition.hpp"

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

void roundtrip(const Position& position) {
    auto rebuilt = Position::from_fen(position.fen());
    check(position.key() == rebuilt.key(), "Incremental key matches FEN");
}

void play(Position& position, const char* move) {
    check(position.play(move), "Fixture move legal");
    roundtrip(position);
}

} // namespace

int main() {
    try {
        auto a = Position::start();
        auto b = a;
        play(a, "g1f3");
        play(a, "g8f6");
        play(a, "b1c3");
        play(a, "b8c6");
        play(b, "b1c3");
        play(b, "b8c6");
        play(b, "g1f3");
        play(b, "g8f6");
        check(a.key() == b.key(), "Transposed move order");
        play(a, "f3g1");
        play(a, "f6g8");
        play(a, "c3b1");
        play(a, "c6b8");
        check(a.key() == Position::start().key(), "Counters excluded");

        auto p = Position::from_fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
        auto no_rights = Position::from_fen(
            "r3k2r/8/8/8/8/8/8/R3K2R w - - 0 1");
        auto other_side = Position::from_fen(
            "r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1");
        check(p.key() != no_rights.key(), "Castling rights distinguished");
        check(p.key() != other_side.key(), "Side to move distinguished");
        play(p, "e1g1");
        play(p, "e8c8");
        p = Position::from_fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
        play(p, "a1a8");

        p = Position::from_fen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1");
        auto no_ep = Position::from_fen(
            "4k3/8/8/3pP3/8/8/8/4K3 w - - 0 1");
        check(p.key() != no_ep.key(), "En passant target distinguished");
        play(p, "e5d6");
        for (auto move : {"a7a8q", "a7a8r", "a7a8b", "a7a8n"}) {
            p = Position::from_fen("7k/P7/8/8/8/8/8/4K3 w - - 0 1");
            play(p, move);
        }

        std::mt19937 rng(4004);
        for (unsigned game = 0; game < 40; ++game) {
            p = Position::start();
            for (unsigned ply = 0; ply < 150; ++ply) {
                auto moves = p.legal_moves();
                if (moves.empty()) break;
                auto before = p.key();
                check(!p.play("a9b2") && p.key() == before,
                      "Illegal move leaves key unchanged");
                check(p.play(moves[rng() % moves.size()]), "Random legal move");
                roundtrip(p);
            }
        }

        TranspositionTable disabled(0);
        disabled.store({0, 10, 1, Bound::Exact, false, true, std::nullopt});
        check(!disabled.find(0) && disabled.bytes() == 0, "Disabled table");

        // One slot forces an index collision with different full keys.
        TranspositionTable one(sizeof(HashEntry));
        check(!one.find(0), "Empty zero hash is not a hit");
        one.store({0, 10, 4, Bound::Exact, false, true, Move{0, 1}});
        check(one.find(0) && one.find(0)->score == 10, "Zero key valid");
        one.store({0, 20, 2, Bound::Lower, false, true, std::nullopt});
        check(one.find(0)->score == 10, "Preserve deeper entry");
        one.store({0, 30, 4, Bound::Upper, false, true, std::nullopt});
        check(one.find(0)->score == 10, "Preserve exact entry");
        one.store({0, 40, 6, Bound::Exact, true, true, std::nullopt});
        check(one.find(0)->score == 10, "Preserve main search over quiet");
        one.store({1, 60, 3, Bound::Lower, true, true, std::nullopt});
        check(!one.find(0) && one.find(1) && one.find(1)->score == 60,
              "Collision cannot produce false full-key hit");

        for (unsigned ply = 0; ply < 25; ++ply) {
            for (int score : {mate_score - 32, -mate_score + 32, -500, 0, 500}) {
                auto encoded = encode_score(score, ply);
                check(decode_score(encoded, ply) == score, "Mate roundtrip");
            }
        }
        check(decode_score(encode_score(mate_score - 7, 3), 5) ==
              mate_score - 9, "Winning mate adjusted for new ply");
        check(decode_score(encode_score(-mate_score + 7, 3), 5) ==
              -mate_score + 9, "Losing mate adjusted for new ply");

        auto initial = Position::start();
        auto off = search(initial, {5, 1000000, 0, 6, true, 0});
        auto on = search(initial, {5, 1000000, 0, 6, true, 4});
        check(off.completed && on.completed, "Benchmark completed");
        check(off.score == on.score, "Cache preserves benchmark score");
        check(off.hash_hits == 0 && off.hash_bytes == 0, "Cache disabled");
        check(on.hash_hits > 0 && on.hash_cutoffs > 0, "Cache reused");
        check(on.hash_bytes <= 4 * 1024 * 1024, "Memory cap");

        p = initial;
        for (unsigned i = 0; i < 24; ++i) {
            auto moves = p.legal_moves();
            if (moves.empty()) p = initial;
            else p.play(moves[rng() % moves.size()]);
            off = search(p, {3, 1000000, 17, 3, true, 0});
            on = search(p, {3, 1000000, 17, 3, true, 1});
            check(off.completed && on.completed, "Random search complete");
            check(off.score == on.score, "Cached and uncached scores equal");
            check(on.hash_cutoffs <= on.hash_hits &&
                  on.hash_hits <= on.nodes, "Cache statistics sane");
            auto child = p;
            check(on.best_move && child.play(*on.best_move), "Cached move legal");
        }

        bool rejected = false;
        try {
            search(initial, {1, 1000, 0, 6, true, 65});
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        check(rejected, "Reject oversized cache");

        std::cout << "PASS: " << checks << " hash assertions\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
