// Original KPK retrograde generator; no external tablebase data required.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

constexpr int count = 24 * 64 * 64 * 2;
constexpr int draw = -1;
constexpr int win = -2;

struct State {
    int king, defender, pawn;
    bool attacker;
};

int distance(int a, int b) {
    return std::max(std::abs(a % 8 - b % 8), std::abs(a / 8 - b / 8));
}

bool pawn_attack(int pawn, int square) {
    return square / 8 == pawn / 8 + 1 &&
           std::abs(square % 8 - pawn % 8) == 1;
}

int index(State s) {
    if (s.pawn % 8 >= 4) {
        s.pawn ^= 7; s.king ^= 7; s.defender ^= 7;
    }
    return ((((s.pawn / 8 - 1) * 4 + s.pawn % 8) * 64 +
              s.king) * 64 + s.defender) * 2 + s.attacker;
}

State decode(int value) {
    const bool turn = value & 1;
    value /= 2;
    const int defender = value % 64;
    value /= 64;
    const int king = value % 64;
    const int p = value / 64;
    return {king, defender, (p / 4 + 1) * 8 + p % 4, turn};
}

bool valid(const State& s) {
    return s.king != s.pawn && s.defender != s.pawn &&
           distance(s.king, s.defender) > 1 &&
           (!s.attacker || !pawn_attack(s.pawn, s.defender));
}

bool slider_attack(int from, int to, int blocker, bool queen) {
    const int df = to % 8 - from % 8;
    const int dr = to / 8 - from / 8;
    if (df == 0 && dr == 0) return false;
    if (df && dr && (!queen || std::abs(df) != std::abs(dr))) return false;
    const int step = (df > 0) - (df < 0) + 8 * ((dr > 0) - (dr < 0));
    for (int square = from + step; square != to; square += step) {
        if (square == blocker) return false;
    }
    return true;
}

bool promotion_wins(const State& s, int square, bool queen) {
    // The defender can take an undefended promoted piece immediately.
    if (distance(s.defender, square) == 1 && distance(s.king, square) > 1) {
        return false;
    }
    for (int to = 0; to < 64; ++to) {
        if (distance(s.defender, to) != 1 || distance(s.king, to) <= 1 ||
            to == square) continue;
        if (!slider_attack(square, to, s.king, queen)) return true;
    }
    // No legal reply: mate wins, stalemate draws.
    return slider_attack(square, s.defender, s.king, queen);
}

struct Edges {
    std::array<int, 10> targets{};
    int size = 0;
    bool mate = false;
    void add(int target) { targets[size++] = target; }
};

Edges moves(const State& s) {
    Edges result;
    const int from = s.attacker ? s.king : s.defender;
    for (int df = -1; df <= 1; ++df) {
        for (int dr = -1; dr <= 1; ++dr) {
            const int file = from % 8 + df, rank = from / 8 + dr;
            if ((!df && !dr) || file < 0 || file > 7 || rank < 0 || rank > 7) continue;
            const int to = rank * 8 + file;
            if (s.attacker) {
                if (to != s.pawn && distance(to, s.defender) > 1) {
                    result.add(index({to, s.defender, s.pawn, false}));
                }
            } else if (distance(to, s.king) > 1 && !pawn_attack(s.pawn, to)) {
                result.add(to == s.pawn ? draw : index({s.king, to, s.pawn, true}));
            }
        }
    }
    if (s.attacker) {
        const int to = s.pawn + 8;
        if (to != s.king && to != s.defender) {
            if (to >= 56) {
                // KQK/KRK win unless the promotion is immediately lost or stalemate.
                result.add(promotion_wins(s, to, true) ||
                           promotion_wins(s, to, false) ? win : draw);
            } else {
                result.add(index({s.king, s.defender, to, false}));
                const int twice = to + 8;
                if (s.pawn / 8 == 1 && twice != s.king && twice != s.defender) {
                    result.add(index({s.king, s.defender, twice, false}));
                }
            }
        }
    } else if (!result.size && pawn_attack(s.pawn, s.defender)) {
        result.mate = true;
    }
    return result;
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::invalid_argument("Usage: kpk_generate OUTPUT.inc");
        std::vector<Edges> edges(count);
        std::vector<std::uint8_t> legal(count), distance_to_win(count);
        unsigned legal_count = 0;
        for (int i = 0; i < count; ++i) {
            const State s = decode(i);
            if (!valid(s)) continue;
            legal[i] = 1;
            ++legal_count;
            edges[i] = moves(s);
            if (edges[i].mate) distance_to_win[i] = 1; // distance zero + one
        }
        for (;;) {
            auto next = distance_to_win;
            unsigned changed = 0;
            for (int i = 0; i < count; ++i) {
                if (!legal[i] || distance_to_win[i] || !edges[i].size) continue;
                const bool attacker = decode(i).attacker;
                int best = attacker ? 256 : 0;
                bool all_winning = true;
                for (int j = 0; j < edges[i].size; ++j) {
                    const int target = edges[i].targets[j];
                    if (target >= 0 && !legal[target]) throw std::logic_error("Invalid edge");
                    const int distance = target == win ? 1 :
                        target == draw ? 0 : distance_to_win[target];
                    if (!distance) { all_winning = false; continue; }
                    best = attacker ? std::min(best, distance) : std::max(best, distance);
                }
                if ((attacker && best != 256) || (!attacker && all_winning)) {
                    if (best >= 255) throw std::logic_error("Distance overflow");
                    next[i] = static_cast<std::uint8_t>(best + 1);
                    ++changed;
                }
            }
            if (!changed) break;
            distance_to_win.swap(next);
        }
        unsigned wins = 0, longest = 0;
        std::ofstream out(argv[1]);
        if (!out) throw std::runtime_error("Cannot write table");
        out << "// Generated by tools/kpk_generate.cpp. Zero = draw/invalid; otherwise DTC + 1.\n";
        for (int i = 0; i < count; ++i) {
            const auto value = distance_to_win[i];
            if (value) { ++wins; longest = std::max(longest, unsigned(value - 1)); }
            out << unsigned(value) << ',';
            if (i % 32 == 31) out << '\n';
        }
        if (!out) throw std::runtime_error("Table write failed");
        std::cout << "Indexed: " << count << "; legal: " << legal_count
                  << "; wins: " << wins << "; draws: " << legal_count - wins
                  << "; max conversion plies: " << longest << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
