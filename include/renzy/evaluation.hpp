#ifndef RENZY_EVALUATION_HPP
#define RENZY_EVALUATION_HPP

#include "renzy/chess.hpp"
#include "renzy/endgame.hpp"

#include <cstddef>

namespace renzy::chess {

// Each field is White minus Black, in centipawns.
struct Evaluation {
    int material = 0;
    int placement = 0;
    int pawns = 0;
    int mobility = 0;
    int bishop_pair = 0;
    int rook_activity = 0;
    int king_safety = 0;
    int phase = 0; // 0 = endgame, 24 = opening/middlegame
    int threats = 0;
    int outposts = 0;
    int endgame = 0;
    int race = 0;
    int opposition = 0;
    int scale = 100;
    bool kpk_known = false;
    int kpk_score = 0;

    int white_score() const;
};

Evaluation evaluate_details(const Position& position);
Evaluation evaluate_details_reference(const Position& position);
int evaluate(const Position& position);

// One evaluator per search. No mutable global cache or external dependencies.
class Evaluator {
public:
    explicit Evaluator(bool positional = true, unsigned pawn_slots = 4096,
                       bool endgame = false, EndgameWeights weights = {});
    Evaluation details(const Position& position);
    int score(const Position& position);
    std::uint64_t pawn_probes() const { return probes_; }
    std::uint64_t pawn_hits() const { return hits_; }
    std::size_t pawn_bytes() const { return entries_.size() * sizeof(Entry); }

private:
    struct Pawns {
        int score = 0;
        Bitboard white_passed = 0;
        Bitboard black_passed = 0;
    };
    struct Entry {
        Bitboard white = 0;
        Bitboard black = 0;
        int phase = 0;
        bool valid = false;
        Pawns data{};
    };
    bool positional_;
    bool endgame_;
    EndgameWeights weights_;
    std::vector<Entry> entries_;
    std::uint64_t probes_ = 0;
    std::uint64_t hits_ = 0;

    Pawns pawns(Bitboard white, Bitboard black, int phase);
};

} // namespace renzy::chess

#endif
