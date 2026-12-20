#include "renzy/search.hpp"
#include "renzy/transposition.hpp"
#include "renzy/move_picker.hpp"
#include "renzy/time_control.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <utility>
#include <random>
#include <stdexcept>

namespace renzy::chess {
namespace {

constexpr std::array<int, 7> material = {
    100, 320, 335, 500, 900, 0, 0
};
constexpr int infinity = 32000;

Piece piece_type(unsigned char code) {
    return code ? static_cast<Piece>((code - 1) % 6) : Piece::None;
}

} // namespace

class Searcher {
public:
    Searcher(SearchLimits limits, std::chrono::steady_clock::time_point started)
        : limits_(limits), table_(std::size_t{limits.hash_mib} * 1024 * 1024, limits.clustered_hash, limits.hash_age),
          evaluator_(limits.positional, limits.pawn_slots, limits.endgame, limits.endgame_weights), started_(started) {
        if (limits_.continuation) {
            counters_.resize(2 * 64 * 64);
            continuations_.resize(2 * 64 * 6 * 64);
        }
    }

    SearchResult run(const Position& position) {
        SearchResult result;
        result.hash_bytes = table_.bytes();
        result.pawn_bytes = evaluator_.pawn_bytes();
        auto moves = position.legal_moves();
        ++nodes_;

        if (moves.empty()) {
            result.score = terminal(position, 0);
            result.nodes = nodes_;
            result.completed = true;
            return result;
        }

        if (!limits_.root_moves.empty()) {
            moves.erase(std::remove_if(moves.begin(), moves.end(),
                [&](const Move& move) {
                    return std::find(limits_.root_moves.begin(),
                        limits_.root_moves.end(), move) == limits_.root_moves.end();
                }), moves.end());
            if (moves.empty()) throw std::invalid_argument("No legal root moves");
        }

        if (limits_.seed) {
            std::mt19937 random(limits_.seed);
            std::shuffle(moves.begin(), moves.end(), random);
        }
        order(position, moves);
        result.best_move = moves.front();
        result.score = evaluator_.score(position);
        result.pv = {moves.front()};
        if (draw_candidate(position, 0)) {
            result.score = 0;
            result.completed = true;
            result.nodes = nodes_;
            result.draw_nodes = 1;
            result.pawn_probes = evaluator_.pawn_probes();
            result.pawn_hits = evaluator_.pawn_hits();
            return result;
        }

        unsigned first_depth = limits_.iterative ? 1 : limits_.depth;
        for (unsigned depth = first_depth; depth <= limits_.depth; ++depth) {
            // Count each iteration's root exactly once.
            if (depth != first_depth && !visit()) break;

            if (cancelled()) break;
            table_.new_generation();
            int low = -infinity;
            int high = infinity;
            if (limits_.aspiration && result.completed_depth >= 2 &&
                std::abs(result.score) < mate_score - 1000) {
                low = result.score - 35;
                high = result.score + 35;
            }
            Move best = moves.front();
            int score = 0;
            for (;;) {
                int alpha = low;
                score = -infinity;
                bool first = true;
                for (const auto& move : moves) {
                    Position child = position;
                    child.apply(move);
                    if (limits_.continuation) path_moves_[1] = move;
                    const int value = search_child(child, depth - 1, alpha,
                                                   high, 1, first);
                    if (stopped_) break;
                    first = false;
                    if (value > score) {
                        score = value;
                        best = move;
                        set_pv(0, move);
                    }
                    alpha = std::max(alpha, value);
                    if (alpha >= high) break;
                }
                if (stopped_ || (score > low && score < high)) break;
                // Failed narrow window: never publish a bound as exact.
                ++aspiration_retries_;
                low = -infinity;
                high = infinity;
                if (!visit()) break;
            }
            if (stopped_) break;

            const bool prior = result.completed_depth != 0;
            const bool same_move = prior && result.best_move == best;
            const bool volatile_score = prior && std::abs(score - result.score) >= 80;
            stable_iterations_ = same_move && !volatile_score ? stable_iterations_ + 1 : 0;
            result.best_move = best;
            result.score = score;
            result.completed_depth = depth;
            result.pv = pv_[0];
            update_stats(result);
            if (limits_.on_iteration) limits_.on_iteration(result);

            // Search the previous iteration's principal move first.
            auto chosen = std::find(moves.begin(), moves.end(), best);
            std::rotate(moves.begin(), chosen, chosen + 1);
            if (depth < limits_.depth && limits_.soft_time_limit.count() > 0) {
                const TimeBudget budget{limits_.soft_time_limit, limits_.time_limit};
                const auto soft = adjusted_soft(budget, stable_iterations_, volatile_score);
                if (std::chrono::steady_clock::now() - started_ >= soft) {
                    soft_stopped_ = true;
                    break;
                }
            }
        }
        update_stats(result);
        return result;
    }

private:
    void update_stats(SearchResult& result) const {
        result.nodes = nodes_;
        result.quiescence_nodes = qnodes_;
        result.hash_hits = hits_;
        result.hash_cutoffs = cutoffs_;
        result.quiet_cutoffs = quiet_cutoffs_;
        result.killer_cutoffs = killer_cutoffs_;
        result.pvs_researches = pvs_researches_;
        result.completed = result.completed_depth == limits_.depth;
        result.reductions = reductions_;
        result.reduction_researches = reduction_researches_;
        result.check_extensions = check_extensions_;
        result.aspiration_retries = aspiration_retries_;
        result.null_probes = null_probes_;
        result.null_cutoffs = null_cutoffs_;
        result.draw_nodes = draw_nodes_;
        result.deep_reductions = deep_reductions_;
        result.futility_skips = futility_skips_;
        result.pawn_probes = evaluator_.pawn_probes();
        result.pawn_hits = evaluator_.pawn_hits();
        result.kpk_draw_cutoffs = kpk_draw_cutoffs_;
        result.counter_cutoffs = counter_cutoffs_;
        result.continuation_updates = continuation_updates_;
        result.singular_probes = singular_probes_;
        result.singular_extensions = singular_extensions_;
        result.late_prunes = late_prunes_;
        result.q_prunes = q_prunes_;
        result.picker_nodes = picker_nodes_;
        result.picker_moves = picker_moves_;
        result.picker_rated = picker_rated_;
        result.hash_rejections = table_.rejections();
        result.stable_iterations = stable_iterations_;
        result.soft_stopped = soft_stopped_;
    }

    SearchLimits limits_;
    std::array<std::vector<Move>, 32> move_scratch_{};
    std::array<MovePicker, 32> pickers_{};
    std::uint64_t picker_nodes_ = 0;
    std::uint64_t picker_moves_ = 0;
    std::uint64_t picker_rated_ = 0;
    unsigned stable_iterations_ = 0;
    bool soft_stopped_ = false;

    void prepare_picker(const Position& position, const std::vector<Move>& moves,
                        const std::optional<Move>& hint, unsigned ply, bool main) {
        ++picker_nodes_;
        pickers_[ply].reset(moves, hint, [&](const Move& move) {
            ++picker_rated_;
            return main && limits_.optimized && !tactical(position, move)
                ? quiet_priority(position, move, ply) : priority(position, move);
        });
    }

    std::size_t pick(unsigned ply, std::size_t ordinal, bool fast) {
        if (!fast) return ordinal;
        ++picker_moves_;
        return pickers_[ply].next();
    }
    TranspositionTable table_;
    Evaluator evaluator_;
    std::uint64_t hits_ = 0;
    std::uint64_t cutoffs_ = 0;
    std::uint64_t nodes_ = 0;
    std::uint64_t qnodes_ = 0;
    bool stopped_ = false;
    std::chrono::steady_clock::time_point started_{};
    std::uint64_t reductions_ = 0;
    std::uint64_t reduction_researches_ = 0;
    std::uint64_t check_extensions_ = 0;
    std::uint64_t aspiration_retries_ = 0;
    std::uint64_t null_probes_ = 0;
    std::uint64_t null_cutoffs_ = 0;
    std::uint64_t draw_nodes_ = 0;
    std::uint64_t deep_reductions_ = 0;
    std::uint64_t futility_skips_ = 0;
    std::uint64_t kpk_draw_cutoffs_ = 0;
    std::uint64_t counter_cutoffs_ = 0;
    std::uint64_t continuation_updates_ = 0;
    std::uint64_t singular_probes_ = 0;
    std::uint64_t singular_extensions_ = 0;
    std::uint64_t late_prunes_ = 0;
    std::uint64_t q_prunes_ = 0;
    bool verifying_ = false;
    bool extended_ = false;
    bool null_active_ = false;
    std::array<std::optional<Move>, 32> path_moves_{};
    std::vector<std::optional<Move>> counters_;
    std::vector<std::int16_t> continuations_;
    std::array<std::uint64_t, 32> path_keys_{};
    std::array<std::uint64_t, 32> path_context_{};

    static std::uint64_t mix(std::uint64_t value) {
        value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
        value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
        return value ^ (value >> 31);
    }

    // Additive multiset digest of reversible history (multiplicity matters).
    // Include halfmove clock separately when comparing cached bounds.
    bool draw_candidate(const Position& position, unsigned ply) {
        if (!limits_.draw_rules || null_active_) return false;
        const auto key = position.repetition_key();
        path_keys_[ply] = key;
        const auto halfmoves = position.halfmove_clock();
        if (ply == 0) {
            path_context_[0] = 0;
            const auto count = std::min<std::size_t>(halfmoves, limits_.prior_keys.size());
            for (std::size_t i = 0; i < count; ++i) {
                path_context_[0] += mix(limits_.prior_keys[limits_.prior_keys.size() - 1 - i]);
            }
        } else {
            path_context_[ply] = halfmoves == 0 ? 0
                : path_context_[ply - 1] + mix(path_keys_[ply - 1]);
        }
        if (halfmoves >= 100 || position.insufficient_material()) return true;
        unsigned matches = 1;
        unsigned remaining = halfmoves;
        for (unsigned i = ply; i > 0 && remaining > 0; --i, --remaining) {
            if (path_keys_[i - 1] == key && ++matches == 3) return true;
        }
        for (auto it = limits_.prior_keys.rbegin();
             remaining > 0 && it != limits_.prior_keys.rend(); ++it, --remaining) {
            if (*it == key && ++matches == 3) return true;
        }
        return false;
    }

    std::uint64_t context(const Position& position, unsigned ply) const {
        if (!limits_.draw_rules) return 0;
        return mix(path_context_[ply] ^ mix(position.halfmove_clock()));
    }

    std::optional<int> draw_score(const Position& position, unsigned ply) {
        if (!draw_candidate(position, ply)) return std::nullopt;
        // Checkmate takes precedence over the move-count draw.
        if (!position.has_legal_move()) return terminal(position, ply);
        ++draw_nodes_;
        return 0;
    }

    static bool null_material(const Position& position) {
        const auto side = position.turn();
        auto heavy = position.pieces(side, Piece::Rook) |
                     position.pieces(side, Piece::Queen);
        const auto nonpawn = heavy | position.pieces(side, Piece::Bishop) |
                             position.pieces(side, Piece::Knight);
        return heavy && (nonpawn & (nonpawn - 1)) &&
               position.pieces(side, Piece::Pawn);
    }
    std::array<std::vector<Move>, 32> pv_{};

    void set_pv(unsigned ply, const Move& move) {
        auto& line = pv_[ply];
        line.assign(1, move);
        const auto& child = pv_[ply + 1];
        line.insert(line.end(), child.begin(), child.end());
    }

    bool cancelled() {
        if ((limits_.stop && limits_.stop->load(std::memory_order_relaxed)) ||
            (limits_.time_limit.count() > 0 &&
             std::chrono::steady_clock::now() - started_ >= limits_.time_limit)) {
            stopped_ = true;
        }
        return stopped_;
    }
    std::uint64_t quiet_cutoffs_ = 0;
    std::uint64_t killer_cutoffs_ = 0;
    std::uint64_t pvs_researches_ = 0;

    // Main search depth is at most 12; ample room for each ply.
    std::array<std::array<std::optional<Move>, 2>, 32> killers_{};
    std::array<std::array<std::array<int, 64>, 64>, 2> history_{};
    static constexpr int history_limit = 8192;

    static int terminal(const Position& position, unsigned ply) {
        return position.in_check(position.turn())
            ? -mate_score + static_cast<int>(ply) : 0;
    }

    int priority(const Position& position, const Move& move) const {
        auto attacker = piece_type(position.board_[move.from]);
        auto victim = piece_type(position.board_[move.to]);

        if (attacker == Piece::Pawn && move.to == position.ep_) {
            victim = Piece::Pawn;
        }
        int score = 0;
        if (victim != Piece::None) {
            score += 10000 + 16 * material[static_cast<unsigned>(victim)]
                           - material[static_cast<unsigned>(attacker)];
        }
        if (move.promotion != Piece::None) {
            score += 20000 + material[static_cast<unsigned>(move.promotion)];
        }
        if (limits_.see_ordering && tactical(position, move)) {
            const int see = position.static_exchange(move);
            if (see < 0) return -10000 + see;
        }
        return score;
    }

    void order(const Position& position, std::vector<Move>& moves) const {
        if (limits_.see_ordering) {
            std::vector<std::pair<Move, int>> rated;
            rated.reserve(moves.size());
            for (const auto& move : moves) rated.emplace_back(move, priority(position, move));
            std::stable_sort(rated.begin(), rated.end(),
                [](const auto& a, const auto& b) { return a.second > b.second; });
            for (std::size_t i = 0; i < moves.size(); ++i) moves[i] = rated[i].first;
            return;
        }
        std::stable_sort(moves.begin(), moves.end(),
            [&](const Move& a, const Move& b) {
                return priority(position, a) > priority(position, b);
            });
    }

    bool is_killer(const Move& move, unsigned ply) const {
        return killers_[ply][0] == move || killers_[ply][1] == move;
    }

    bool has_previous(unsigned ply) const {
        return limits_.continuation && !null_active_ && ply > 0 &&
               path_moves_[ply].has_value();
    }

    std::size_t counter_index(const Position& position, unsigned ply) const {
        const auto& previous = *path_moves_[ply];
        return (static_cast<unsigned>(position.turn()) * 64 + previous.from) * 64 +
               previous.to;
    }

    std::size_t continuation_index(const Position& position, const Move& move,
                                   unsigned ply) const {
        const auto previous = path_moves_[ply]->to;
        const auto piece = static_cast<unsigned>(piece_type(position.board_[move.from]));
        return ((static_cast<unsigned>(position.turn()) * 64 + previous) * 6 +
                piece) * 64 + move.to;
    }

    bool is_counter(const Position& position, const Move& move, unsigned ply) const {
        return has_previous(ply) && counters_[counter_index(position, ply)] == move;
    }

    int quiet_priority(const Position& position, const Move& move,
                       unsigned ply) const {
        if (killers_[ply][0] == move) return 9000;
        if (killers_[ply][1] == move) return 8500;
        if (is_counter(position, move, ply)) return 8300;
        int score = history_[static_cast<unsigned>(position.turn())][move.from][move.to];
        if (has_previous(ply)) {
            score += continuations_[continuation_index(position, move, ply)];
            score = std::clamp(score, -8192, 8192);
        }
        return score;
    }

    void order_main(const Position& position, std::vector<Move>& moves,
                    unsigned ply) const {
        if (!limits_.optimized) {
            order(position, moves);
            return;
        }
        // Compute each priority once before stable sorting.
        struct Rated {
            Move move;
            int score;
        };
        std::vector<Rated> rated;
        rated.reserve(moves.size());
        for (const auto& move : moves) {
            int score = tactical(position, move)
                ? priority(position, move) : quiet_priority(position, move, ply);
            rated.push_back({move, score});
        }
        std::stable_sort(rated.begin(), rated.end(),
            [](const Rated& a, const Rated& b) { return a.score > b.score; });
        for (std::size_t i = 0; i < moves.size(); ++i) {
            moves[i] = rated[i].move;
        }
    }

    void record_cutoff(const Position& position, const Move& move,
                       unsigned depth, unsigned ply,
                       const std::vector<Move>& moves,
                       const std::array<std::uint16_t, 256>& failed_quiets,
                       unsigned failed_count) {
        if (!limits_.optimized || verifying_ || tactical(position, move)) return;
        ++quiet_cutoffs_;
        if (is_killer(move, ply)) ++killer_cutoffs_;
        if (!(killers_[ply][0] == move)) {
            killers_[ply][1] = killers_[ply][0];
            killers_[ply][0] = move;
        }
        auto& score = history_[static_cast<unsigned>(position.turn())]
                              [move.from][move.to];
        // Bounded gravity update prevents saturation and overflow.
        int bonus = 32 * static_cast<int>(depth * depth);
        score += bonus - score * bonus / history_limit;
        score = std::min(score, history_limit);
        if (has_previous(ply)) {
            if (is_counter(position, move, ply)) ++counter_cutoffs_;
            counters_[counter_index(position, ply)] = move;
            const int gain = std::min(2048, 24 * static_cast<int>(depth * depth));
            const auto update = [&](const Move& candidate, int delta) {
                auto& value = continuations_[continuation_index(position, candidate, ply)];
                value = static_cast<std::int16_t>(value + delta -
                    value * std::abs(delta) / 4096);
                ++continuation_updates_;
            };
            update(move, gain);
            for (unsigned i = 0; i < failed_count; ++i)
                update(moves[failed_quiets[i]], -gain / 2);
        }
    }

    int search_child(const Position& child, unsigned depth,
                     int alpha, int beta, unsigned ply, bool first) {
        if (!limits_.optimized || first || beta - alpha <= 1) {
            return -negamax(child, depth, -beta, -alpha, ply);
        }
        // Principal variation search: verify improvements with a full window.
        int score = -negamax(child, depth, -alpha - 1, -alpha, ply);
        if (!stopped_ && score > alpha && score < beta) {
            ++pvs_researches_;
            score = -negamax(child, depth, -beta, -alpha, ply);
        }
        return score;
    }

    std::optional<int> probe(const Position& position, unsigned depth,
                             bool quiet, unsigned ply, int alpha, int beta,
                             std::optional<Move>& hint) {
        if (null_active_ || verifying_) return std::nullopt;
        const auto* entry = table_.find(position.key(), context(position, ply));
        if (!entry) return std::nullopt;
        ++hits_;
        hint = entry->move;

        // Equal horizon only: preserve exact fixed-depth semantics.
        if (entry->quiet != quiet || entry->depth != depth ||
            entry->context != context(position, ply)) {
            return std::nullopt;
        }
        int score = decode_score(entry->score, ply);
        if (entry->bound == Bound::Exact ||
            (entry->bound == Bound::Lower && score >= beta) ||
            (entry->bound == Bound::Upper && score <= alpha)) {
            ++cutoffs_;
            return score;
        }
        return std::nullopt;
    }

    void remember(const Position& position, unsigned depth, bool quiet,
                  unsigned ply, int score, int alpha, int beta,
                  std::optional<Move> move = std::nullopt) {
        if (stopped_ || null_active_ || verifying_) return;
        Bound bound = score <= alpha ? Bound::Upper
                    : score >= beta ? Bound::Lower : Bound::Exact;
        table_.store({position.key(), encode_score(score, ply), depth,
                      bound, quiet, true, move, context(position, ply)});
    }

    static void prioritize(std::vector<Move>& moves,
                           const std::optional<Move>& hint) {
        if (!hint) return;
        const auto found = std::find(moves.begin(), moves.end(), *hint);
        if (found != moves.end()) {
            std::rotate(moves.begin(), found, found + 1);
        }
    }

    bool visit(bool quiet = false) {
        if (cancelled() || nodes_ >= limits_.nodes) {
            stopped_ = true;
            return false;
        }
        ++nodes_;
        if (quiet) ++qnodes_;
        return true;
    }

    static bool tactical(const Position& position, const Move& move) {
        return move.promotion != Piece::None || position.board_[move.to] ||
               (piece_type(position.board_[move.from]) == Piece::Pawn &&
                move.to == position.ep_);
    }

    int quiescence(const Position& position, int remaining,
                   int alpha, int beta, unsigned ply) {
        pv_[ply].clear();
        if (!visit(true)) return 0;
        if (auto drawn = draw_score(position, ply)) return *drawn;
        if (limits_.positional && limits_.endgame && !null_active_) {
            const auto kpk = probe_kpk(position);
            if (kpk.applicable && !kpk.pawn_wins) {
                ++kpk_draw_cutoffs_;
                return 0;
            }
        }
        const int original_alpha = alpha;
        std::optional<Move> hint;
        const unsigned horizon = static_cast<unsigned>(remaining + 2);
        if (auto score = probe(position, horizon, true, ply,
                               alpha, beta, hint)) return *score;

        const bool checked = position.in_check(position.turn());
        const bool extend = limits_.advanced && checked && remaining <= 0 &&
                            remaining > -2;
        std::vector<Move> local_moves;
        auto& moves = limits_.fast_picker ? move_scratch_[ply] : local_moves;
        if (checked) {
            if (limits_.fast_picker) position.legal_moves_into(moves, false);
            else moves = position.legal_moves();
        }
        const bool has_move = checked ? !moves.empty()
            : limits_.fast_picker ? position.has_legal_move_into(moves)
                                  : position.has_legal_move();
        if (extend && has_move) ++check_extensions_;
        if (!has_move || (remaining <= 0 && !extend)) {
            const int score = !has_move ? terminal(position, ply) : evaluator_.score(position);
            remember(position, horizon, true, ply, score, alpha, beta);
            return score;
        }

        int best = -infinity;
        std::optional<Move> best_move;
        if (!checked) {
            best = evaluator_.score(position);
            if (best >= beta) {
                remember(position, horizon, true, ply, best, alpha, beta);
                return best;
            }
            alpha = std::max(alpha, best);
            if (limits_.fast_picker) position.legal_moves_into(moves, true);
            else moves = position.legal_tactical_moves();
        }

        if (limits_.fast_picker) prepare_picker(position, moves, hint, ply, false);
        else {
            order(position, moves);
            prioritize(moves, hint);
        }
        const bool prune = limits_.q_prune && !verifying_ && !null_active_ &&
            !checked && beta - alpha == 1 && alpha >= 0 &&
            alpha < mate_score - 1000 && position.halfmove_clock() < 90 &&
            position.base_evaluation().phase > 2;
        for (std::size_t ordinal = 0; ordinal < moves.size(); ++ordinal) {
            const auto& move = moves[pick(ply, ordinal, limits_.fast_picker)];
            Position child = position;
            child.apply(move);
            if (prune && move.promotion == Piece::None && !(hint == move) &&
                best + 200 < alpha && !child.in_check(child.turn()) &&
                position.static_exchange(move) < -150) {
                ++q_prunes_;
                continue;
            }
            if (limits_.continuation) path_moves_[ply + 1] = move;
            int score = -quiescence(child, remaining - 1, -beta, -alpha,
                                    ply + 1);
            if (stopped_) return 0;
            if (score > best) {
                best = score;
                best_move = move;
                set_pv(ply, move);
            }
            alpha = std::max(alpha, score);
            if (alpha >= beta) break;
        }
        remember(position, horizon, true, ply, best, original_alpha,
                 beta, best_move);
        return best;
    }

    std::optional<Move> singular_move(const Position& position,
                                      const std::vector<Move>& moves,
                                      unsigned depth, int alpha, int beta,
                                      unsigned ply) {
        if (!limits_.singular || !limits_.optimized || verifying_ || extended_ ||
            null_active_ || depth < 6 || beta - alpha != 1 ||
            position.halfmove_clock() >= 90 || position.in_check(position.turn()) ||
            std::abs(beta) >= mate_score - 1000 || moves.size() < 2) {
            return std::nullopt;
        }
        const auto* entry = table_.find(position.key(), context(position, ply));
        if (!entry || entry->quiet || entry->context != context(position, ply) ||
            entry->depth + 2 < depth || entry->bound == Bound::Upper ||
            !entry->move) return std::nullopt;
        const Move candidate = *entry->move;
        if (std::find(moves.begin(), moves.end(), candidate) == moves.end())
            return std::nullopt;
        const int stored = decode_score(entry->score, ply);
        if (std::abs(stored) >= mate_score - 1000) return std::nullopt;
        const int threshold = stored - 32 - static_cast<int>(depth) * 4;
        ++singular_probes_;
        verifying_ = true;
        bool unique = true;
        for (const auto& alternative : moves) {
            if (alternative == candidate) continue;
            Position child = position;
            child.apply(alternative);
            if (limits_.continuation) path_moves_[ply + 1] = alternative;
            const int score = -negamax(child, (depth - 1) / 2,
                                       -threshold, 1 - threshold, ply + 1);
            if (stopped_ || score >= threshold) {
                unique = false;
                break;
            }
        }
        verifying_ = false;
        if (!unique) return std::nullopt;
        ++singular_extensions_;
        return candidate;
    }

    int negamax(const Position& position, unsigned depth,
                int alpha, int beta, unsigned ply) {
        pv_[ply].clear();
        if (depth == 0 && limits_.quiescence_depth != 0) {
            return quiescence(position, limits_.quiescence_depth,
                              alpha, beta, ply);
        }
        if (!visit()) return 0;
        if (auto drawn = draw_score(position, ply)) return *drawn;
        if (limits_.positional && limits_.endgame && !null_active_) {
            const auto kpk = probe_kpk(position);
            if (kpk.applicable && !kpk.pawn_wins) {
                ++kpk_draw_cutoffs_;
                return 0;
            }
        }

        const int original_alpha = alpha;
        std::optional<Move> hint;
        if (auto score = probe(position, depth, false, ply,
                               alpha, beta, hint)) return *score;

        std::vector<Move> local_moves;
        auto& moves = limits_.fast_picker ? move_scratch_[ply] : local_moves;
        if (limits_.fast_picker) position.legal_moves_into(moves, false);
        else moves = position.legal_moves();
        if (moves.empty() || depth == 0) {
            int score = moves.empty() ? terminal(position, ply)
                                      : evaluator_.score(position);
            remember(position, depth, false, ply, score, alpha, beta);
            return score;
        }

        // Speculative null search never enters the real game's draw history
        // or transposition table. Conservative material and clock guards
        // avoid common endgame zugzwang and 50-move traps.
        if (limits_.null_move && !verifying_ && !null_active_ && depth >= 4 &&
            beta - alpha == 1 && std::abs(beta) < mate_score - 1000 &&
            position.halfmove_clock() < 90 && null_material(position) &&
            !position.in_check(position.turn()) && evaluator_.score(position) >= beta + 100) {
            ++null_probes_;
            Position passed = position;
            passed.key_ ^= passed.state_key();
            passed.ep_ = -1;
            passed.turn_ = passed.turn_ == Color::White ? Color::Black : Color::White;
            passed.key_ ^= passed.state_key();
            path_moves_[ply + 1].reset();
            null_active_ = true;
            const int score = -negamax(passed, depth - 3, -beta, -alpha, ply + 1);
            null_active_ = false;
            if (stopped_) return 0;
            if (score >= beta) {
                ++null_cutoffs_;
                pv_[ply].clear();
                return beta;
            }
        }

        // The experimental singular verifier retains the old sorted list.
        const bool fast = limits_.fast_picker && !limits_.singular;
        if (fast) prepare_picker(position, moves, hint, ply, true);
        else {
            order_main(position, moves, ply);
            prioritize(moves, hint);
        }
        int best = -infinity;
        std::optional<Move> best_move;
        const bool checked = (limits_.advanced || limits_.futility || limits_.late_prune) &&
                             position.in_check(position.turn());
        // Very shallow fail-low only. Do not prune potential draws at
        // negative alpha, pawn advances, castling, checks or evasions.
        const bool futility = limits_.futility && !verifying_ && !null_active_ && depth == 1 &&
            !checked && beta - alpha == 1 && alpha >= 0 &&
            alpha < mate_score - 1000 && position.halfmove_clock() < 90 &&
            evaluator_.score(position) + 250 <= alpha;
        const bool late_prune = limits_.late_prune && limits_.optimized &&
            !verifying_ && !null_active_ && !checked && depth <= 2 &&
            limits_.quiescence_depth > 0 && beta - alpha == 1 && alpha >= 0 &&
            alpha < mate_score - 1000 && position.halfmove_clock() < 90 &&
            position.base_evaluation().phase > 2 &&
            evaluator_.score(position) + 180 * static_cast<int>(depth) <= alpha;
        // Quiet king/queen moves may be the only forced mating route.
        const bool bare_king = limits_.mate_safety &&
            (position.occupied(Color::White) == position.pieces(Color::White, Piece::King) ||
             position.occupied(Color::Black) == position.pieces(Color::Black, Piece::King));
        const auto singular = singular_move(position, moves, depth, alpha, beta, ply);
        if (stopped_) return 0;
        unsigned searched = 0;
        // Store indices of searched quiet moves; no per-node heap allocation.
        std::array<std::uint16_t, 256> failed_quiets;
        unsigned failed_count = 0;
        for (std::size_t ordinal = 0; ordinal < moves.size(); ++ordinal) {
            const auto index = pick(ply, ordinal, fast);
            const auto& move = moves[index];
            Position child = position;
            child.apply(move);
            const bool quiet = !tactical(position, move);
            const auto attacker = piece_type(position.board_[move.from]);
            if (futility && searched > 0 && quiet && attacker != Piece::Pawn &&
                attacker != Piece::King && !is_killer(move, ply) && !(hint == move) &&
                !child.in_check(child.turn())) {
                ++futility_skips_;
                continue;
            }
            if (late_prune && searched >= 5 + 3 * depth && quiet &&
                attacker != Piece::Pawn && attacker != Piece::King &&
                !(hint == move) && !is_killer(move, ply) &&
                !is_counter(position, move, ply) &&
                quiet_priority(position, move, ply) <= 256 &&
                !child.in_check(child.turn())) {
                ++late_prunes_;
                continue;
            }
            if (limits_.continuation) path_moves_[ply + 1] = move;
            // Only reduce late quiet moves at non-PV nodes. Never reduce
            // checks, evasions, promotions, captures, or killer moves.
            const bool reduce = limits_.advanced && limits_.optimized && !verifying_ &&
                !(singular == move) && (!limits_.continuation || !is_counter(position, move, ply)) &&
                (!limits_.mate_safety || (!bare_king &&
                    std::abs(alpha) < mate_score - 1000 &&
                    std::abs(beta) < mate_score - 1000)) &&
                beta - alpha == 1 && depth >= 3 && searched >= 4 &&
                !checked && quiet &&
                !is_killer(move, ply) && !child.in_check(child.turn());
            int score;
            if (singular == move) {
                extended_ = true;
                score = search_child(child, depth, alpha, beta, ply + 1,
                                     searched == 0);
                extended_ = false;
            } else if (reduce) {
                ++reductions_;
                const int history = history_[static_cast<unsigned>(position.turn())]
                                            [move.from][move.to];
                const unsigned reduction = limits_.adaptive_lmr && depth >= 6 &&
                    searched >= 8 && history < 1024 ? 2 : 1;
                if (reduction == 2) ++deep_reductions_;
                score = -negamax(child, depth - 1 - reduction, -beta, -alpha, ply + 1);
                if (!stopped_ && score > alpha) {
                    ++reduction_researches_;
                    score = search_child(child, depth - 1, alpha, beta,
                                         ply + 1, false);
                }
            } else {
                score = search_child(child, depth - 1, alpha, beta, ply + 1,
                                     searched == 0);
            }
            ++searched;
            if (stopped_) return 0;

            if (score > best) {
                best = score;
                best_move = move;
                set_pv(ply, move);
            }
            alpha = std::max(alpha, score);
            if (alpha >= beta) {
                record_cutoff(position, move, depth, ply, moves, failed_quiets, failed_count);
                break;
            }
            if (limits_.continuation && quiet && failed_count < failed_quiets.size())
                failed_quiets[failed_count++] = static_cast<std::uint16_t>(index);
        }
        remember(position, depth, false, ply, best, original_alpha,
                 beta, best_move);
        return best;
    }

};

SearchResult search(const Position& position, SearchLimits limits) {
    if (limits.depth == 0 || limits.depth > 12 || limits.nodes == 0 ||
        limits.quiescence_depth > 12 || limits.hash_mib > 64 || limits.pawn_slots > 16384 ||
        limits.soft_time_limit.count() < 0 || limits.time_limit.count() < 0 ||
        (limits.soft_time_limit.count() > 0 && limits.soft_time_limit > limits.time_limit)) {
        throw std::invalid_argument(
            "Depth 1..12, q-depth 0..12, positive nodes, hash 0..64 MiB, pawn slots 0..16384, valid soft/hard time limits");
    }
    return Searcher(limits, std::chrono::steady_clock::now()).run(position);
}

} // namespace renzy::chess
