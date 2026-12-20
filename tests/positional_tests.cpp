#include "renzy/search.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <tuple>

using namespace renzy::chess;

namespace {

unsigned checks = 0;
unsigned positions = 0;

void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

auto fields(const Evaluation& e) {
    return std::make_tuple(e.material, e.placement, e.pawns, e.mobility,
        e.bishop_pair, e.rook_activity, e.king_safety, e.threats,
        e.outposts, e.endgame, e.phase);
}

Position mirror(const Position& position) {
    std::istringstream in(position.fen());
    std::string board, turn, rights, ep, half, full;
    in >> board >> turn >> rights >> ep >> half >> full;
    std::array<std::string, 8> ranks;
    std::istringstream board_stream(board);
    for (auto& rank : ranks) std::getline(board_stream, rank, '/');
    std::reverse(ranks.begin(), ranks.end());
    auto swap_case = [](char c) {
        auto value = static_cast<unsigned char>(c);
        return static_cast<char>(std::islower(value)
            ? std::toupper(value) : std::tolower(value));
    };
    std::string result;
    for (const auto& rank : ranks) {
        if (!result.empty()) result += '/';
        for (char c : rank) result += swap_case(c);
    }
    for (auto& c : rights) c = swap_case(c);
    if (ep != "-") ep[1] = static_cast<char>('9' - ep[1] + '0');
    return Position::from_fen(result + " " + (turn == "w" ? "b" : "w") +
                              " " + rights + " " + ep + " " + half + " " + full);
}

void verify(const Position& position, Evaluator& cached, Evaluator& uncached) {
    ++positions;
    const auto a = cached.details(position);
    const auto b = uncached.details(position);
    check(fields(a) == fields(b), "Cached and uncached exact");
    const auto c = cached.details(mirror(position));
    check(a.material == -c.material && a.placement == -c.placement &&
          a.pawns == -c.pawns && a.mobility == -c.mobility &&
          a.bishop_pair == -c.bishop_pair && a.rook_activity == -c.rook_activity &&
          a.king_safety == -c.king_safety && a.threats == -c.threats &&
          a.outposts == -c.outposts && a.endgame == -c.endgame &&
          a.phase == c.phase && a.white_score() == -c.white_score(),
          "Every component color-symmetric");
    const auto rebuilt = Position::from_fen(position.fen());
    check(rebuilt.base_evaluation().middle == position.base_evaluation().middle &&
          rebuilt.base_evaluation().ending == position.base_evaluation().ending,
          "Tapered placement incremental state matches FEN");
    check(fields(cached.details(rebuilt)) == fields(a), "Rebuilt evaluation exact");
    check(fields(evaluate_details(position)) == fields(evaluate_details_reference(position)),
          "Legacy evaluator retained exactly");
}

SearchLimits modern(unsigned depth) {
    SearchLimits limits{depth};
    limits.advanced = true;
    limits.draw_rules = true;
    limits.see_ordering = true;
    limits.aspiration = true;
    limits.null_move = true;
    limits.clustered_hash = true;
    limits.adaptive_lmr = true;
    limits.positional = true;
    return limits;
}

} // namespace

int main() {
    try {
        Evaluator cached(true, 4096), uncached(true, 0), collision(true, 1);
        check(cached.details(Position::start()).white_score() == 0,
              "Opening evaluation balanced");
        check(cached.pawn_bytes() > 0 && cached.pawn_bytes() <= 256 * 1024 &&
              uncached.pawn_bytes() == 0, "Bounded pawn cache");
        bool rejected = false;
        try { Evaluator invalid(true, 16385); }
        catch (const std::invalid_argument&) { rejected = true; }
        check(rejected, "Reject excessive pawn cache");

        const auto details = [&](const char* fen) {
            return cached.details(Position::from_fen(fen));
        };
        const auto protected_passer = details("4k3/8/4P3/3P4/8/8/8/4K3 w - - 0 1");
        const auto isolated_passer = details("4k3/8/4P3/P7/8/8/8/4K3 w - - 0 1");
        check(protected_passer.pawns > isolated_passer.pawns, "Protected passers");
        const auto outpost = details("4k3/8/8/4N3/3P4/8/8/4K3 w - - 0 1");
        const auto challenged = details("4k3/3p4/8/4N3/3P4/8/8/4K3 w - - 0 1");
        check(outpost.outposts > challenged.outposts, "Pawn-supported outpost");
        const auto threat = details("4k3/8/8/3q4/4P3/8/8/4K3 w - - 0 1");
        check(threat.threats > 0, "Pawn attack on queen");
        const auto edge = details("k7/8/8/8/3K4/8/8/7R w - - 0 1");
        const auto center = details("8/3k4/8/8/3K4/8/8/7R w - - 0 1");
        check(edge.endgame > center.endgame, "Drive bare king to edge");
        const auto king_near = details("4k3/8/4P3/4K3/8/8/8/8 w - - 0 1");
        const auto king_far = details("4k3/8/4P3/8/8/8/K7/8 w - - 0 1");
        check(king_near.endgame > king_far.endgame, "King supports passer");

        for (const auto& fen : {
            "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
            "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1",
            "4k3/P6P/8/8/8/8/p6p/4K3 w - - 0 1",
            "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1",
            "4k3/8/4P3/8/8/8/8/4K3 w - - 0 1",
            "4k3/8/4P3/8/8/8/8/Q3K3 w - - 0 1"
        }) {
            const auto position = Position::from_fen(fen);
            verify(position, cached, uncached);
            check(fields(collision.details(position)) == fields(uncached.details(position)),
                  "Hash collision and phase safety");
            for (const auto& move : position.legal_moves()) {
                auto child = position;
                check(child.play(move), "Special move played");
                verify(child, cached, uncached);
            }
        }
        const auto start = Position::start();
        const auto hits = cached.pawn_hits();
        cached.details(start);
        cached.details(start);
        check(cached.pawn_hits() > hits, "Actual cache hit");

        std::mt19937 rng(1010);
        for (unsigned game = 0; game < 60; ++game) {
            auto position = start;
            for (unsigned ply = 0; ply < 80; ++ply) {
                verify(position, cached, uncached);
                const auto moves = position.legal_moves();
                if (moves.empty()) break;
                check(position.play(moves[rng() % moves.size()]), "Random move");
            }
        }

        const auto cap = Position::from_fen("4k3/8/8/3q4/4P3/8/8/4K3 w - - 0 1");
        auto limits = modern(3);
        auto take = search(cap, limits);
        check(take.best_move && take.best_move->uci() == "e4d5", "Capture hanging queen");
        const auto poison = Position::from_fen("7k/8/2p5/3r4/4Q3/8/8/K7 w - - 0 1");
        limits.depth = 1;
        auto avoid = search(poison, limits);
        check(avoid.best_move && avoid.best_move->uci() != "e4d5", "Avoid poison");
        limits.depth = 5;
        auto with = search(start, limits);
        limits.pawn_slots = 0;
        auto without = search(start, limits);
        check(with.completed && without.completed && with.nodes == without.nodes &&
              with.best_move == without.best_move && with.score == without.score,
              "Cache does not change search");
        check(with.pawn_probes > with.pawn_hits && with.pawn_hits > 0 &&
              without.pawn_probes == 0 && without.pawn_bytes == 0,
              "Pawn cache statistics");

        std::cout << "PASS: " << checks << " positional assertions on "
                  << positions << " differential positions; cache hits "
                  << cached.pawn_hits() << '/' << cached.pawn_probes() << '\n';
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
