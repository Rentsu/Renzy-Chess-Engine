#include "renzy/search.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <random>
#include <set>
#include <stdexcept>

using namespace renzy::chess;

namespace {

unsigned checks = 0;

void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

// Independent unpruned reference using only the public position API.
int minimax(const Position& position, unsigned depth, unsigned ply,
            std::uint64_t& nodes) {
    ++nodes;
    auto moves = position.legal_moves();
    if (moves.empty()) {
        return position.in_check(position.turn())
            ? -mate_score + static_cast<int>(ply) : 0;
    }
    if (depth == 0) return evaluate(position);

    int best = -32000;
    for (const auto& move : moves) {
        Position child = position;
        if (!child.play(move)) throw std::logic_error("Reference legal move");
        best = std::max(best, -minimax(child, depth - 1, ply + 1, nodes));
    }
    return best;
}

// Independent bounded quiescence reference without alpha-beta cutoffs.
int quiet_reference(const Position& position, unsigned remaining,
                    unsigned ply) {
    const auto moves = position.legal_moves();
    bool checked = position.in_check(position.turn());
    if (moves.empty()) {
        return checked ? -mate_score + static_cast<int>(ply) : 0;
    }
    if (remaining == 0) return evaluate(position);

    int best = checked ? -32000 : evaluate(position);
    auto enemy = position.turn() == Color::White
        ? Color::Black : Color::White;
    for (const auto& move : moves) {
        bool capture = position.occupied(enemy) & (Bitboard{1} << move.to);
        // An empty diagonal pawn move in a legal list is en passant.
        bool pawn = position.pieces(position.turn(), Piece::Pawn) &
                    (Bitboard{1} << move.from);
        bool en_passant = pawn && move.from % 8 != move.to % 8;
        if (!checked && !capture && !en_passant &&
            move.promotion == Piece::None) continue;

        Position child = position;
        if (!child.play(move)) throw std::logic_error("Reference quiet move");
        best = std::max(best, -quiet_reference(child, remaining - 1, ply + 1));
    }
    return best;
}

int tactical_reference(const Position& position, unsigned depth,
                       unsigned qdepth, unsigned ply) {
    if (depth == 0) return quiet_reference(position, qdepth, ply);
    auto moves = position.legal_moves();
    if (moves.empty()) {
        return position.in_check(position.turn())
            ? -mate_score + static_cast<int>(ply) : 0;
    }
    int best = -32000;
    for (const auto& move : moves) {
        Position child = position;
        if (!child.play(move)) throw std::logic_error("Reference main move");
        best = std::max(best, -tactical_reference(child, depth - 1,
                                                  qdepth, ply + 1));
    }
    return best;
}

void compare_tactical(const Position& position, unsigned depth,
                      unsigned qdepth) {
    auto result = search(position, {depth, 1000000, 0, qdepth});
    int expected = tactical_reference(position, depth, qdepth, 0);
    check(result.completed, "Tactical search completed");
    check(result.score == expected, "Quiescence matches unpruned reference");
    check(result.quiescence_nodes <= result.nodes, "Node accounting");
    if (result.best_move) {
        auto child = position;
        check(child.play(*result.best_move), "Tactical best move legal");
        check(-tactical_reference(child, depth - 1, qdepth, 1) == expected,
              "Tactical best move exact");
    }
}

void compare(const Position& position, unsigned depth) {
    auto before = position.fen();
    auto result = search(position, {depth, 1000000, 0, 0, false});
    std::uint64_t nodes = 0;
    int expected = minimax(position, depth, 0, nodes);

    check(result.completed, "Search completed");
    check(result.score == expected, "Alpha-beta equals minimax");
    check(result.nodes <= nodes, "Pruned node count");
    check(position.fen() == before, "Input unchanged");

    if (result.best_move) {
        Position child = position;
        check(child.play(*result.best_move), "Legal best move");
        nodes = 0;
        check(-minimax(child, depth - 1, 1, nodes) == expected,
              "Selected move attains optimal score");
    } else {
        check(position.legal_moves().empty(), "No move only if terminal");
    }
}

} // namespace

int main() {
    try {
        auto start = Position::start();
        check(evaluate(start) == 0, "Symmetric start");
        auto white = Position::from_fen("4k3/8/8/8/8/8/8/Q3K3 w - - 0 1");
        auto black = Position::from_fen("4k3/8/8/8/8/8/8/Q3K3 b - - 0 1");
        check(evaluate(white) > 800, "Material advantage");
        check(evaluate(white) == -evaluate(black), "Side sign");
        auto mirror = Position::from_fen("q3k3/8/8/8/8/8/8/4K3 b - - 0 1");
        check(evaluate(white) == evaluate(mirror), "Color mirror");

        auto mate = Position::from_fen("7k/6Q1/6K1/8/8/8/8/8 b - - 0 1");
        auto result = search(mate, {3});
        check(result.completed && !result.best_move && result.score == -mate_score,
              "Root checkmate");
        auto stale = Position::from_fen("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1");
        result = search(stale, {3});
        check(result.completed && !result.best_move && result.score == 0,
              "Root stalemate");

        auto mate_in_one =
            Position::from_fen("7k/5Q2/6K1/8/8/8/8/8 w - - 0 1");
        result = search(mate_in_one, {1});
        check(result.completed && result.score == mate_score - 1,
              "Mate detected at horizon");
        check(result.best_move && mate_in_one.play(*result.best_move),
              "Mate move legal");
        check(mate_in_one.status() == Status::Checkmate, "Mate delivered");

        auto capture =
            Position::from_fen("4k3/8/8/3q4/4P3/8/8/4K3 w - - 0 1");
        result = search(capture, {1});
        check(result.best_move && result.best_move->uci() == "e4d5",
              "Capture hanging queen");
        auto promotion =
            Position::from_fen("7k/P7/8/8/8/8/8/4K3 w - - 0 1");
        result = search(promotion, {1, 1000000, 0, 0, false});
        check(result.best_move && result.best_move->uci() == "a7a8q",
              "Prefer queen promotion");

        compare(start, 3);
        compare(capture, 3);
        compare(promotion, 3);
        compare(mate, 2);
        compare(stale, 2);

        for (auto budget : {1u, 2u, 10u, 50u}) {
            result = search(start, {4, budget});
            check(!result.completed && result.nodes == budget,
                  "Exact node cap");
            auto child = start;
            check(result.best_move && child.play(*result.best_move),
                  "Interrupted legal fallback");
        }

        for (auto limits : {SearchLimits{0}, SearchLimits{13},
                            SearchLimits{3, 0}}) {
            bool rejected = false;
            try {
                search(start, limits);
            } catch (const std::invalid_argument&) {
                rejected = true;
            }
            check(rejected, "Invalid search limits rejected");
        }

        std::set<std::string> choices;
        for (unsigned seed = 1; seed <= 32; ++seed) {
            auto first = search(start, {1, 1000, seed});
            auto second = search(start, {1, 1000, seed});
            check(first.completed && first.best_move == second.best_move &&
                  first.score == second.score && first.nodes == second.nodes,
                  "Seed reproducibility");
            choices.insert(first.best_move->uci());
            check(first.score == search(start, {1}).score,
                  "Seed preserves best score");
        }
        check(choices.size() > 1, "Equal-score root move diversity");

        std::mt19937 random(1202);
        auto position = start;
        for (int i = 0; i < 30; ++i) {
            auto moves = position.legal_moves();
            if (moves.empty()) position = start;
            else position.play(moves[random() % moves.size()]);
            compare(position, 2);
        }

        auto poisoned = Position::from_fen(
            "7k/8/2p5/3r4/4Q3/8/8/K7 w - - 0 1");
        auto shallow = search(poisoned, {1, 100000, 0, 0});
        auto quiet = search(poisoned, {1, 100000, 0, 6});
        check(shallow.best_move && shallow.best_move->uci() == "e4d5",
              "Static search falls for poisoned rook");
        check(quiet.completed && quiet.best_move &&
              quiet.best_move->uci() != "e4d5", "Quiescence avoids poisoned rook");
        check(quiet.quiescence_nodes > 0, "Quiescence visited");

        // These include checks, quiet evasions, promotion and en passant.
        for (const auto& fen : {
            "7k/8/2p5/3r4/4Q3/8/8/K7 w - - 0 1",
            "4k3/8/8/8/8/8/4r3/4K3 w - - 0 1",
            "7k/5Q2/6K1/8/8/8/8/8 w - - 0 1",
            "7k/P7/8/8/8/8/8/4K3 w - - 0 1",
            "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1"
        }) {
            compare_tactical(Position::from_fen(fen), 2, 3);
        }

        position = start;
        for (int i = 0; i < 12; ++i) {
            auto moves = position.legal_moves();
            if (moves.empty()) position = start;
            else position.play(moves[random() % moves.size()]);
            compare_tactical(position, 2, 2);
        }

        // Every interrupted iteration must preserve the previous result.
        for (unsigned depth = 1; depth <= 3; ++depth) {
            auto finished = search(start, {depth});
            check(finished.completed && finished.completed_depth == depth,
                  "Completed iteration depth");
            for (unsigned extra : {0u, 1u, 2u}) {
                auto budget = finished.nodes + extra;
                auto interrupted = search(start, {depth + 1, budget});
                check(!interrupted.completed && interrupted.nodes == budget,
                      "Iteration respects exact cap");
                check(interrupted.completed_depth == depth,
                      "Retains last completed depth");
                check(interrupted.best_move == finished.best_move &&
                      interrupted.score == finished.score,
                      "Retains completed move and score");
            }
        }

        result = search(start, {4, 1});
        check(result.completed_depth == 0 && result.score == evaluate(start),
              "No completed iteration uses static fallback");
        result = search(start, {2, 100000, 0, 0, false});
        check(result.quiescence_nodes == 0 && result.completed,
              "Quiescence can be disabled");
        bool rejected = false;
        try {
            search(start, {1, 1000, 0, 13});
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        check(rejected, "Reject excess quiescence depth");

        auto benchmark = search(start, {4});
        check(benchmark.completed, "Depth four benchmark completed");
        check(benchmark.completed_depth == 4, "Depth reported");
        std::cout << "Depth 4: " << benchmark.nodes << " nodes, "
                  << benchmark.best_move->uci() << ", "
                  << benchmark.score << " cp, " << benchmark.quiescence_nodes
                  << " qnodes\n";
        std::cout << "Seeded opening choices: " << choices.size() << '\n';
        std::cout << "PASS: " << checks << " search assertions\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
