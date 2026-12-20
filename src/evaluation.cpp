#include "renzy/evaluation.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <stdexcept>

namespace renzy::chess {
namespace {

constexpr std::array<int, 6> material_value = {100, 320, 335, 500, 900, 0};
constexpr std::array<int, 6> phase_value = {0, 1, 1, 2, 4, 0};
constexpr std::array<int, 8> passed_bonus = {0, 0, 8, 16, 30, 55, 95, 0};
constexpr Bitboard file_a = 0x0101010101010101ULL;
constexpr Bitboard file_h = file_a << 7;

constexpr int knight_steps[8][2] = {
    {1, 2}, {2, 1}, {-1, 2}, {-2, 1},
    {1, -2}, {2, -1}, {-1, -2}, {-2, -1}
};
constexpr int directions[8][2] = {
    {1, 0}, {-1, 0}, {0, 1}, {0, -1},
    {1, 1}, {1, -1}, {-1, 1}, {-1, -1}
};

Color opposite(Color color) {
    return color == Color::White ? Color::Black : Color::White;
}

int count(Bitboard bits) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_popcountll(bits);
#else
    int result = 0;
    while (bits) {
        bits &= bits - 1;
        ++result;
    }
    return result;
#endif
}

// Caller guarantees nonzero input.
int pop_square(Bitboard& bits) {
#if defined(__GNUC__) || defined(__clang__)
    int square = __builtin_ctzll(bits);
#else
    int square = 0;
    while (!(bits & (Bitboard{1} << square))) ++square;
#endif
    bits &= bits - 1;
    return square;
}

bool inside(int file, int rank) {
    return file >= 0 && file < 8 && rank >= 0 && rank < 8;
}

Bitboard bit(int square) {
    return Bitboard{1} << square;
}

int relative_rank(int square, Color color) {
    return color == Color::White ? square / 8 : 7 - square / 8;
}

int center(int square) {
    return 14 - std::abs(2 * (square % 8) - 7)
              - std::abs(2 * (square / 8) - 7);
}

int blend(int middle, int ending, int phase) {
    return (middle * phase + ending * (24 - phase)) / 24;
}

Bitboard pawn_attacks(Bitboard pawns, Color color) {
    if (color == Color::White) {
        return ((pawns & ~file_a) << 7) | ((pawns & ~file_h) << 9);
    }
    return ((pawns & ~file_h) >> 7) | ((pawns & ~file_a) >> 9);
}

Bitboard attacks(Piece piece, int square, Bitboard occupied) {
    const int file = square % 8;
    const int rank = square / 8;
    Bitboard result = 0;
    if (piece == Piece::Knight) {
        for (const auto& step : knight_steps) {
            int f = file + step[0], r = rank + step[1];
            if (inside(f, r)) result |= bit(r * 8 + f);
        }
        return result;
    }

    int begin = piece == Piece::Bishop ? 4 : 0;
    int end = piece == Piece::Rook ? 4 : 8;
    for (int i = begin; i < end; ++i) {
        int f = file + directions[i][0], r = rank + directions[i][1];
        while (inside(f, r)) {
            Bitboard target = bit(r * 8 + f);
            result |= target;
            if (piece == Piece::King || (occupied & target)) break;
            f += directions[i][0];
            r += directions[i][1];
        }
    }
    return result;
}

int placement(Piece piece, int square, Color color, int phase) {
    int rank = relative_rank(square, color);
    int central = center(square);
    switch (piece) {
    case Piece::Pawn: return 5 * rank + 2 * central;
    case Piece::Knight: return 5 * central;
    case Piece::Bishop: return 2 * central;
    case Piece::Rook: return 0;
    case Piece::Queen: return central;
    case Piece::King:
        return blend(-4 * central - 6 * rank, 5 * central, phase);
    default: return 0;
    }
}

Bitboard neighbor_files(int file) {
    Bitboard result = 0;
    if (file > 0) result |= file_a << (file - 1);
    if (file < 7) result |= file_a << (file + 1);
    return result;
}

int pawn_structure(Bitboard own, Bitboard enemy, Color color, int phase) {
    int score = 0;
    auto defended = pawn_attacks(own, color);
    auto enemy_attacks = pawn_attacks(enemy, opposite(color));
    for (int file = 0; file < 8; ++file) {
        int amount = count(own & (file_a << file));
        if (amount > 1) score -= (amount - 1) * 14;
    }
    auto pawns = own;
    while (pawns) {
        int square = pop_square(pawns);
        int file = square % 8, rank = square / 8;
        Bitboard adjacent = neighbor_files(file);
        if (!(own & adjacent)) score -= 12;
        if (defended & bit(square)) score += 10;

        // Connected pawns on the same rank are a phalanx.
        if (own & adjacent & (Bitboard{0xff} << (8 * rank))) score += 6;

        int dir = color == Color::White ? 1 : -1;
        Bitboard ahead = 0;
        for (int r = rank + dir; r >= 0 && r < 8; r += dir) {
            ahead |= Bitboard{0xff} << (8 * r);
        }
        auto files = adjacent | (file_a << file);
        bool passed = !(enemy & ahead & files);
        if (passed) {
            // A rear doubled pawn cannot promote independently.
            if (own & ahead & (file_a << file)) continue;
            int bonus = passed_bonus[relative_rank(square, color)];
            score += blend(bonus, 2 * bonus, phase);
        } else {
            int next = square + dir * 8;
            if (!(defended & bit(square)) && (enemy_attacks & bit(next))) {
                score -= 8;
            }
        }
    }
    return score;
}

Bitboard forward_ranks(int rank, Color color) {
    if (color == Color::White) {
        return rank == 7 ? 0 : ~Bitboard{0} << (8 * (rank + 1));
    }
    return rank == 0 ? 0 : (Bitboard{1} << (8 * rank)) - 1;
}

struct PawnSide {
    int score = 0;
    Bitboard passed = 0;
};

PawnSide enhanced_pawns(Bitboard own, Bitboard enemy, Color color, int phase) {
    PawnSide result{pawn_structure(own, enemy, color, phase), 0};
    const auto defended = pawn_attacks(own, color);
    const auto danger = pawn_attacks(enemy, opposite(color));
    bool previous = false;
    int islands = 0;
    for (int file = 0; file < 8; ++file) {
        const bool occupied = (own & (file_a << file)) != 0;
        if (occupied && !previous) ++islands;
        previous = occupied;
    }
    result.score -= 8 * std::max(0, islands - 1);

    auto remaining = own;
    while (remaining) {
        const int square = pop_square(remaining);
        const int rank = square / 8, file = square % 8;
        const int relative = relative_rank(square, color);
        const auto ahead = forward_ranks(rank, color);
        const auto adjacent = neighbor_files(file);
        const auto same = file_a << file;
        if (!(enemy & ahead & (adjacent | same)) && !(own & ahead & same)) {
            result.passed |= bit(square);
            if (defended & bit(square)) result.score += 10 + relative * 2;
            continue;
        }
        const int next = square + (color == Color::White ? 8 : -8);
        // A backward pawn has no adjacent support from its own rank or behind.
        if (next >= 0 && next < 64 && !(own & adjacent & ~ahead) &&
            !(own & same & ahead) && (danger & bit(next))) {
            result.score -= 12;
        }
    }
    remaining = result.passed;
    while (remaining) {
        const int square = pop_square(remaining);
        const int file = square % 8;
        if (result.passed & neighbor_files(file)) {
            result.score += blend(5, 12, phase);
        }
    }
    return result;
}

struct AttackSummary {
    Bitboard all = 0;
    Bitboard pawn = 0;
};

int shelter(int king, Bitboard own, Bitboard enemy, Color color) {
    int file = king % 8, rank = king / 8;
    int dir = color == Color::White ? 1 : -1;
    int score = 0;
    for (int f = std::max(0, file - 1); f <= std::min(7, file + 1); ++f) {
        if (inside(f, rank + dir) && (own & bit((rank + dir) * 8 + f))) {
            score += 12;
        } else if (inside(f, rank + 2 * dir) &&
                   (own & bit((rank + 2 * dir) * 8 + f))) {
            score += 6;
        } else {
            score -= 12;
        }
        Bitboard mask = file_a << f;
        if (!(own & mask)) score -= (enemy & mask) ? 10 : 18;
    }
    return score;
}

Evaluation side(const Position& position, Color color, int phase, bool reference,
                AttackSummary* summary = nullptr) {
    Evaluation score;
    Color enemy_color = opposite(color);
    auto own = position.occupied(color);
    auto enemy = position.occupied(enemy_color);
    auto occupied = own | enemy;
    auto pawns = position.pieces(color, Piece::Pawn);
    auto enemy_pawns = position.pieces(enemy_color, Piece::Pawn);
    auto enemy_pawn_attacks = pawn_attacks(enemy_pawns, enemy_color);
    auto king_bits = position.pieces(color, Piece::King);
    auto enemy_king_bits = position.pieces(enemy_color, Piece::King);
    int king = pop_square(king_bits);
    int enemy_king = pop_square(enemy_king_bits);
    auto zone = attacks(Piece::King, enemy_king, occupied) | bit(enemy_king);
    int pressure = 0;
    int attackers = 0;
    if (summary) {
        summary->pawn = pawn_attacks(pawns, color);
        summary->all = summary->pawn | attacks(Piece::King, king, occupied);
    } else {
        score.pawns = pawn_structure(pawns, enemy_pawns, color, phase);
    }
    score.bishop_pair = count(position.pieces(color, Piece::Bishop)) >= 2
        ? blend(25, 40, phase) : 0;

    for (unsigned i = 0; i < 6; ++i) {
        auto piece = static_cast<Piece>(i);
        auto pieces = position.pieces(color, piece);
        if (reference) score.material += material_value[i] * count(pieces);
        if (!reference && (piece == Piece::Pawn || piece == Piece::King)) continue;
        while (pieces) {
            int square = pop_square(pieces);
            if (reference) score.placement += placement(piece, square, color, phase);
            if (piece == Piece::Pawn || piece == Piece::King) continue;

            auto targets = attacks(piece, square, occupied);
            int mobility = count(targets & ~own & ~enemy_pawn_attacks);
            int weight = piece == Piece::Knight || piece == Piece::Bishop
                ? 4 : piece == Piece::Rook ? 2 : 1;
            score.mobility += weight * mobility;
            pressure += weight * count(targets & zone);
            if (summary) {
                summary->all |= targets;
                if (targets & zone) ++attackers;
                const int rank = relative_rank(square, color);
                if ((piece == Piece::Knight || piece == Piece::Bishop) &&
                    rank >= 3 && rank <= 5 && (summary->pawn & bit(square)) &&
                    !(enemy_pawns & neighbor_files(square % 8) &
                      forward_ranks(square / 8, color))) {
                    score.outposts += piece == Piece::Knight ? 22 : 12;
                }
            }

            if (piece == Piece::Rook) {
                auto file = file_a << (square % 8);
                if (!(pawns & file)) {
                    score.rook_activity += (enemy_pawns & file) ? 12 : 25;
                }
                if (summary && (targets & position.pieces(color, Piece::Rook))) {
                    score.rook_activity += 6;
                }
                if (relative_rank(square, color) == 6) {
                    score.rook_activity += 20;
                }
            }
        }
    }
    score.king_safety = blend(shelter(king, pawns, enemy_pawns, color)
                              + 3 * pressure, 0, phase);
    if (summary) {
        // Coordinated attacks matter more than isolated zone contact.
        if (attackers >= 2) {
            score.king_safety += blend(std::min(72, pressure * attackers / 2), 0, phase);
        }
        auto storm = pawns & (neighbor_files(enemy_king % 8) |
                              (file_a << (enemy_king % 8)));
        while (storm) {
            const int square = pop_square(storm);
            const int distance = std::abs(square / 8 - enemy_king / 8);
            if (relative_rank(square, color) >= 3 && distance <= 3) {
                score.king_safety += blend(6 * (4 - distance), 0, phase);
            }
        }
    }
    return score;
}

int threat_score(const Position& position, Color victim, const AttackSummary& ours,
                 const AttackSummary& theirs) {
    constexpr int hanging[] = {5, 14, 14, 20, 28};
    constexpr int pawn_attack[] = {0, 10, 10, 15, 20};
    int score = 0;
    for (unsigned i = 0; i < 5; ++i) {
        const auto targets = position.pieces(victim, static_cast<Piece>(i));
        score += hanging[i] * count(targets & ours.all & ~theirs.all);
        score += pawn_attack[i] * count(targets & ours.pawn);
    }
    return score;
}

int king_distance(int a, int b) {
    return std::max(std::abs(a % 8 - b % 8), std::abs(a / 8 - b / 8));
}

int passed_endgame(const Position& position, Bitboard passed, Color color, int phase) {
    auto own_king = position.pieces(color, Piece::King);
    auto enemy_king = position.pieces(opposite(color), Piece::King);
    const int own = pop_square(own_king), enemy = pop_square(enemy_king);
    const auto occupied = position.occupied(Color::White) | position.occupied(Color::Black);
    int score = 0;
    while (passed) {
        const int square = pop_square(passed);
        const int next = square + (color == Color::White ? 8 : -8);
        if (next < 0 || next >= 64) continue;
        const int rank = relative_rank(square, color);
        const int proximity = king_distance(enemy, next) - king_distance(own, next);
        int bonus = proximity * (3 + rank);
        if (occupied & bit(next)) bonus -= 10 + rank;
        score += blend(0, bonus, phase);
    }
    return score;
}

int conversion(const Position& position, Color color) {
    // Bare-king conversion heuristic, not a tablebase.
    const auto enemy = opposite(color);
    if (position.occupied(enemy) != position.pieces(enemy, Piece::King)) return 0;
    if (position.pieces(color, Piece::Pawn)) return 0;
    const auto heavy = position.pieces(color, Piece::Rook) | position.pieces(color, Piece::Queen);
    const auto bishops = position.pieces(color, Piece::Bishop);
    const auto knights = position.pieces(color, Piece::Knight);
    constexpr Bitboard light = 0x55aa55aa55aa55aaULL;
    const bool two_colors = (bishops & light) && (bishops & ~light);
    if (!heavy && !two_colors && !(bishops && knights)) return 0;
    auto own_bits = position.pieces(color, Piece::King);
    auto enemy_bits = position.pieces(enemy, Piece::King);
    const int own = pop_square(own_bits), target = pop_square(enemy_bits);
    const int edge = std::min({target % 8, 7 - target % 8,
                               target / 8, 7 - target / 8});
    int score = 20 * (3 - edge) + 8 * (7 - king_distance(own, target));
    if (!heavy && !two_colors && bishops && knights) {
        // Bishop+knight: guide the defending king toward bishop-colored corners.
        const bool color_light = (bishops & light) != 0;
        int nearest = 7;
        for (int corner : {0, 7, 56, 63}) {
            if (((bit(corner) & light) != 0) == color_light) {
                nearest = std::min(nearest, king_distance(target, corner));
            }
        }
        score += 12 * (7 - nearest);
    }
    return score;
}

std::uint64_t mix(std::uint64_t value) {
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31);
}

} // namespace

int Evaluation::white_score() const {
    if (kpk_known) return kpk_score;
    const int raw = std::clamp(material + placement + pawns + mobility +
        bishop_pair + rook_activity + king_safety + threats + outposts +
        endgame + race + opposition, -20000, 20000);
    return raw * scale / 100;
}

Evaluation evaluate_details_reference(const Position& position) {
    int phase = 0;
    for (auto color : {Color::White, Color::Black}) {
        for (unsigned i = 0; i < 6; ++i) {
            phase += phase_value[i] *
                count(position.pieces(color, static_cast<Piece>(i)));
        }
    }
    phase = std::min(phase, 24);
    auto white = side(position, Color::White, phase, true);
    auto black = side(position, Color::Black, phase, true);
    return {
        white.material - black.material,
        white.placement - black.placement,
        white.pawns - black.pawns,
        white.mobility - black.mobility,
        white.bishop_pair - black.bishop_pair,
        white.rook_activity - black.rook_activity,
        white.king_safety - black.king_safety,
        phase
    };
}

Evaluation evaluate_details(const Position& position) {
    const auto& base = position.base_evaluation();
    const int phase = std::min(base.phase, 24);
    auto white = side(position, Color::White, phase, false);
    auto black = side(position, Color::Black, phase, false);
    auto wk = position.pieces(Color::White, Piece::King);
    auto bk = position.pieces(Color::Black, Piece::King);
    const int king_placement = placement(Piece::King, pop_square(wk), Color::White, phase)
                             - placement(Piece::King, pop_square(bk), Color::Black, phase);
    return {
        base.material,
        base.placement + king_placement,
        white.pawns - black.pawns,
        white.mobility - black.mobility,
        white.bishop_pair - black.bishop_pair,
        white.rook_activity - black.rook_activity,
        white.king_safety - black.king_safety,
        phase
    };
}

int evaluate(const Position& position) {
    int score = evaluate_details(position).white_score();
    return position.turn() == Color::White ? score : -score;
}

Evaluator::Evaluator(bool positional, unsigned pawn_slots, bool endgame,
                     EndgameWeights weights)
    : positional_(positional), endgame_(endgame), weights_(weights) {
    if (pawn_slots > 16384) throw std::invalid_argument("Pawn cache slots 0..16384");
    if (!positional || pawn_slots == 0) return;
    unsigned slots = 1;
    while (slots <= pawn_slots / 2) slots *= 2;
    entries_.resize(slots);
}

Evaluator::Pawns Evaluator::pawns(Bitboard white, Bitboard black, int phase) {
    Entry* entry = nullptr;
    if (!entries_.empty()) {
        ++probes_;
        const auto key = mix(white) ^ mix(black + 0x9e3779b97f4a7c15ULL) ^
                         mix(static_cast<unsigned>(phase));
        entry = &entries_[key & (entries_.size() - 1)];
        if (entry->valid && entry->white == white && entry->black == black &&
            entry->phase == phase) {
            ++hits_;
            return entry->data;
        }
    }
    const auto w = enhanced_pawns(white, black, Color::White, phase);
    const auto b = enhanced_pawns(black, white, Color::Black, phase);
    const Pawns data{w.score - b.score, w.passed, b.passed};
    if (entry) *entry = {white, black, phase, true, data};
    return data;
}

Evaluation Evaluator::details(const Position& position) {
    if (!positional_) return evaluate_details(position);
    const auto& base = position.base_evaluation();
    const int phase = std::min(base.phase, 24);
    const auto pawn_data = pawns(position.pieces(Color::White, Piece::Pawn),
                                 position.pieces(Color::Black, Piece::Pawn), phase);
    AttackSummary w, b;
    const auto white = side(position, Color::White, phase, false, &w);
    const auto black = side(position, Color::Black, phase, false, &b);
    Evaluation result;
    result.phase = phase;
    result.material = base.material;
    result.placement = blend(base.middle, base.ending, phase);
    result.pawns = pawn_data.score;
    result.mobility = white.mobility - black.mobility;
    result.bishop_pair = white.bishop_pair - black.bishop_pair;
    result.rook_activity = white.rook_activity - black.rook_activity;
    result.king_safety = white.king_safety - black.king_safety;
    result.outposts = white.outposts - black.outposts;
    result.threats = threat_score(position, Color::Black, w, b) -
                     threat_score(position, Color::White, b, w);
    result.endgame = passed_endgame(position, pawn_data.white_passed, Color::White, phase) -
                     passed_endgame(position, pawn_data.black_passed, Color::Black, phase) +
                     conversion(position, Color::White) - conversion(position, Color::Black);
    if (endgame_) {
        const auto terms = endgame_terms(position, pawn_data.white_passed,
                                         pawn_data.black_passed, weights_);
        result.race = terms.race;
        result.opposition = terms.opposition;
        result.scale = terms.scale;
        const auto kpk = probe_kpk(position);
        if (kpk.applicable) {
            result.kpk_known = true;
            // Win guidance below promotion material, not a mate distance.
            const int value = kpk.pawn_wins ? 550 - 5 * static_cast<int>(kpk.conversion_plies) : 0;
            result.kpk_score = kpk.pawn_color == Color::White ? value : -value;
        }
    }
    return result;
}

int Evaluator::score(const Position& position) {
    if (positional_ && endgame_) {
        const auto kpk = probe_kpk(position);
        if (kpk.applicable) {
            const int value = kpk.pawn_wins ? 550 - 5 * static_cast<int>(kpk.conversion_plies) : 0;
            return kpk.pawn_color == position.turn() ? value : -value;
        }
    }
    const int white = details(position).white_score();
    return position.turn() == Color::White ? white : -white;
}

} // namespace renzy::chess
