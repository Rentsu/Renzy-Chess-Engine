#ifndef RENZY_CHESS_HPP
#define RENZY_CHESS_HPP

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace renzy::chess {

using Bitboard = std::uint64_t;

enum class Color : unsigned { White, Black };
enum class Piece : unsigned {
    Pawn, Knight, Bishop, Rook, Queen, King, None
};

struct Move {
    int from;
    int to;
    Piece promotion = Piece::None;

    std::string uci() const;
    bool operator==(const Move& other) const;
};

enum class Status { Playing, Check, Checkmate, Stalemate };

struct BaseEvaluation {
    int material = 0;  // White minus Black
    int placement = 0; // Non-king placement, White minus Black
    int phase = 0;     // Unclamped sum for promotions
    int middle = 0;    // Tapered placement, White minus Black
    int ending = 0;
};

class Position {
public:
    static constexpr std::string_view start_fen =
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

    static Position start();
    static Position from_fen(std::string_view fen);

    std::string fen() const;
    Color turn() const { return turn_; }
    std::uint64_t key() const { return key_; }
    // Identity for threefold repetition: omit an unusable en passant target.
    std::uint64_t repetition_key() const;
    unsigned halfmove_clock() const { return halfmove_; }
    bool insufficient_material() const;
    // Static exchange estimate for a legal move (centipawns).
    int static_exchange(const Move& move) const;
    Bitboard pieces(Color color, Piece piece) const;
    Bitboard occupied(Color color) const;
    bool in_check(Color color) const;
    Status status() const;

    std::vector<Move> legal_moves() const;
    std::vector<Move> legal_tactical_moves() const;
    bool has_legal_move() const;
    // Copy-and-check reference path for differential verification.
    std::vector<Move> legal_moves_reference() const;
    const BaseEvaluation& base_evaluation() const { return base_; }
    bool play(const Move& move);
    bool play(std::string_view uci);
    std::uint64_t perft(unsigned depth) const;

private:
    friend class Searcher;

    Position() = default;

    // Piece codes: 0 is empty, 1..6 are white, 7..12 are black.
    std::array<unsigned char, 64> board_{};
    std::array<std::array<Bitboard, 6>, 2> bits_{};
    std::array<Bitboard, 2> occupancy_{};
    BaseEvaluation base_{};
    Color turn_ = Color::White;
    unsigned rights_ = 0;
    int ep_ = -1;
    unsigned halfmove_ = 0;
    unsigned fullmove_ = 1;
    std::uint64_t key_ = 0;

    void put(int square, unsigned char code);
    std::uint64_t state_key() const;
    bool attacked(int square, Color by) const;
    std::vector<Move> pseudo_moves(bool tactical_only = false) const;
    void pseudo_moves_into(std::vector<Move>& moves, bool tactical_only) const;
    void legal_moves_into(std::vector<Move>& moves, bool tactical_only) const;
    bool has_legal_move_into(std::vector<Move>& scratch) const;
    Bitboard pinned_pieces() const;
    bool legal_candidate(const Move& move, bool checked, Bitboard pinned) const;
    std::vector<Move> filtered_moves(bool tactical_only) const;
    void apply(const Move& move);
    int exchange_reply(int target) const;
};

} // namespace renzy::chess

#endif
