#include "renzy/chess.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace renzy::chess {
namespace {

constexpr std::string_view symbols = ".PNBRQKpnbrqk";
constexpr unsigned WK = 1, WQ = 2, BK = 4, BQ = 8;
constexpr int knight[8][2] = {
    {1, 2}, {2, 1}, {-1, 2}, {-2, 1},
    {1, -2}, {2, -1}, {-1, -2}, {-2, -1}
};
constexpr int rays[8][2] = {
    {1, 0}, {-1, 0}, {0, 1}, {0, -1},
    {1, 1}, {-1, 1}, {1, -1}, {-1, -1}
};

constexpr auto leaper_masks(const int (&steps)[8][2]) {
    std::array<Bitboard, 64> result{};
    for (int square = 0; square < 64; ++square) {
        for (const auto& delta : steps) {
            int file = square % 8 + delta[0];
            int rank = square / 8 + delta[1];
            if (file >= 0 && file < 8 && rank >= 0 && rank < 8) {
                result[square] |= Bitboard{1} << (rank * 8 + file);
            }
        }
    }
    return result;
}

constexpr auto knight_masks = leaper_masks(knight);
constexpr auto king_masks = leaper_masks(rays);

// Fixed SplitMix64 sequence: deterministic across platforms.
constexpr std::uint64_t next_key(std::uint64_t& state) {
    auto value = (state += 0x9e3779b97f4a7c15ULL);
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31);
}

struct ZobristKeys {
    std::array<std::array<std::uint64_t, 64>, 12> pieces{};
    std::array<std::uint64_t, 16> castling{};
    std::array<std::uint64_t, 8> en_passant{};
    std::uint64_t black = 0;

    constexpr ZobristKeys() {
        std::uint64_t state = 0x52454e5a59434853ULL;
        for (auto& piece : pieces) {
            for (auto& key : piece) key = next_key(state);
        }
        for (auto& key : castling) key = next_key(state);
        for (auto& key : en_passant) key = next_key(state);
        black = next_key(state);
    }
};

constexpr ZobristKeys zobrist;

unsigned index(Color c) { return static_cast<unsigned>(c); }
unsigned index(Piece p) { return static_cast<unsigned>(p); }
Color opposite(Color c) {
    return c == Color::White ? Color::Black : Color::White;
}
unsigned char code(Color c, Piece p) {
    return static_cast<unsigned char>(1 + 6 * index(c) + index(p));
}
Color color_of(unsigned char p) {
    return p <= 6 ? Color::White : Color::Black;
}
Piece type_of(unsigned char p) {
    return p ? static_cast<Piece>((p - 1) % 6) : Piece::None;
}
bool on_board(int f, int r) {
    return f >= 0 && f < 8 && r >= 0 && r < 8;
}
Bitboard bit(int square) { return Bitboard{1} << square; }

int first(Bitboard b) {
#if (defined(__GNUC__) || defined(__clang__)) && !defined(RENZY_PORTABLE_BITS)
    return __builtin_ctzll(b);
#else
    int square = 0;
    while ((b & 1) == 0) {
        ++square;
        b >>= 1;
    }
    return square;
#endif
}

constexpr int magnitude(int value) {
    return value < 0 ? -value : value;
}

constexpr auto base_values() {
    std::array<std::array<BaseEvaluation, 64>, 13> table{};
    constexpr int values[] = {100, 320, 335, 500, 900, 0};
    constexpr int phases[] = {0, 1, 1, 2, 4, 0};
    for (unsigned char code = 1; code <= 12; ++code) {
        const int type = (code - 1) % 6;
        const int sign = code <= 6 ? 1 : -1;
        for (int square = 0; square < 64; ++square) {
            const int rank = sign > 0 ? square / 8 : 7 - square / 8;
            const int center = 14 - magnitude(2 * (square % 8) - 7)
                                  - magnitude(2 * (square / 8) - 7);
            int place = 0;
            switch (type) {
            case 0: place = 5 * rank + 2 * center; break;
            case 1: place = 5 * center; break;
            case 2: place = 2 * center; break;
            case 4: place = center; break;
            default: break; // King placement is phase-dependent.
            }
            // Compact handcrafted tapered piece-square tables.
            constexpr int pawn_middle[] = {0, 0, 5, 14, 22, 30, 42, 0};
            constexpr int pawn_ending[] = {0, 0, 6, 14, 26, 44, 70, 0};
            const int file = square % 8;
            const bool edge = file == 0 || file == 7 || rank == 0 || rank == 7;
            int middle = 0, ending = 0;
            switch (type) {
            case 0:
                middle = pawn_middle[rank] + 2 * center;
                ending = pawn_ending[rank] + center;
                break;
            case 1:
                middle = 5 * center - (edge ? 10 : 0) - (rank == 0 ? 8 : 0);
                ending = 3 * center - (edge ? 6 : 0);
                break;
            case 2:
                middle = 3 * center - (rank == 0 ? 10 : 0);
                ending = 2 * center;
                break;
            case 3:
                middle = center;
                ending = 2 * center;
                break;
            case 4:
                middle = center - (rank >= 3 ? 6 : 0);
                ending = 3 * center;
                break;
            case 5:
                middle = -4 * center - 6 * rank +
                         (rank == 0 && (file == 2 || file == 6) ? 18 : 0);
                ending = 7 * center;
                break;
            }
            table[code][square] = {sign * values[type], sign * place, phases[type],
                                   sign * middle, sign * ending};
        }
    }
    return table;
}

constexpr auto base_table = base_values();

int parse_square(std::string_view s) {
    if (s.size() != 2 || s[0] < 'a' || s[0] > 'h' ||
        s[1] < '1' || s[1] > '8') return -1;
    return s[0] - 'a' + 8 * (s[1] - '1');
}
std::string square_name(int s) {
    if (s < 0 || s >= 64) throw std::invalid_argument("Invalid square");
    return {char('a' + s % 8), char('1' + s / 8)};
}
unsigned number(const std::string& s) {
    unsigned n = 0;
    auto result = std::from_chars(s.data(), s.data() + s.size(), n);
    if (result.ec != std::errc{} || result.ptr != s.data() + s.size()) {
        throw std::invalid_argument("Invalid FEN counter");
    }
    return n;
}
void increment(unsigned& n) {
    if (n != std::numeric_limits<unsigned>::max()) ++n;
}

} // namespace

std::string Move::uci() const {
    std::string result = square_name(from) + square_name(to);
    if (promotion != Piece::None) {
        switch (promotion) {
        case Piece::Queen: result += 'q'; break;
        case Piece::Rook: result += 'r'; break;
        case Piece::Bishop: result += 'b'; break;
        case Piece::Knight: result += 'n'; break;
        default: throw std::invalid_argument("Invalid promotion");
        }
    }
    return result;
}

bool Move::operator==(const Move& m) const {
    return from == m.from && to == m.to && promotion == m.promotion;
}

void Position::put(int s, unsigned char p) {
    auto old = board_[s];
    const auto& before = base_table[old][s];
    const auto& after = base_table[p][s];
    base_.material += after.material - before.material;
    base_.placement += after.placement - before.placement;
    base_.phase += after.phase - before.phase;
    base_.middle += after.middle - before.middle;
    base_.ending += after.ending - before.ending;
    if (old) {
        bits_[index(color_of(old))][index(type_of(old))] &= ~bit(s);
        occupancy_[index(color_of(old))] &= ~bit(s);
        key_ ^= zobrist.pieces[old - 1][s];
    }
    board_[s] = p;
    if (p) {
        bits_[index(color_of(p))][index(type_of(p))] |= bit(s);
        occupancy_[index(color_of(p))] |= bit(s);
        key_ ^= zobrist.pieces[p - 1][s];
    }
}

std::uint64_t Position::state_key() const {
    auto key = zobrist.castling[rights_];
    if (turn_ == Color::Black) key ^= zobrist.black;
    if (ep_ >= 0) key ^= zobrist.en_passant[ep_ % 8];
    return key;
}

Position Position::start() { return from_fen(start_fen); }

Position Position::from_fen(std::string_view fen) {
    Position p;
    std::istringstream in{std::string(fen)};
    std::string placement, side, rights, ep, half, full, extra;
    if (!(in >> placement >> side >> rights >> ep >> half >> full) ||
        in >> extra) throw std::invalid_argument("Expected six FEN fields");

    int rank = 7, file = 0;
    for (char ch : placement) {
        if (ch == '/') {
            if (file != 8 || rank == 0) {
                throw std::invalid_argument("Invalid FEN rank");
            }
            --rank;
            file = 0;
        } else if (ch >= '1' && ch <= '8') {
            file += ch - '0';
            if (file > 8) throw std::invalid_argument("Invalid FEN width");
        } else {
            auto piece = symbols.find(ch);
            if (piece == std::string_view::npos || piece == 0 || file >= 8) {
                throw std::invalid_argument("Invalid FEN piece");
            }
            if ((ch == 'P' || ch == 'p') && (rank == 0 || rank == 7)) {
                throw std::invalid_argument("Pawn on promotion rank");
            }
            p.put(rank * 8 + file++, static_cast<unsigned char>(piece));
        }
    }
    if (rank != 0 || file != 8) throw std::invalid_argument("Incomplete board");
    if (side == "w") p.turn_ = Color::White;
    else if (side == "b") p.turn_ = Color::Black;
    else throw std::invalid_argument("Invalid side");

    for (Color color : {Color::White, Color::Black}) {
        Bitboard king = p.pieces(color, Piece::King);
        if (!king || (king & (king - 1))) {
            throw std::invalid_argument("Expected one king per side");
        }
    }
    if (rights != "-") {
        for (char ch : rights) {
            auto i = std::string_view("KQkq").find(ch);
            if (i == std::string_view::npos || (p.rights_ & (1u << i))) {
                throw std::invalid_argument("Invalid castling rights");
            }
            p.rights_ |= 1u << i;
        }
    }
    for (Color c : {Color::White, Color::Black}) {
        int home = c == Color::White ? 0 : 56;
        unsigned k = c == Color::White ? WK : BK;
        unsigned q = c == Color::White ? WQ : BQ;
        if (((p.rights_ & (k | q)) &&
             p.board_[home + 4] != code(c, Piece::King)) ||
            ((p.rights_ & k) && p.board_[home + 7] != code(c, Piece::Rook)) ||
            ((p.rights_ & q) && p.board_[home] != code(c, Piece::Rook))) {
            throw std::invalid_argument("Castling pieces absent");
        }
    }
    if (ep != "-") {
        p.ep_ = parse_square(ep);
        int dir = p.turn_ == Color::White ? 8 : -8;
        int wanted_rank = p.turn_ == Color::White ? 5 : 2;
        if (p.ep_ < 0 || p.ep_ / 8 != wanted_rank || p.board_[p.ep_] ||
            p.board_[p.ep_ - dir] != code(opposite(p.turn_), Piece::Pawn) ||
            p.board_[p.ep_ + dir]) {
            throw std::invalid_argument("Invalid en passant target");
        }
    }
    p.halfmove_ = number(half);
    p.fullmove_ = number(full);
    if (p.fullmove_ == 0) throw std::invalid_argument("Invalid fullmove");
    if (p.in_check(opposite(p.turn_))) {
        throw std::invalid_argument("Side not to move is in check");
    }
    p.key_ ^= p.state_key();
    return p;
}

std::string Position::fen() const {
    std::string s;
    for (int rank = 7; rank >= 0; --rank) {
        int empty = 0;
        for (int file = 0; file < 8; ++file) {
            auto p = board_[8 * rank + file];
            if (!p) {
                ++empty;
                continue;
            }
            if (empty) s += char('0' + empty);
            empty = 0;
            s += symbols[p];
        }
        if (empty) s += char('0' + empty);
        if (rank) s += '/';
    }
    s += turn_ == Color::White ? " w " : " b ";
    if (!rights_) s += '-';
    for (unsigned i = 0; i < 4; ++i) {
        if (rights_ & (1u << i)) s += "KQkq"[i];
    }
    s += ' ';
    s += ep_ < 0 ? "-" : square_name(ep_);
    s += ' ' + std::to_string(halfmove_) + ' ' + std::to_string(fullmove_);
    return s;
}

Bitboard Position::pieces(Color c, Piece p) const {
    return p == Piece::None ? 0 : bits_[index(c)][index(p)];
}
Bitboard Position::occupied(Color c) const {
    return occupancy_[index(c)];
}

bool Position::attacked(int square, Color by) const {
    int f = square % 8, r = square / 8;
    int pawn_rank = r + (by == Color::White ? -1 : 1);
    for (int df : {-1, 1}) {
        if (on_board(f + df, pawn_rank) &&
            board_[pawn_rank * 8 + f + df] == code(by, Piece::Pawn)) {
            return true;
        }
    }
    if (knight_masks[square] & pieces(by, Piece::Knight)) return true;
    if (king_masks[square] & pieces(by, Piece::King)) return true;
    for (int i = 0; i < 8; ++i) {
        int x = f + rays[i][0], y = r + rays[i][1];
        while (on_board(x, y)) {
            auto p = board_[8 * y + x];
            if (p) {
                if (color_of(p) == by) {
                    Piece type = type_of(p);
                    if (type == Piece::Queen ||
                        (i < 4 && type == Piece::Rook) ||
                        (i >= 4 && type == Piece::Bishop)) return true;
                }
                break;
            }
            x += rays[i][0];
            y += rays[i][1];
        }
    }
    return false;
}

bool Position::in_check(Color c) const {
    auto king = pieces(c, Piece::King);
    if (!king) throw std::logic_error("Missing king");
    return attacked(first(king), opposite(c));
}

std::vector<Move> Position::pseudo_moves(bool tactical_only) const {
    std::vector<Move> moves;
    pseudo_moves_into(moves, tactical_only);
    return moves;
}

void Position::pseudo_moves_into(std::vector<Move>& moves, bool tactical_only) const {
    moves.clear();
    moves.reserve(tactical_only ? 32 : 96);
    Color enemy = opposite(turn_);
    auto add = [&](int from, int to, Piece type) {
        if (type == Piece::Pawn && (to / 8 == 0 || to / 8 == 7)) {
            for (Piece promo : {Piece::Queen, Piece::Rook,
                                Piece::Bishop, Piece::Knight}) {
                moves.push_back({from, to, promo});
            }
        } else if (!tactical_only || board_[to] ||
                   (type == Piece::Pawn && to == ep_)) {
            moves.push_back({from, to});
        }
    };
    Bitboard own = occupied(turn_);
    while (own) {
        int from = first(own);
        own &= own - 1;
        auto type = type_of(board_[from]);
        int f = from % 8, r = from / 8;
        auto target = [&](int to) {
            return board_[to] && color_of(board_[to]) == enemy &&
                   type_of(board_[to]) != Piece::King;
        };
        if (type == Piece::Pawn) {
            int dir = turn_ == Color::White ? 1 : -1;
            int next = r + dir;
            if (!on_board(f, next)) continue;
            int to = next * 8 + f;
            if (!board_[to]) {
                add(from, to, type);
                if (r == (turn_ == Color::White ? 1 : 6) &&
                    !board_[to + dir * 8]) add(from, to + dir * 8, type);
            }
            for (int df : {-1, 1}) {
                if (!on_board(f + df, next)) continue;
                int capture = to + df;
                if (target(capture) || capture == ep_) add(from, capture, type);
            }
            continue;
        }
        if (type == Piece::Knight) {
            for (const auto& delta : knight) {
                int x = f + delta[0], y = r + delta[1];
                if (!on_board(x, y)) continue;
                int to = 8 * y + x;
                if (!board_[to] || target(to)) add(from, to, type);
            }
            continue;
        }
        int begin = type == Piece::Bishop ? 4 : 0;
        int end = type == Piece::Rook ? 4 : 8;
        for (int i = begin; i < end; ++i) {
            int x = f + rays[i][0], y = r + rays[i][1];
            while (on_board(x, y)) {
                int to = 8 * y + x;
                if (board_[to]) {
                    if (target(to)) add(from, to, type);
                    break;
                }
                add(from, to, type);
                if (type == Piece::King) break;
                x += rays[i][0];
                y += rays[i][1];
            }
        }
        if (type == Piece::King && !tactical_only) {
            int home = turn_ == Color::White ? 0 : 56;
            unsigned k = turn_ == Color::White ? WK : BK;
            unsigned q = turn_ == Color::White ? WQ : BQ;
            if (from != home + 4 || attacked(from, enemy)) continue;

            // The king must not cross an attacked square.
            auto clear_transit = [&](int to) {
                Position transit = *this;
                transit.put(from, 0);
                transit.put(to, code(turn_, Piece::King));
                return !transit.attacked(to, enemy);
            };
            if ((rights_ & k) && board_[home + 7] == code(turn_, Piece::Rook) &&
                !board_[home + 5] && !board_[home + 6] &&
                clear_transit(home + 5)) {
                add(from, home + 6, type);
            }
            if ((rights_ & q) && board_[home] == code(turn_, Piece::Rook) &&
                !board_[home + 1] && !board_[home + 2] && !board_[home + 3] &&
                clear_transit(home + 3)) {
                add(from, home + 2, type);
            }
        }
    }
}

void Position::apply(const Move& m) {
    key_ ^= state_key();
    auto p = board_[m.from];
    Piece type = type_of(p);
    bool capture = board_[m.to] != 0;
    if (type == Piece::Pawn && m.to == ep_ && !capture) {
        put(m.to + (turn_ == Color::White ? -8 : 8), 0);
        capture = true;
    }
    if (type == Piece::King) {
        rights_ &= ~(turn_ == Color::White ? (WK | WQ) : (BK | BQ));
        if (m.to == m.from + 2) {
            put(m.from + 1, board_[m.from + 3]);
            put(m.from + 3, 0);
        } else if (m.to == m.from - 2) {
            put(m.from - 1, board_[m.from - 4]);
            put(m.from - 4, 0);
        }
    }
    for (auto square : {m.from, m.to}) {
        if (square == 0) rights_ &= ~WQ;
        if (square == 7) rights_ &= ~WK;
        if (square == 56) rights_ &= ~BQ;
        if (square == 63) rights_ &= ~BK;
    }
    put(m.from, 0);
    put(m.to, m.promotion == Piece::None ? p : code(turn_, m.promotion));
    ep_ = -1;
    if (type == Piece::Pawn && (m.to - m.from == 16 || m.from - m.to == 16)) {
        ep_ = (m.from + m.to) / 2;
    }
    if (capture || type == Piece::Pawn) halfmove_ = 0;
    else increment(halfmove_);
    if (turn_ == Color::Black) increment(fullmove_);
    turn_ = opposite(turn_);
    key_ ^= state_key();
}

std::uint64_t Position::repetition_key() const {
    if (ep_ < 0) return key_;
    const int rank = ep_ / 8 + (turn_ == Color::White ? -1 : 1);
    for (int file : {ep_ % 8 - 1, ep_ % 8 + 1}) {
        if (!on_board(file, rank)) continue;
        const int from = rank * 8 + file;
        if (board_[from] != code(turn_, Piece::Pawn)) continue;
        Position child = *this;
        child.apply({from, ep_});
        if (!child.in_check(turn_)) return key_;
    }
    return key_ ^ zobrist.en_passant[ep_ % 8];
}

bool Position::insufficient_material() const {
    const auto both = [&](Piece piece) {
        return pieces(Color::White, piece) | pieces(Color::Black, piece);
    };
    if (both(Piece::Pawn) || both(Piece::Rook) || both(Piece::Queen)) return false;
    const auto bishops = both(Piece::Bishop);
    const auto knights = both(Piece::Knight);
    const auto minors = bishops | knights;
    if (!minors || !(minors & (minors - 1))) return true;
    constexpr Bitboard light = 0x55aa55aa55aa55aaULL;
    return !knights && (!(bishops & light) || !(bishops & ~light));
}

namespace {

constexpr std::array<int, 7> exchange_values = {100, 320, 335, 500, 900, 20000, 0};

int exchange_value(Piece piece) {
    return exchange_values[static_cast<unsigned>(piece)];
}

} // namespace

int Position::exchange_reply(int target) const {
    const auto victim = type_of(board_[target]);
    if (victim == Piece::None || victim == Piece::King) return 0;

    // Recompute x-rays from the target after each capture.
    Bitboard attackers = knight_masks[target] & pieces(turn_, Piece::Knight);
    attackers |= king_masks[target] & pieces(turn_, Piece::King);
    const int pawn_rank = target / 8 + (turn_ == Color::White ? -1 : 1);
    for (int file : {target % 8 - 1, target % 8 + 1}) {
        if (on_board(file, pawn_rank) &&
            board_[pawn_rank * 8 + file] == code(turn_, Piece::Pawn)) {
            attackers |= bit(pawn_rank * 8 + file);
        }
    }
    for (unsigned direction = 0; direction < 8; ++direction) {
        int file = target % 8 + rays[direction][0];
        int rank = target / 8 + rays[direction][1];
        while (on_board(file, rank)) {
            const int from = rank * 8 + file;
            const auto piece = board_[from];
            if (piece) {
                const auto type = type_of(piece);
                if (color_of(piece) == turn_ &&
                    (type == Piece::Queen || (direction < 4 && type == Piece::Rook) ||
                     (direction >= 4 && type == Piece::Bishop))) {
                    attackers |= bit(from);
                }
                break;
            }
            file += rays[direction][0];
            rank += rays[direction][1];
        }
    }

    // Least valuable legal attacker. Pins and king safety are respected.
    for (Piece type : {Piece::Pawn, Piece::Knight, Piece::Bishop,
                       Piece::Rook, Piece::Queen, Piece::King}) {
        auto candidates = attackers & pieces(turn_, type);
        while (candidates) {
            const int from = first(candidates);
            candidates &= candidates - 1;
            const bool promotion = type == Piece::Pawn &&
                                   (target / 8 == 0 || target / 8 == 7);
            Position child = *this;
            child.apply({from, target, promotion ? Piece::Queen : Piece::None});
            if (child.in_check(turn_)) continue;
            const int gain = exchange_value(victim) +
                (promotion ? exchange_value(Piece::Queen) - exchange_value(Piece::Pawn) : 0);
            return std::max(0, gain - child.exchange_reply(target));
        }
    }
    return 0;
}

int Position::static_exchange(const Move& move) const {
    const auto attacker = type_of(board_[move.from]);
    auto victim = type_of(board_[move.to]);
    if (attacker == Piece::Pawn && move.to == ep_) victim = Piece::Pawn;
    if (victim == Piece::None && move.promotion == Piece::None) return 0;
    int gain = exchange_value(victim);
    if (move.promotion != Piece::None) {
        gain += exchange_value(move.promotion) - exchange_value(Piece::Pawn);
    }
    Position child = *this;
    child.apply(move);
    return gain - child.exchange_reply(move.to);
}

std::vector<Move> Position::legal_moves_reference() const {
    auto moves = pseudo_moves();
    moves.erase(std::remove_if(moves.begin(), moves.end(), [&](const Move& m) {
        Position child = *this;
        child.apply(m);
        return child.in_check(turn_);
    }), moves.end());
    return moves;
}

Bitboard Position::pinned_pieces() const {
    const int king = first(pieces(turn_, Piece::King));
    Bitboard pinned = 0;
    for (int i = 0; i < 8; ++i) {
        int file = king % 8 + rays[i][0];
        int rank = king / 8 + rays[i][1];
        int blocker = -1;
        while (on_board(file, rank)) {
            const int square = rank * 8 + file;
            const auto piece = board_[square];
            if (piece) {
                if (color_of(piece) == turn_ && blocker < 0) {
                    blocker = square;
                } else {
                    const auto type = type_of(piece);
                    if (blocker >= 0 && color_of(piece) != turn_ &&
                        (type == Piece::Queen || (i < 4 && type == Piece::Rook) ||
                         (i >= 4 && type == Piece::Bishop))) {
                        pinned |= bit(blocker);
                    }
                    break;
                }
            }
            file += rays[i][0];
            rank += rays[i][1];
        }
    }
    return pinned;
}

bool Position::legal_candidate(const Move& move, bool checked, Bitboard pinned) const {
    const auto type = type_of(board_[move.from]);
    // Only these moves can expose an otherwise safe king.
    if (!checked && type != Piece::King && !(pinned & bit(move.from)) &&
        !(type == Piece::Pawn && move.to == ep_)) {
        return true;
    }
    Position child = *this;
    child.apply(move);
    return !child.in_check(turn_);
}

std::vector<Move> Position::filtered_moves(bool tactical_only) const {
    std::vector<Move> moves;
    legal_moves_into(moves, tactical_only);
    return moves;
}

void Position::legal_moves_into(std::vector<Move>& moves, bool tactical_only) const {
    pseudo_moves_into(moves, tactical_only);
    const bool checked = in_check(turn_);
    const auto pinned = checked ? Bitboard{0} : pinned_pieces();
    moves.erase(std::remove_if(moves.begin(), moves.end(), [&](const Move& move) {
        return !legal_candidate(move, checked, pinned);
    }), moves.end());
}

std::vector<Move> Position::legal_moves() const {
    return filtered_moves(false);
}

std::vector<Move> Position::legal_tactical_moves() const {
    return filtered_moves(true);
}

bool Position::has_legal_move() const {
    std::vector<Move> scratch;
    return has_legal_move_into(scratch);
}

bool Position::has_legal_move_into(std::vector<Move>& scratch) const {
    const bool checked = in_check(turn_);
    const auto pinned = checked ? Bitboard{0} : pinned_pieces();
    pseudo_moves_into(scratch, false);
    return std::any_of(scratch.begin(), scratch.end(), [&](const Move& move) {
        return legal_candidate(move, checked, pinned);
    });
}

bool Position::play(const Move& move) {
    auto moves = legal_moves();
    if (std::find(moves.begin(), moves.end(), move) == moves.end()) return false;
    apply(move);
    return true;
}

bool Position::play(std::string_view move) {
    if (move.size() != 4 && move.size() != 5) return false;
    Move m{parse_square(move.substr(0, 2)), parse_square(move.substr(2, 2))};
    if (m.from < 0 || m.to < 0) return false;
    if (move.size() == 5) {
        switch (move[4]) {
        case 'q': m.promotion = Piece::Queen; break;
        case 'r': m.promotion = Piece::Rook; break;
        case 'b': m.promotion = Piece::Bishop; break;
        case 'n': m.promotion = Piece::Knight; break;
        default: return false;
        }
    }
    return play(m);
}

Status Position::status() const {
    bool check = in_check(turn_);
    if (legal_moves().empty()) return check ? Status::Checkmate : Status::Stalemate;
    return check ? Status::Check : Status::Playing;
}

std::uint64_t Position::perft(unsigned depth) const {
    if (depth == 0) return 1;
    auto moves = legal_moves();
    if (depth == 1) return moves.size();
    std::uint64_t total = 0;
    for (const auto& move : moves) {
        Position child = *this;
        child.apply(move);
        auto n = child.perft(depth - 1);
        if (n > std::numeric_limits<std::uint64_t>::max() - total) {
            throw std::overflow_error("Perft count overflow");
        }
        total += n;
    }
    return total;
}

} // namespace renzy::chess
