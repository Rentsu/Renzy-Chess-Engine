#include "renzy/search.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace renzy::chess;

namespace {

struct Budget {
    bool time = true;
    std::uint64_t amount = 15;
    unsigned max_plies = 120;
    EndgameWeights weights{};
    bool endgame_only = false;
    bool experimental = false;
};

struct Stats {
    std::uint64_t nodes = 0;
    std::uint64_t microseconds = 0;
    unsigned depth = 0;
    unsigned moves = 0;
};

struct Outcome {
    std::string result;
    std::string reason;
    unsigned plies = 0;
    std::array<Stats, 2> stats{}; // 011, 012
    std::string moves;
};

std::uint64_t number(const std::string& input, bool zero_allowed = false) {
    std::uint64_t value = 0;
    const auto* end = input.data() + input.size();
    const auto parsed = std::from_chars(input.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end || (!zero_allowed && value == 0)) {
        throw std::invalid_argument("Expected positive integer");
    }
    return value;
}

Outcome play(Position position, Color new_side, const Budget& budget) {
    Outcome outcome;
    std::vector<std::uint64_t> history;
    for (unsigned ply = 0; ply <= budget.max_plies; ++ply) {
        const auto finish = [&](std::string result, std::string reason) {
            outcome.result = std::move(result);
            outcome.reason = std::move(reason);
            outcome.plies = ply;
            return outcome;
        };
        const auto status = position.status();
        if (status == Status::Checkmate) {
            return finish(position.turn() == new_side ? "011" : "012", "mate");
        }
        if (status == Status::Stalemate) return finish("draw", "stalemate");
        if (position.insufficient_material()) return finish("draw", "material");
        if (position.halfmove_clock() >= 100) return finish("draw", "50-move");
        const auto key = position.repetition_key();
        if (std::count(history.begin(), history.end(), key) >= 2) {
            return finish("draw", "repetition");
        }
        if (ply == budget.max_plies) return finish("unfinished", "ply-cap");

        const bool newer = position.turn() == new_side;
        SearchLimits limits{12, budget.time
            ? std::numeric_limits<std::uint64_t>::max() : budget.amount};
        if (budget.time) limits.time_limit = std::chrono::milliseconds(budget.amount);
        limits.advanced = true;
        limits.draw_rules = true;
        limits.see_ordering = true;
        limits.aspiration = true;
        limits.null_move = true;
        limits.clustered_hash = true;
        limits.adaptive_lmr = true;
        limits.positional = true;
        limits.endgame = true;
        limits.continuation = newer;
        limits.mate_safety = newer;
        limits.singular = newer && budget.experimental;
        limits.late_prune = newer && budget.experimental;
        limits.q_prune = newer && budget.experimental;
        limits.endgame_weights = budget.weights;
        limits.prior_keys = history;
        const auto started = std::chrono::steady_clock::now();
        const auto result = search(position, limits);
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - started).count();
        auto& stats = outcome.stats[newer ? 1 : 0];
        stats.nodes += result.nodes;
        stats.microseconds += static_cast<std::uint64_t>(elapsed);
        stats.depth += result.completed_depth;
        ++stats.moves;
        history.push_back(key);
        if (!result.best_move || !position.play(*result.best_move)) {
            throw std::runtime_error("Illegal match move");
        }
        if (!outcome.moves.empty()) outcome.moves += ' ';
        outcome.moves += result.best_move->uci();
    }
    throw std::logic_error("Match ended without result");
}

} // namespace

int main(int argc, char** argv) {
    try {
        Budget budget;
        if (argc > 8) throw std::invalid_argument("Usage: rce_match [time|nodes] [budget] [max_plies] [race] [opposition] [all|endgame] [default|experimental]");
        if (argc >= 2) {
            const std::string mode = argv[1];
            if (mode != "time" && mode != "nodes") throw std::invalid_argument("Expected time or nodes");
            budget.time = mode == "time";
            budget.amount = budget.time ? 15 : 8000;
        }
        if (argc >= 3) budget.amount = number(argv[2]);
        if (argc >= 4) {
            const auto value = number(argv[3]);
            if (value > 1000) throw std::invalid_argument("Maximum 1000 plies");
            budget.max_plies = static_cast<unsigned>(value);
        }
        if (argc >= 5) {
            auto value = number(argv[4], true);
            if (value > 250) throw std::invalid_argument("Race weight 0..250");
            budget.weights.race = static_cast<int>(value);
        }
        if (argc >= 6) {
            auto value = number(argv[5], true);
            if (value > 50) throw std::invalid_argument("Opposition weight 0..50");
            budget.weights.opposition = static_cast<int>(value);
        }
        if (argc >= 7) {
            const std::string suite = argv[6];
            if (suite != "all" && suite != "endgame") throw std::invalid_argument("Unknown suite");
            budget.endgame_only = suite == "endgame";
        }
        if (argc >= 8) {
            const std::string mode = argv[7];
            if (mode != "default" && mode != "experimental")
                throw std::invalid_argument("Unknown search mode");
            budget.experimental = mode == "experimental";
        }
        if (budget.time && budget.amount > 60000) {
            throw std::invalid_argument("Maximum 60000 ms per move");
        }

        const std::vector<std::pair<std::string, Position>> positions = {
            {"initial", Position::start()},
            {"Italian", Position::from_fen(
                "r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R b KQkq - 3 3")},
            {"middlegame", Position::from_fen(
                "r1bq1rk1/ppp2ppp/2n2n2/2bp4/3P4/2N1PN2/PPQ1BPPP/R1B2RK1 w - - 0 9")},
            {"kiwipete", Position::from_fen(
                "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1")},
            {"French", Position::from_fen(
                "rnbqkbnr/ppp2ppp/4p3/3pP3/3P4/8/PPP2PPP/RNBQKBNR b KQkq - 0 3")},
            {"Caro-Kann", Position::from_fen(
                "rnbqkbnr/pp2pppp/2p5/3pP3/3P4/8/PPP2PPP/RNBQKBNR b KQkq - 0 3")},
            {"Sicilian", Position::from_fen(
                "rnbqkbnr/pp1ppppp/8/2p5/4P3/5N2/PPPP1PPP/RNBQKB1R b KQkq - 1 2")},
            {"pawn-endgame", Position::from_fen(
                "8/5pp1/4k2p/8/8/4K2P/5PP1/8 w - - 0 1")},
            {"rook-endgame", Position::from_fen(
                "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1")},
            {"kpk-opposition-win", Position::from_fen(
                "8/8/4k3/8/4K3/4P3/8/8 b - - 0 1")},
            {"kpk-opposition-draw", Position::from_fen(
                "8/8/4k3/8/4K3/4P3/8/8 w - - 0 1")},
            {"kpk-rook-pawn", Position::from_fen(
                "k7/P7/2K5/8/8/8/8/8 w - - 0 1")},
            {"pawn-race", Position::from_fen(
                "7k/8/P7/8/8/8/7p/6K1 w - - 0 1")},
            {"wrong-bishop", Position::from_fen(
                "k7/P7/2K5/8/8/4B3/8/8 w - - 0 1")},
            {"rook-conversion", Position::from_fen(
                "4k3/8/8/8/8/3K4/8/7R w - - 0 1")},
            {"queen-conversion", Position::from_fen(
                "4k3/8/8/8/8/3K4/8/7Q w - - 0 1")}
        };
        std::cout << "position,012_color,budget_type,budget,max_plies,race,opposition,mode,result,reason,plies,"
                  << "011_nodes,011_us,011_depth_sum,011_moves,012_nodes,012_us,"
                  << "012_depth_sum,012_moves,moves\n";
        for (const auto& fixture : positions) {
            if (budget.endgame_only && fixture.second.base_evaluation().phase > 2) continue;
            for (Color side : {Color::White, Color::Black}) {
                const auto result = play(fixture.second, side, budget);
                std::cout << fixture.first << ','
                          << (side == Color::White ? "white" : "black") << ','
                          << (budget.time ? "ms" : "nodes") << ',' << budget.amount
                          << ',' << budget.max_plies << ',' << budget.weights.race << ','
                          << budget.weights.opposition << ','
                          << (budget.experimental ? "experimental" : "default") << ',' << result.result << ','
                          << result.reason << ',' << result.plies;
                for (const auto& stats : result.stats) {
                    std::cout << ',' << stats.nodes << ',' << stats.microseconds
                              << ',' << stats.depth << ',' << stats.moves;
                }
                std::cout << ',' << result.moves << std::endl;
            }
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
