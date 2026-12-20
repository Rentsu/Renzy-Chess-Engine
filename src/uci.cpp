#include "renzy/uci.hpp"
#include "renzy/search.hpp"
#include "renzy/time_control.hpp"

#include <algorithm>
#include <charconv>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace renzy::chess {
namespace {

using Clock = std::chrono::steady_clock;

std::uint64_t number(const std::string& token) {
    std::uint64_t value = 0;
    const auto end = token.data() + token.size();
    const auto parsed = std::from_chars(token.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end) {
        throw std::invalid_argument("Invalid numeric parameter");
    }
    return value;
}

std::string next(std::istringstream& stream) {
    std::string token;
    if (!(stream >> token)) throw std::invalid_argument("Missing parameter");
    return token;
}

class Uci {
public:
    explicit Uci(std::ostream& output) : output_(output) {}
    ~Uci() { stop(); }

    bool command(const std::string& line) {
        std::istringstream stream(line);
        std::string command;
        stream >> command;
        if (command == "uci") {
            send("id name Renzy Chess Engine 0.13.0\nid author Renzy\n"
                 "option name Hash type spin default 4 min 0 max 64\n"
                 "option name Advanced type check default true\n"
                 "option name Modern type check default true\n"
                 "option name Speed type check default true\n"
                 "option name Futility type check default false\n"
                 "option name Positional type check default true\n"
                 "option name PawnSlots type spin default 4096 min 0 max 16384\n"
                 "option name Endgame type check default true\n"
                 "option name Continuation type check default true\n"
                 "option name Singular type check default false\n"
                 "option name LatePrune type check default false\n"
                 "option name QPrune type check default false\n"
                 "option name MateSafety type check default true\n"
                 "option name FastPicker type check default true\n"
                 "option name HashAge type check default false\n"
                 "option name AdaptiveTime type check default true\n"
                 "option name MoveOverhead type spin default 20 min 0 max 1000\nuciok");
        } else if (command == "isready") {
            send("readyok");
        } else if (command == "quit") {
            stop();
            return false;
        } else if (command == "stop") {
            stop();
        } else if (command == "ucinewgame") {
            stop();
            position_ = Position::start();
            prior_keys_.clear();
        } else if (command == "setoption") {
            stop();
            if (next(stream) != "name") throw std::invalid_argument("Expected name");
            const auto name = next(stream);
            if (next(stream) != "value") throw std::invalid_argument("Expected value");
            const auto value = next(stream);
            if (name == "Hash") {
                const auto size = number(value);
                if (size > 64) throw std::invalid_argument("Hash range 0..64");
                hash_ = static_cast<unsigned>(size);
            } else if (name == "MoveOverhead") {
                const auto size = number(value);
                if (size > 1000) throw std::invalid_argument("MoveOverhead range 0..1000");
                move_overhead_ = static_cast<unsigned>(size);
            } else if (name == "PawnSlots") {
                const auto size = number(value);
                if (size > 16384) throw std::invalid_argument("PawnSlots range 0..16384");
                pawn_slots_ = static_cast<unsigned>(size);
            } else if (name == "Advanced" || name == "Modern" ||
                       name == "Speed" || name == "Futility" || name == "Positional" || name == "Endgame" || name == "Continuation" ||
                       name == "Singular" || name == "LatePrune" || name == "QPrune" || name == "MateSafety" || name == "FastPicker" ||
                       name == "HashAge" || name == "AdaptiveTime") {
                if (value != "true" && value != "false") {
                    throw std::invalid_argument("Expected true or false");
                }
                if (name == "Advanced") advanced_ = value == "true";
                else if (name == "Modern") modern_ = value == "true";
                else if (name == "Speed") speed_ = value == "true";
                else if (name == "Futility") futility_ = value == "true";
                else if (name == "Positional") positional_ = value == "true";
                else if (name == "Endgame") endgame_ = value == "true";
                else if (name == "Continuation") continuation_ = value == "true";
                else if (name == "Singular") singular_ = value == "true";
                else if (name == "LatePrune") late_prune_ = value == "true";
                else if (name == "QPrune") q_prune_ = value == "true";
                else if (name == "MateSafety") mate_safety_ = value == "true";
                else if (name == "FastPicker") fast_picker_ = value == "true";
                else if (name == "HashAge") hash_age_ = value == "true";
                else adaptive_time_ = value == "true";
            }
        } else if (command == "position") {
            stop();
            set_position(stream);
        } else if (command == "go") {
            stop();
            go(stream);
        }
        return true;
    }

    void send(const std::string& message) {
        std::lock_guard<std::mutex> lock(output_mutex_);
        output_ << message << std::endl;
    }

    void stop() {
        {
            std::lock_guard<std::mutex> lock(stop_mutex_);
            stop_.store(true, std::memory_order_relaxed);
        }
        ready_.notify_all();
        if (worker_.joinable()) worker_.join();
    }

private:
    std::ostream& output_;
    std::mutex output_mutex_;
    std::mutex stop_mutex_;
    std::condition_variable ready_;
    std::atomic<bool> stop_{false};
    std::thread worker_;
    Position position_ = Position::start();
    unsigned hash_ = 4;
    bool advanced_ = true;
    bool modern_ = true;
    bool speed_ = true;
    bool futility_ = false;
    bool positional_ = true;
    bool endgame_ = true;
    bool continuation_ = true;
    bool singular_ = false;
    bool late_prune_ = false;
    bool q_prune_ = false;
    bool mate_safety_ = true;
    bool fast_picker_ = true;
    bool hash_age_ = false;
    bool adaptive_time_ = true;
    unsigned move_overhead_ = 20;
    unsigned pawn_slots_ = 4096;
    std::vector<std::uint64_t> prior_keys_;

    void set_position(std::istringstream& stream) {
        auto kind = next(stream);
        auto candidate = Position::start();
        if (kind == "fen") {
            std::string fen = next(stream);
            for (int i = 1; i < 6; ++i) fen += " " + next(stream);
            candidate = Position::from_fen(fen);
        } else if (kind != "startpos") {
            throw std::invalid_argument("Expected startpos or fen");
        }
        std::vector<std::uint64_t> prior;
        std::string token;
        if (stream >> token) {
            if (token != "moves") throw std::invalid_argument("Expected moves");
            while (stream >> token) {
                prior.push_back(candidate.repetition_key());
                if (!candidate.play(token)) {
                    throw std::invalid_argument("Illegal move: " + token);
                }
            }
        }
        position_ = candidate;
        prior_keys_ = std::move(prior);
    }

    void report(const SearchResult& result, Clock::time_point started) {
        const auto ms = std::max<std::int64_t>(1,
            std::chrono::duration_cast<std::chrono::milliseconds>(
                Clock::now() - started).count());
        std::ostringstream line;
        line << "info depth " << result.completed_depth << " score ";
        if (result.score > mate_score - 1000) {
            line << "mate " << (mate_score - result.score + 1) / 2;
        } else if (result.score < -mate_score + 1000) {
            line << "mate " << -(mate_score + result.score) / 2;
        } else {
            line << "cp " << result.score;
        }
        line << " nodes " << result.nodes << " time " << ms
             << " nps " << static_cast<std::uint64_t>(
                    1000.0 * result.nodes / ms);
        if (!result.pv.empty()) {
            line << " pv";
            for (const auto& move : result.pv) line << ' ' << move.uci();
        }
        send(line.str());
    }

    void go(std::istringstream& stream) {
        SearchLimits limits;
        limits.depth = 12;
        limits.nodes = std::numeric_limits<std::uint64_t>::max();
        limits.hash_mib = hash_;
        limits.advanced = advanced_;
        limits.draw_rules = modern_;
        limits.see_ordering = modern_;
        limits.aspiration = modern_;
        limits.null_move = modern_;
        limits.prior_keys = prior_keys_;
        limits.clustered_hash = speed_;
        limits.adaptive_lmr = speed_;
        limits.futility = futility_;
        limits.positional = positional_;
        limits.pawn_slots = pawn_slots_;
        limits.endgame = endgame_;
        limits.continuation = continuation_;
        limits.singular = singular_;
        limits.late_prune = late_prune_;
        limits.q_prune = q_prune_;
        limits.mate_safety = mate_safety_;
        limits.fast_picker = fast_picker_;
        limits.hash_age = hash_age_;
        limits.stop = &stop_;
        std::uint64_t wtime = 0, btime = 0, winc = 0, binc = 0;
        std::uint64_t movetime = 0, moves_to_go = 30;
        bool infinite = false, clock = false, fixed_time = false;
        bool explicit_limit = false;
        std::vector<std::string> tokens;
        std::string token;
        while (stream >> token) tokens.push_back(token);
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            const auto& key = tokens[i];
            if (key == "infinite") {
                infinite = true;
                continue;
            }
            if (key == "searchmoves") {
                const auto legal = position_.legal_moves();
                while (i + 1 < tokens.size()) {
                    const auto found = std::find_if(legal.begin(), legal.end(),
                        [&](const Move& move) { return move.uci() == tokens[i + 1]; });
                    if (found == legal.end()) break;
                    limits.root_moves.push_back(*found);
                    ++i;
                }
                if (limits.root_moves.empty()) {
                    throw std::invalid_argument("No legal searchmoves");
                }
                continue;
            }
            if (i + 1 == tokens.size()) throw std::invalid_argument("Missing go value");
            const auto value = number(tokens[++i]);
            const auto time = std::min<std::uint64_t>(value, 86400000);
            if (key == "depth") {
                if (value == 0) throw std::invalid_argument("Depth must be positive");
                limits.depth = static_cast<unsigned>(std::min<std::uint64_t>(12, value));
                explicit_limit = true;
            } else if (key == "nodes") {
                if (value == 0) throw std::invalid_argument("Nodes must be positive");
                limits.nodes = value;
                explicit_limit = true;
            } else if (key == "movetime") {
                movetime = time;
                fixed_time = true;
            } else if (key == "wtime") {
                wtime = time;
                clock = true;
            } else if (key == "btime") {
                btime = time;
                clock = true;
            } else if (key == "winc") {
                winc = time;
            } else if (key == "binc") {
                binc = time;
            } else if (key == "movestogo") {
                moves_to_go = std::max<std::uint64_t>(1, value);
            } else {
                throw std::invalid_argument("Unsupported go parameter: " + key);
            }
        }
        if (fixed_time) {
            limits.time_limit = std::chrono::milliseconds(
                std::max<std::uint64_t>(1, movetime));
        } else if (clock && !infinite) {
            const bool white = position_.turn() == Color::White;
            const auto remaining = white ? wtime : btime;
            const auto increment = white ? winc : binc;
            if (adaptive_time_) {
                const auto budget = clock_budget(remaining, increment, moves_to_go,
                                                 move_overhead_);
                limits.soft_time_limit = budget.soft;
                limits.time_limit = budget.hard;
            } else {
                const auto reserve = std::min<std::uint64_t>(50, remaining / 10);
                const auto budget = std::min(remaining - reserve,
                    remaining / moves_to_go + increment / 2);
                limits.time_limit = std::chrono::milliseconds(
                    std::max<std::uint64_t>(1, budget));
            }
        }
        const bool wait_for_stop = infinite ||
            (!explicit_limit && !clock && !fixed_time);
        const auto snapshot = position_;
        const auto started = Clock::now();
        limits.on_iteration = [this, started](const SearchResult& result) {
            report(result, started);
        };
        stop_.store(false, std::memory_order_relaxed);
        worker_ = std::thread([this, snapshot, limits, started, wait_for_stop] {
            try {
                const auto result = search(snapshot, limits);
                if (!result.completed || result.completed_depth == 0) {
                    report(result, started);
                }
                if (wait_for_stop && result.best_move) {
                    std::unique_lock<std::mutex> lock(stop_mutex_);
                    ready_.wait(lock, [this] {
                        return stop_.load(std::memory_order_relaxed);
                    });
                }
                send("bestmove " + (result.best_move
                    ? result.best_move->uci() : "0000"));
            } catch (const std::exception& error) {
                send(std::string("info string ") + error.what());
                send("bestmove 0000");
            }
        });
    }
};

} // namespace

int run_uci(std::istream& input, std::ostream& output) {
    Uci uci(output);
    std::string line;
    while (std::getline(input, line)) {
        try {
            if (!uci.command(line)) break;
        } catch (const std::exception& error) {
            uci.send(std::string("info string ") + error.what());
        }
    }
    uci.stop();
    return 0;
}

} // namespace renzy::chess
