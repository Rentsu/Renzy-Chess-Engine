#include "renzy/search.hpp"
#include "renzy/transposition.hpp"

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

Move find(const Position& position, const std::string& uci) {
    for (const auto& move : position.legal_moves()) {
        if (move.uci() == uci) return move;
    }
    throw std::runtime_error("Fixture move illegal: " + uci);
}

void see(const char* fen, const char* move, int expected) {
    const auto position = Position::from_fen(fen);
    const auto original = position.fen();
    check(position.static_exchange(find(position, move)) == expected,
          "Static exchange value");
    check(position.fen() == original, "SEE does not mutate input");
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

void legal_pv(Position position, const SearchResult& result) {
    check(!result.pv.empty() && result.best_move == result.pv.front(),
          "Legal PV root");
    for (const auto& move : result.pv) {
        check(position.play(move), "Every PV move legal");
    }
}

} // namespace

int main() {
    try {
        // No capturer, pinned capturer, and legal en passant.
        for (const auto& fixture : {
            "4k3/8/8/3p4/8/8/8/4K3 w - d6 0 1",
            "k3r3/8/8/3pP3/8/8/8/4K3 w - d6 0 1",
            "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1"
        }) {
            auto pos = Position::from_fen(fixture);
            std::string fen = fixture;
            fen.replace(fen.find("d6"), 2, "-");
            auto no_ep = Position::from_fen(fen);
            bool legal = false;
            for (auto move : pos.legal_moves()) {
                if (move.uci() == "e5d6") legal = true;
            }
            check(pos.key() != no_ep.key(), "Raw EP hash preserved");
            check((pos.repetition_key() != no_ep.repetition_key()) == legal,
                  "Repetition identity depends on legal EP");
        }

        auto cycle = Position::start();
        auto limits = modern(3);
        for (int i = 0; i < 2; ++i) {
            for (const auto& move : {"g1f3", "g8f6", "f3g1", "f6g8"}) {
                limits.prior_keys.push_back(cycle.repetition_key());
                check(cycle.play(move), "Knight cycle legal");
            }
            auto result = search(cycle, limits);
            check((result.draw_nodes == 1 && result.completed_depth == 0) == (i == 1),
                  "Only third occurrence adjudicated at root");
        }
        auto no_history = modern(3);
        check(search(cycle, no_history).completed_depth == 3,
              "FEN without supplied history cannot claim repetition");
        // A fourth occurrence supplied through history remains a draw.
        auto third = search(cycle, limits);
        check(third.score == 0 && third.best_move && third.completed,
              "Claimable repetition has legal UCI move");

        for (const auto& fen : {
            "4k3/8/8/8/8/8/8/4K3 w - - 0 1",
            "4k3/8/8/8/8/8/8/2B1K3 w - - 0 1",
            "4k3/8/8/8/8/8/8/2N1K3 w - - 0 1",
            "4kb2/8/8/8/8/8/8/2B1K3 w - - 0 1"
        }) {
            auto pos = Position::from_fen(fen);
            check(pos.insufficient_material(), "Dead material");
            auto result = search(pos, modern(3));
            check(result.completed && result.score == 0 && result.draw_nodes == 1,
                  "Dead material root draw");
        }
        for (const auto& fen : {
            "4k3/8/8/8/8/8/8/2NNK3 w - - 0 1",
            "4k3/8/8/8/8/8/8/2BNK3 w - - 0 1",
            "4k1b1/8/8/8/8/8/8/2B1K3 w - - 0 1",
            "4k3/8/8/8/8/8/4P3/4K3 w - - 0 1"
        }) {
            check(!Position::from_fen(fen).insufficient_material(),
                  "Not automatically dead");
        }

        const auto fifty = Position::from_fen(
            "4k3/8/8/8/8/8/8/R3K3 w - - 100 51");
        check(search(fifty, modern(3)).draw_nodes == 1, "50-move root draw");
        const auto near = Position::from_fen(
            "4k3/8/8/8/8/8/8/R3K3 w - - 99 51");
        auto forced = modern(2);
        forced.root_moves = {find(near, "a1a2")};
        check(search(near, forced).score == 0, "50-move rule inside search");
        auto mate = Position::from_fen("7k/6Q1/6K1/8/8/8/8/8 b - - 100 51");
        check(search(mate, modern(3)).score == -mate_score,
              "Checkmate overrides draw");
        const auto mate_next = Position::from_fen(
            "7k/5Q2/6K1/8/8/8/8/8 w - - 99 51");
        check(search(mate_next, modern(2)).score == mate_score - 1,
              "Mate on move 50 beats draw");

        see("4k3/8/8/3q4/4P3/8/8/4K3 w - - 0 1", "e4d5", 900);
        see("7k/8/2p5/3r4/4Q3/8/8/K7 w - - 0 1", "e4d5", -400);
        see("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1", "e5d6", 100);
        see("7k/P7/8/8/8/8/8/4K3 w - - 0 1", "a7a8q", 800);
        // The e7 pawn is pinned to the king by the white rook.
        see("4k3/4p3/3r4/2Q5/8/8/8/4R1K1 w - - 0 1", "c5d6", 500);

        const auto start = Position::start();
        auto full = modern(6);
        full.aspiration = false;
        full.null_move = false;
        auto exact_window = search(start, full);
        full.aspiration = true;
        auto aspiration = search(start, full);
        check(aspiration.completed && exact_window.completed &&
              aspiration.score == exact_window.score,
              "Aspiration recovers full-window score");
        check(aspiration.aspiration_retries > 0, "Aspiration retry exercised");
        legal_pv(start, aspiration);
        const auto middle = Position::from_fen(
            "r1bq1rk1/ppp2ppp/2n2n2/2bp4/3P4/2N1PN2/PPQ1BPPP/R1B2RK1 w - - 0 9");
        auto null = search(middle, modern(5));
        check(null.completed && null.null_probes > 0 && null.null_cutoffs > 0,
              "Null move cutoff exercised");
        legal_pv(middle, null);
        auto end = search(Position::from_fen(
            "8/8/8/4k3/8/3K4/4P3/8 w - - 0 1"), modern(6));
        check(end.null_probes == 0, "No null move in pawn endgame");
        auto capped = modern(7);
        capped.nodes = 200;
        auto partial = search(start, capped);
        check(partial.nodes == 200 && !partial.completed, "Exact shared cap");
        legal_pv(start, partial);

        // Same board / distinct contexts may share hints but not bounds.
        TranspositionTable table(4096);
        table.store({7, 50, 3, Bound::Exact, false, true, find(start, "e2e4"), 11});
        table.store({7, 0, 2, Bound::Upper, false, true, find(start, "d2d4"), 22});
        check(table.find(7) && table.find(7)->context == 22,
              "Context-specific replacement");
        std::cout << "PASS: " << checks << " modern assertions\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
