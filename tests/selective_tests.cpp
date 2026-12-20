#include "renzy/search.hpp"

#include <atomic>
#include <iostream>
#include <stdexcept>

using namespace renzy::chess;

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
    limits.singular = true;
    limits.late_prune = true;
    limits.q_prune = true;
    limits.mate_safety = true;
    return limits;
}

void legal_pv(Position position, const SearchResult& result) {
    check(result.best_move && !result.pv.empty() &&
          result.best_move == result.pv.front(), "PV begins with best move");
    for (const auto& move : result.pv) check(position.play(move), "Legal PV move");
}
} // namespace

int main() {
    try {
        const auto start = Position::start();
        auto limits = configured(7);
        auto result = search(start, limits);
        check(result.completed, "Opening depth seven");
        check(result.counter_cutoffs && result.continuation_updates, "History exercised");
        check(result.late_prunes && result.q_prunes, "Both pruning paths exercised");
        check(result.singular_probes, "Singular verification exercised");
        legal_pv(start, result);
        const auto repeat = search(start, limits);
        check(repeat.nodes == result.nodes && repeat.score == result.score &&
              repeat.best_move == result.best_move, "Deterministic node search");

        const auto rook = Position::from_fen(
            "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1");
        limits.depth = 8;
        const auto extended = search(rook, limits);
        check(extended.completed && extended.singular_extensions > 0 &&
              extended.singular_extensions <= extended.singular_probes,
              "Singular extension exercised");
        legal_pv(rook, extended);

        // No table means no singular candidate can be established.
        limits.hash_mib = 0;
        limits.depth = 5;
        const auto no_hash = search(rook, limits);
        check(no_hash.completed && !no_hash.singular_probes &&
              !no_hash.singular_extensions, "No singular search without TT");
        legal_pv(rook, no_hash);

        const auto mate = Position::from_fen("k7/8/8/8/3K4/8/1Q6/8 w - - 0 1");
        auto mate_limits = configured(5);
        mate_limits.mate_safety = false;
        const auto missed = search(mate, mate_limits);
        mate_limits.mate_safety = true;
        const auto recovered = search(mate, mate_limits);
        check(missed.score < mate_score - 5 && recovered.score == mate_score - 5,
              "Bare-king LMR guard recovers forced mate in three");
        legal_pv(mate, recovered);

        const auto kpk = Position::from_fen("8/8/4k3/8/4K3/4P3/8/8 w - - 0 1");
        auto drawn = search(kpk, configured(5));
        check(drawn.score == 0 && drawn.kpk_draw_cutoffs && !drawn.late_prunes &&
              !drawn.q_prunes, "KPK draw unaffected by speculative pruning");
        legal_pv(kpk, drawn);

        const auto promotion = Position::from_fen("8/k1P5/2K5/8/8/8/8/8 w - - 0 1");
        limits = configured(1);
        limits.quiescence_depth = 0;
        for (const auto& move : promotion.legal_moves()) {
            if (move.promotion != Piece::None) limits.root_moves.push_back(move);
        }
        const auto promoted = search(promotion, limits);
        check(promoted.best_move && promoted.best_move->uci() == "c7c8r",
              "Promotion never pruned");
        legal_pv(promotion, promoted);

        limits = configured(10);
        limits.nodes = 5000;
        auto capped = search(start, limits);
        check(capped.nodes == 5000 && !capped.completed, "Exact node budget");
        legal_pv(start, capped);
        std::atomic<bool> stop{false};
        limits = configured(10);
        limits.stop = &stop;
        limits.on_iteration = [&](const SearchResult& iteration) {
            if (iteration.completed_depth == 4) stop.store(true);
        };
        auto stopped = search(start, limits);
        check(!stopped.completed && stopped.completed_depth == 4, "Stop retains completed depth");
        legal_pv(start, stopped);

        limits = configured(6);
        limits.continuation = limits.singular = limits.late_prune = limits.q_prune = false;
        limits.mate_safety = false;
        auto compatibility = search(start, limits);
        check(compatibility.completed && compatibility.counter_cutoffs == 0 &&
              compatibility.continuation_updates == 0 && compatibility.singular_probes == 0 &&
              compatibility.late_prunes == 0 && compatibility.q_prunes == 0,
              "All new search features can be disabled");
        legal_pv(start, compatibility);

        std::cout << "PASS: " << checks << " selective search assertions\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
