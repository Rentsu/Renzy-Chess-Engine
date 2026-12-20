#include "renzy/endgame.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace renzy::chess {
namespace {

constexpr std::uint8_t kpk_data[] = {
#include "kpk_data.inc"
};
static_assert(sizeof(kpk_data) == kpk_entries, "KPK table size");

Color opposite(Color side) {
    return side == Color::White ? Color::Black : Color::White;
}

Bitboard bit(int square) { return Bitboard{1} << square; }

int first(Bitboard bits) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_ctzll(bits);
#else
    int square = 0;
    while (!(bits & 1)) { bits >>= 1; ++square; }
    return square;
#endif
}

int count(Bitboard bits) {
    int result = 0;
    while (bits) { bits &= bits - 1; ++result; }
    return result;
}

int distance(int a, int b) {
    return std::max(std::abs(a % 8 - b % 8), std::abs(a / 8 - b / 8));
}

constexpr Bitboard file_a = 0x0101010101010101ULL;
constexpr Bitboard file_h = file_a << 7;
constexpr Bitboard light = 0x55aa55aa55aa55aaULL;

Bitboard pawn_attacks(Bitboard pawns, Color side) {
    return side == Color::White
        ? ((pawns & ~file_a) << 7) | ((pawns & ~file_h) << 9)
        : ((pawns & ~file_h) >> 7) | ((pawns & ~file_a) >> 9);
}

// Fastest unobstructed straight push, only if the enemy king cannot reach
// any landing square in time (ignoring our king's help). This is deliberately
// conservative but not an oracle when both sides can promote.
int promotion_time(const Position& position, Bitboard passed, Color side) {
    const auto occupied = position.occupied(Color::White) | position.occupied(Color::Black);
    const auto enemy = opposite(side);
    const int king = first(position.pieces(enemy, Piece::King));
    const auto enemy_attacks = pawn_attacks(position.pieces(enemy, Piece::Pawn), enemy);
    const int direction = side == Color::White ? 8 : -8;
    int best = 99;
    while (passed) {
        int square = first(passed);
        passed &= passed - 1;
        int pushes = 0;
        bool clear = true;
        const int initial_rank = side == Color::White ? 1 : 6;
        while (square / 8 != (side == Color::White ? 7 : 0)) {
            int next = square + direction;
            if (occupied & bit(next)) { clear = false; break; }
            if (pushes == 0 && square / 8 == initial_rank &&
                !(occupied & bit(next + direction))) {
                next += direction;
            }
            ++pushes;
            const int enemy_steps = pushes + (position.turn() == side ? 0 : 1);
            if (distance(king, next) <= enemy_steps || (enemy_attacks & bit(next))) {
                clear = false;
                break;
            }
            square = next;
        }
        if (clear) {
            const int plies = 2 * pushes - (position.turn() == side ? 1 : 0);
            best = std::min(best, plies);
        }
    }
    return best;
}

bool wrong_bishop_corner(const Position& position, Color side) {
    const Color enemy = opposite(side);
    const auto bishop = position.pieces(side, Piece::Bishop);
    const auto pawn = position.pieces(side, Piece::Pawn);
    if (count(bishop) != 1 || count(pawn) != 1 ||
        position.occupied(side) != (bishop | pawn | position.pieces(side, Piece::King)) ||
        position.occupied(enemy) != position.pieces(enemy, Piece::King)) return false;
    const int file = first(pawn) % 8;
    if (file != 0 && file != 7) return false;
    const int corner = (side == Color::White ? 56 : 0) + file;
    return position.pieces(enemy, Piece::King) == bit(corner) &&
           ((bishop & light) != 0) != ((bit(corner) & light) != 0);
}

bool opposite_bishops(const Position& position) {
    const auto w = position.pieces(Color::White, Piece::Bishop);
    const auto b = position.pieces(Color::Black, Piece::Bishop);
    const auto wp = position.pieces(Color::White, Piece::Pawn);
    const auto bp = position.pieces(Color::Black, Piece::Pawn);
    if (count(w) != 1 || count(b) != 1 || ((w & light) != 0) == ((b & light) != 0)) {
        return false;
    }
    if (std::abs(count(wp) - count(bp)) > 1 || count(wp | bp) < 2) return false;
    return position.occupied(Color::White) == (w | wp | position.pieces(Color::White, Piece::King)) &&
           position.occupied(Color::Black) == (b | bp | position.pieces(Color::Black, Piece::King));
}

} // namespace

KpkResult probe_kpk(const Position& position) {
    if (position.base_evaluation().phase != 0) return {};
    const auto wp = position.pieces(Color::White, Piece::Pawn);
    const auto bp = position.pieces(Color::Black, Piece::Pawn);
    const auto pawns = wp | bp;
    if (!pawns || (pawns & (pawns - 1))) return {};
    const auto white_king = position.pieces(Color::White, Piece::King);
    const auto black_king = position.pieces(Color::Black, Piece::King);
    if ((position.occupied(Color::White) | position.occupied(Color::Black)) !=
        (pawns | white_king | black_king)) return {};
    const Color side = wp ? Color::White : Color::Black;
    const bool attacker = position.turn() == side;
    int pawn = first(pawns);
    int king = first(side == Color::White ? white_king : black_king);
    int defender = first(side == Color::White ? black_king : white_king);
    if (side == Color::Black) { pawn ^= 56; king ^= 56; defender ^= 56; }
    if (pawn % 8 >= 4) { pawn ^= 7; king ^= 7; defender ^= 7; }
    if (pawn / 8 < 1 || pawn / 8 > 6 || distance(king, defender) <= 1 ||
        (attacker && defender / 8 == pawn / 8 + 1 &&
         std::abs(defender % 8 - pawn % 8) == 1)) return {};
    const auto index = ((((pawn / 8 - 1) * 4 + pawn % 8) * 64 +
                          king) * 64 + defender) * 2 + attacker;
    const unsigned value = kpk_data[index];
    return {true, value != 0, side, value ? value - 1 : 0};
}

EndgameTerms endgame_terms(const Position& position, Bitboard white_passed,
                           Bitboard black_passed, EndgameWeights weights) {
    EndgameTerms result;
    if (position.base_evaluation().phase > 2) return result;
    weights.race = std::clamp(weights.race, 0, 250);
    weights.opposition = std::clamp(weights.opposition, 0, 50);
    weights.wrong_bishop_scale = std::clamp(weights.wrong_bishop_scale, 0, 100);
    weights.opposite_bishop_scale = std::clamp(weights.opposite_bishop_scale, 0, 100);

    if (wrong_bishop_corner(position, Color::White) ||
        wrong_bishop_corner(position, Color::Black)) {
        result.scale = weights.wrong_bishop_scale;
    } else if (opposite_bishops(position)) {
        result.scale = weights.opposite_bishop_scale;
    }

    const auto wk = position.pieces(Color::White, Piece::King);
    const auto bk = position.pieces(Color::Black, Piece::King);
    const auto wp = position.pieces(Color::White, Piece::Pawn);
    const auto bp = position.pieces(Color::Black, Piece::Pawn);
    if ((position.occupied(Color::White) | position.occupied(Color::Black)) !=
        (wk | bk | wp | bp) || !(wp | bp)) return result;

    const int white_time = promotion_time(position, white_passed, Color::White);
    const int black_time = promotion_time(position, black_passed, Color::Black);
    if (white_time < black_time) {
        result.race = std::min(weights.race, 15 * (black_time - white_time));
    } else if (black_time < white_time) {
        result.race = -std::min(weights.race, 15 * (white_time - black_time));
    }

    const int w = first(wk), b = first(bk);
    const bool direct = (w % 8 == b % 8 && std::abs(w / 8 - b / 8) == 2) ||
                        (w / 8 == b / 8 && std::abs(w % 8 - b % 8) == 2);
    // Opposition is a soft local preference, not a win/draw rule.
    if (direct && wp && bp && !position.in_check(position.turn())) {
        auto pawns = wp | bp;
        while (pawns) {
            const int square = first(pawns);
            pawns &= pawns - 1;
            if (distance(square, w) <= 3 && distance(square, b) <= 3) {
                result.opposition = position.turn() == Color::White
                    ? -weights.opposition : weights.opposition;
                break;
            }
        }
    }
    return result;
}

} // namespace renzy::chess
