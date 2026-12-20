#include "renzy/chess.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>

using namespace renzy::chess;

namespace {
unsigned checks = 0;

void check(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error(message);
    ++checks;
}

bool has(const Position& p, const std::string& uci) {
    for (const auto& m : p.legal_moves()) {
        if (m.uci() == uci) return true;
    }
    return false;
}

void expect_perft(const std::string& name, std::string_view fen,
                  std::initializer_list<std::uint64_t> expected) {
    auto p = Position::from_fen(fen);
    unsigned depth = 0;
    for (auto n : expected) {
        auto actual = p.perft(depth);
        std::cout << name << " depth " << depth << ": " << actual << '\n';
        check(actual == n, name + " perft mismatch at " + std::to_string(depth));
        ++depth;
    }
}

void invalid(std::string_view fen) {
    try {
        (void) Position::from_fen(fen);
    } catch (const std::invalid_argument&) {
        ++checks;
        return;
    }
    throw std::runtime_error("Accepted invalid FEN: " + std::string(fen));
}
} // namespace

int main() {
    try {
        expect_perft("Start", Position::start_fen,
                     {1, 20, 400, 8902, 197281, 4865609});
        expect_perft("Kiwipete",
                     "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/"
                     "2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
                     {1, 48, 2039, 97862, 4085603});
        expect_perft("Endgame", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
                     {1, 14, 191, 2812, 43238, 674624});
        expect_perft("Promotions",
                     "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/"
                     "q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
                     {1, 6, 264, 9467, 422333});
        expect_perft("Promotion mirror",
                     "r2q1rk1/pP1p2pp/Q4n2/bbp1p3/Np6/"
                     "1B3NBn/pPPP1PPP/R3K2R b KQ - 0 1",
                     {1, 6, 264, 9467, 422333});
        expect_perft("Position 5",
                     "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/"
                     "PPP1NnPP/RNBQK2R w KQ - 1 8",
                     {1, 44, 1486, 62379, 2103487});
        expect_perft("Position 6",
                     "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/"
                     "2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
                     {1, 46, 2079, 89890, 3894594});

        auto p = Position::start();
        check(p.fen() == Position::start_fen, "Start FEN roundtrip");
        check(p.pieces(Color::White, Piece::Pawn) == 0xff00, "Pawn bitboard");
        check(p.occupied(Color::Black) == 0xffff000000000000ULL, "Black bits");
        check(!p.play("e2e5") && p.fen() == Position::start_fen, "Illegal move");
        check(!p.play("a9b2") && !p.play("e2e4x"), "Bad coordinate");
        check(p.play("e2e4"), "Double pawn push");
        check(p.fen() ==
              "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1",
              "Pawn push FEN");
        check(p.play("a7a6") && p.play("e4e5") && p.play("d7d5"), "EP setup");
        check(p.play("e5d6"), "En passant");
        check(p.fen() == "rnbqkbnr/1pp1pppp/p2P4/8/8/8/PPPP1PPP/"
                         "RNBQKBNR b KQkq - 0 3", "EP capture FEN");
        p = Position::from_fen("k7/8/8/r4pPK/8/8/8/8 w - f6 0 1");
        check(!has(p, "g5f6"), "En passant exposes king");

        p = Position::from_fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
        check(has(p, "e1g1") && has(p, "e1c1"), "Both castles");
        check(p.play("e1g1"), "Castle king side");
        check(p.fen() == "r3k2r/8/8/8/8/8/8/R4RK1 b kq - 1 1", "Castle FEN");
        p = Position::from_fen("4kr2/8/8/8/8/8/8/R3K2R w KQ - 0 1");
        check(!has(p, "e1g1") && has(p, "e1c1"), "Castling through check");
        p = Position::from_fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
        check(p.play("a1a8"), "Rook capture");
        check(p.fen() == "R3k2r/8/8/8/8/8/8/4K2R b Kk - 0 1", "Rook rights");

        p = Position::from_fen("7k/P7/8/8/8/8/8/4K3 w - - 0 1");
        for (char c : std::string("qrbn")) {
            check(has(p, std::string("a7a8") + c), "All promotions");
        }
        check(!p.play("a7a8") && p.play("a7a8n"), "Mandatory underpromotion");
        check(p.pieces(Color::White, Piece::Knight) == (1ULL << 56),
              "Promotion bitboard");

        p = Position::from_fen("7k/6Q1/6K1/8/8/8/8/8 b - - 0 1");
        check(p.status() == Status::Checkmate && p.perft(1) == 0, "Checkmate");
        p = Position::from_fen("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1");
        check(p.status() == Status::Stalemate && p.perft(1) == 0, "Stalemate");
        p = Position::from_fen("4k3/8/8/8/8/8/4r3/4K3 w - - 0 1");
        check(p.status() == Status::Check && has(p, "e1e2"), "Check escape");
        invalid("8/8/8/8/8/8/8/8 w - - 0 1");
        invalid("4k3/8/8/8/8/8/8/4K3 w K - 0 1");
        invalid("4k3/8/8/8/8/8/8/4K3 w - e6 0 1");
        invalid("4k3/8/8/8/8/8/8/4K3 w - - -1 1");
        invalid("4k3/8/8/8/8/8/8/4K3 w - - 0 0");
        invalid("4k3/8/8/8/8/8/8/4K3 x - - 0 1");
        invalid("4k3/8/8/8/8/8/8/4K3 w - - 0 1 extra");
        invalid("4k3/8/8/8/8/8/8/P3K3 w - - 0 1");
        invalid("8/8/8/8/8/8/4k3/4K3 w - - 0 1");

        // Deterministic random legal games validate roundtrips and invariants.
        std::mt19937 rng(2026);
        unsigned plies = 0;
        for (unsigned game = 0; game < 40; ++game) {
            p = Position::start();
            for (unsigned ply = 0; ply < 140; ++ply) {
                auto moves = p.legal_moves();
                if (moves.empty()) break;
                auto reloaded = Position::from_fen(p.fen());
                check(reloaded.fen() == p.fen(), "FEN random roundtrip");
                check(reloaded.legal_moves() == moves, "Move list roundtrip");
                check((p.occupied(Color::White) & p.occupied(Color::Black)) == 0,
                      "Disjoint colors");
                auto turn = p.turn();
                check(p.play(moves[rng() % moves.size()]), "Legal move applies");
                check(!p.in_check(turn), "Mover king safe");
                ++plies;
            }
        }
        std::cout << "Random plies: " << plies << '\n';
        std::cout << "PASS: " << checks << " assertions\n";
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return EXIT_FAILURE;
    }
}
