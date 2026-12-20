#include "renzy/evaluation.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>

using namespace renzy::chess;

namespace {

unsigned checks = 0;

void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

Evaluation details(const char* fen) {
    return evaluate_details(Position::from_fen(fen));
}

// Vertical reflection plus color swap preserves chess rules.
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
    std::string side = turn == "w" ? "b" : "w";
    for (auto& c : rights) c = swap_case(c);
    if (ep != "-") ep[1] = static_cast<char>('9' - ep[1] + '0');
    return Position::from_fen(result + " " + side + " " + rights +
                              " " + ep + " " + half + " " + full);
}

void check_mirror(const Position& position) {
    auto reflected = mirror(position);
    auto a = evaluate_details(position);
    auto b = evaluate_details(reflected);
    check(a.material == -b.material, "Material mirror");
    check(a.placement == -b.placement, "Placement mirror");
    check(a.pawns == -b.pawns, "Pawn mirror");
    check(a.mobility == -b.mobility, "Mobility mirror");
    check(a.bishop_pair == -b.bishop_pair, "Bishop mirror");
    check(a.rook_activity == -b.rook_activity, "Rook mirror");
    check(a.king_safety == -b.king_safety, "King mirror");
    check(a.phase == b.phase, "Phase mirror");
    check(a.white_score() == -b.white_score(), "White score mirror");
    check(evaluate(position) == evaluate(reflected), "Side score mirror");
    check(position.fen() == mirror(reflected).fen(), "Mirror roundtrip");
}

} // namespace

int main() {
    try {
        auto start = evaluate_details(Position::start());
        check(start.white_score() == 0 && start.phase == 24, "Start balance");

        auto passed = details("4k3/7p/8/4P3/8/8/8/4K3 w - - 0 1");
        auto blocked = details("4k3/4p3/8/4P3/8/8/8/4K3 w - - 0 1");
        check(passed.pawns > blocked.pawns, "Passed pawn rewarded");

        auto connected = details("4k3/8/8/8/3PP3/8/8/4K3 w - - 0 1");
        auto doubled = details("4k3/8/8/3P4/3P4/8/8/4K3 w - - 0 1");
        check(connected.pawns > doubled.pawns, "Connected over doubled");

        auto advanced = details("4k3/8/P7/8/8/8/8/4K3 w - - 0 1");
        auto slow = details("4k3/8/8/8/8/P7/8/4K3 w - - 0 1");
        check(advanced.pawns > slow.pawns, "Advanced passer rewarded");

        auto center = details("7k/8/8/3N4/8/8/8/K7 w - - 0 1");
        auto rim = details("7k/8/8/N7/8/8/8/K7 w - - 0 1");
        check(center.mobility > rim.mobility, "Central knight mobility");

        auto open = details("4k3/8/8/8/8/8/8/R3K3 w - - 0 1");
        auto semi = details("4k3/p7/8/8/8/8/8/R3K3 w - - 0 1");
        auto closed = details("4k3/p7/8/8/8/8/P7/R3K3 w - - 0 1");
        check(open.rook_activity > semi.rook_activity, "Open over semi-open");
        check(semi.rook_activity > closed.rook_activity, "Semi-open over closed");

        auto seventh = details("4k3/R7/8/8/8/8/8/4K3 w - - 0 1");
        check(seventh.rook_activity > open.rook_activity, "Seventh rank rook");
        check(seventh.king_safety > open.king_safety, "King-zone pressure");

        auto pair = details("7k/8/8/8/8/1B6/3B4/K7 w - - 0 1");
        auto single = details("7k/8/8/8/8/1B6/8/K7 w - - 0 1");
        check(pair.bishop_pair > single.bishop_pair, "Bishop pair");

        auto safe = details("r3k2r/ppp2ppp/8/8/8/8/PPP2PPP/R5KR w - - 0 1");
        auto exposed = details("r3k2r/ppp2ppp/8/8/8/8/PPP2PPP/R4K1R w - - 0 1");
        check(safe.king_safety > exposed.king_safety, "Pawn shelter");

        auto end = details("7k/8/8/3K4/8/8/8/8 w - - 0 1");
        auto corner = details("7k/8/8/8/8/8/8/K7 w - - 0 1");
        check(end.phase == 0 && end.king_safety == 0, "Endgame phase");
        check(end.placement > corner.placement, "Active endgame king");

        auto white = Position::from_fen("7k/8/8/8/8/8/2P5/K7 w - - 0 1");
        auto black = Position::from_fen("7k/8/8/8/8/8/2P5/K7 b - - 0 1");
        check(evaluate(white) == -evaluate(black), "Side perspective");

        std::mt19937 random(5005);
        for (unsigned game = 0; game < 20; ++game) {
            auto position = Position::start();
            for (unsigned ply = 0; ply < 100; ++ply) {
                check_mirror(position);
                check(std::abs(evaluate(position)) <= 20000, "Mate separation");
                auto moves = position.legal_moves();
                if (moves.empty()) break;
                position.play(moves[random() % moves.size()]);
            }
        }
        std::cout << "PASS: " << checks << " evaluation assertions\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
