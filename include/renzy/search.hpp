#ifndef RENZY_SEARCH_HPP
#define RENZY_SEARCH_HPP

#include "renzy/evaluation.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>

namespace renzy::chess {

constexpr int mate_score = 30000;

struct SearchResult;

struct SearchLimits {
    unsigned depth = 3;
    std::uint64_t nodes = 1000000;
    // Zero preserves deterministic natural move order.
    std::uint32_t seed = 0;
    unsigned quiescence_depth = 6;
    bool iterative = true;
    unsigned hash_mib = 4;
    bool optimized = true;
    // Opt in to selective search. False preserves Build 006 semantics.
    bool advanced = false;
    std::chrono::milliseconds time_limit{0};
    const std::atomic<bool>* stop = nullptr;
    std::vector<Move> root_moves{};
    std::function<void(const SearchResult&)> on_iteration{};
    bool draw_rules = false;
    bool see_ordering = false;
    bool aspiration = false;
    bool null_move = false;
    // Repetition identities BEFORE the root, chronological order.
    std::vector<std::uint64_t> prior_keys{};
    bool clustered_hash = false;
    bool adaptive_lmr = false;
    // Experimental, intentionally disabled by default.
    bool futility = false;
    bool positional = false;
    unsigned pawn_slots = 4096;
    bool endgame = false;
    EndgameWeights endgame_weights{};
    bool continuation = false;
    bool singular = false;
    bool late_prune = false;
    bool q_prune = false;
    bool mate_safety = false;
    bool fast_picker = false;
    bool hash_age = false;
    // Soft limit is checked only between fully completed iterations.
    // Zero disables soft time control; time_limit remains the hard limit.
    std::chrono::milliseconds soft_time_limit{0};

};

struct SearchResult {
    std::optional<Move> best_move;
    int score = 0;
    std::uint64_t nodes = 0;
    bool completed = false;
    unsigned completed_depth = 0;
    std::uint64_t quiescence_nodes = 0;
    std::uint64_t hash_hits = 0;
    std::uint64_t hash_cutoffs = 0;
    std::size_t hash_bytes = 0;
    std::uint64_t quiet_cutoffs = 0;
    std::uint64_t killer_cutoffs = 0;
    std::uint64_t pvs_researches = 0;
    std::uint64_t reductions = 0;
    std::uint64_t reduction_researches = 0;
    std::uint64_t check_extensions = 0;
    std::uint64_t aspiration_retries = 0;
    std::uint64_t null_probes = 0;
    std::uint64_t null_cutoffs = 0;
    std::uint64_t draw_nodes = 0;
    std::uint64_t deep_reductions = 0;
    std::uint64_t futility_skips = 0;
    std::uint64_t pawn_probes = 0;
    std::uint64_t pawn_hits = 0;
    std::size_t pawn_bytes = 0;
    std::uint64_t kpk_draw_cutoffs = 0;
    std::uint64_t counter_cutoffs = 0;
    std::uint64_t continuation_updates = 0;
    std::uint64_t singular_probes = 0;
    std::uint64_t singular_extensions = 0;
    std::uint64_t late_prunes = 0;
    std::uint64_t q_prunes = 0;
    std::uint64_t picker_nodes = 0;
    std::uint64_t picker_moves = 0;
    std::uint64_t picker_rated = 0;
    std::uint64_t hash_rejections = 0;
    unsigned stable_iterations = 0;
    bool soft_stopped = false;
    std::vector<Move> pv;
};

// If interrupted, retain the last fully searched depth. When none finished,
// the move is a legal fallback and the score is the static root evaluation.
// A terminal position is completed with no best move and depth zero.
SearchResult search(const Position& position, SearchLimits limits = {});

} // namespace renzy::chess

#endif
