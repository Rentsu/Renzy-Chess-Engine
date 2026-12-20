#ifndef RENZY_TRANSPOSITION_HPP
#define RENZY_TRANSPOSITION_HPP

#include "renzy/search.hpp"

#include <vector>

namespace renzy::chess {

enum class Bound { Exact, Lower, Upper };

struct HashEntry {
    std::uint64_t key = 0;
    int score = 0;
    unsigned depth = 0;
    Bound bound = Bound::Exact;
    bool quiet = false;
    bool valid = false;
    std::optional<Move> move;
    std::uint64_t context = 0;
};

// Normalize mate scores to the cached position, not the search root.
inline int encode_score(int score, unsigned ply) {
    if (score > mate_score - 1000) return score + static_cast<int>(ply);
    if (score < -mate_score + 1000) return score - static_cast<int>(ply);
    return score;
}

inline int decode_score(int score, unsigned ply) {
    if (score > mate_score - 1000) return score - static_cast<int>(ply);
    if (score < -mate_score + 1000) return score + static_cast<int>(ply);
    return score;
}

class TranspositionTable {
public:
    explicit TranspositionTable(std::size_t bytes, bool clustered = false) {
        std::size_t capacity = bytes / sizeof(HashEntry);
        if (!capacity) return;
        std::size_t slots = 1;
        while (slots <= capacity / 2) slots *= 2;
        entries_.resize(slots);
        clustered_ = clustered && slots >= 2;
    }

    std::size_t bytes() const {
        return entries_.size() * sizeof(HashEntry);
    }

    const HashEntry* find(std::uint64_t key, std::uint64_t context = 0) const {
        if (entries_.empty()) return nullptr;
        const std::size_t first = bucket(key);
        const HashEntry* hint = nullptr;
        for (std::size_t i = first; i < first + ways(); ++i) {
            const auto& entry = entries_[i];
            if (!entry.valid || entry.key != key) continue;
            if (entry.context == context) return &entry;
            if (!hint || quality(entry) > quality(*hint)) hint = &entry;
        }
        return hint; // Different history: move hint only, never a score.
    }

    void store(HashEntry entry) {
        if (entries_.empty()) return;
        const std::size_t first = bucket(entry.key);
        auto* victim = &entries_[first];
        for (std::size_t i = first; i < first + ways(); ++i) {
            auto& slot = entries_[i];
            if (slot.valid && slot.key == entry.key && slot.context == entry.context) {
                if (!slot.quiet && entry.quiet) return;
                if (slot.quiet == entry.quiet && slot.depth > entry.depth) return;
                if (slot.quiet == entry.quiet && slot.depth == entry.depth &&
                    slot.bound == Bound::Exact && entry.bound != Bound::Exact) return;
                victim = &slot;
                break;
            }
            if (quality(slot) < quality(*victim)) victim = &slot;
        }
        entry.valid = true;
        *victim = entry;
    }

private:
    std::vector<HashEntry> entries_;
    bool clustered_ = false;

    std::size_t ways() const { return clustered_ ? 2 : 1; }
    std::size_t bucket(std::uint64_t key) const {
        const auto count = entries_.size() / ways();
        return (key & (count - 1)) * ways();
    }
    static int quality(const HashEntry& entry) {
        if (!entry.valid) return -1;
        return static_cast<int>(entry.depth) * 4 +
               (entry.quiet ? 0 : 8) + (entry.bound == Bound::Exact ? 2 : 0);
    }
};

} // namespace renzy::chess

#endif
