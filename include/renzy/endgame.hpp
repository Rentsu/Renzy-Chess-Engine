#ifndef RENZY_ENDGAME_HPP
#define RENZY_ENDGAME_HPP

#include "renzy/chess.hpp"

#include <cstddef>

namespace renzy::chess {

struct KpkResult {
    bool applicable = false;
    bool pawn_wins = false;
    Color pawn_color = Color::White;
    unsigned conversion_plies = 0; // To safe promotion or pawn checkmate, not DTM.
};

// Theoretical KPK result, without clocks or repetition history.
KpkResult probe_kpk(const Position& position);
constexpr std::size_t kpk_entries = 24 * 64 * 64 * 2;

// Heuristic scaling only; never claim a rules draw for these positions.
struct EndgameTerms {
    int race = 0;
    int opposition = 0;
    int scale = 100;
};

struct EndgameWeights {
    int race = 90;      // maximum pawn-race bonus in cp
    int opposition = 12;
    int wrong_bishop_scale = 10;
    int opposite_bishop_scale = 70;
};

EndgameTerms endgame_terms(const Position& position, Bitboard white_passed,
                           Bitboard black_passed, EndgameWeights weights = {});

} // namespace renzy::chess

#endif
