#include "renzy/chess.hpp"
#include "renzy/search.hpp"
#include "renzy/uci.hpp"

#include <charconv>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>

using renzy::chess::Position;

int main(int argc, char** argv) {
    try {
        if (argc == 1 || (argc == 2 && std::string(argv[1]) == "uci")) {
            return renzy::chess::run_uci(std::cin, std::cout);
        }
        if (argc >= 2 && std::string(argv[1]) == "kpk") {
            if (argc != 3) throw std::invalid_argument("Usage: rce kpk FEN");
            const auto result = renzy::chess::probe_kpk(Position::from_fen(argv[2]));
            if (!result.applicable) {
                std::cout << "KPK: not applicable\n";
            } else {
                std::cout << "KPK: " << (result.pawn_wins ? "win" : "draw")
                          << "\nPawn side: " << (result.pawn_color == renzy::chess::Color::White
                                                ? "white" : "black")
                          << "\nConversion plies: " << result.conversion_plies << '\n';
            }
            return 0;
        }
        if (argc >= 2 && std::string(argv[1]) == "eval") {
            if (argc > 5) throw std::invalid_argument("Usage: rce eval [FEN] [positional:0|1] [endgame:0|1]");
            auto position = argc >= 3 && std::string(argv[2]) != "startpos"
                ? Position::from_fen(argv[2]) : Position::start();
            bool positional = true;
            if (argc >= 4) {
                const std::string mode = argv[3];
                if (mode != "0" && mode != "1") {
                    throw std::invalid_argument("Positional must be 0 or 1");
                }
                positional = mode == "1";
            }
            bool endgame = positional;
            if (argc >= 5) {
                const std::string mode = argv[4];
                if (mode != "0" && mode != "1") {
                    throw std::invalid_argument("Endgame must be 0 or 1");
                }
                endgame = mode == "1";
            }
            renzy::chess::Evaluator evaluator(positional, 0, endgame);
            auto detail = evaluator.details(position);
            std::cout << "White minus Black (centipawns)\n"
                      << "Material: " << detail.material
                      << "\nPlacement: " << detail.placement
                      << "\nPawns: " << detail.pawns
                      << "\nMobility: " << detail.mobility
                      << "\nBishop pair: " << detail.bishop_pair
                      << "\nRook activity: " << detail.rook_activity
                      << "\nKing safety: " << detail.king_safety
                      << "\nThreats: " << detail.threats
                      << "\nOutposts: " << detail.outposts
                      << "\nEndgame: " << detail.endgame
                      << "\nPawn race: " << detail.race
                      << "\nOpposition: " << detail.opposition
                      << "\nDraw scaling: " << detail.scale
                      << "\nKPK known: " << (detail.kpk_known ? "yes" : "no")
                      << "\nKPK score: " << detail.kpk_score
                      << "\nPhase: " << detail.phase
                      << "\nWhite score: " << detail.white_score()
                      << "\nSide-to-move score: "
                      << (position.turn() == renzy::chess::Color::White
                          ? detail.white_score() : -detail.white_score()) << '\n';
            return 0;
        }
        if (argc < 3 || argc > 23 ||
            (std::string(argv[1]) != "perft" &&
             std::string(argv[1]) != "divide" &&
             std::string(argv[1]) != "search")) {
            std::cerr << "Usage: rce perft|divide DEPTH [quoted FEN]\n"
                      << "       rce search DEPTH [FEN|startpos] [seed] [nodes] "
                      << "[qdepth] [hashMiB] [optimized:0|1] [advanced:0|1] [modern:0|1] [speed:0|1] [futility:0|1] [positional:0|1] [pawnSlots] [endgame:0|1] [continuation:0|1] [singular:0|1] [latePrune:0|1] [qPrune:0|1] [mateSafety:0|1] [fastPicker:0|1] [hashAge:0|1]\n"
                      << "       rce eval [quoted FEN] [positional:0|1] [endgame:0|1]\n";
            return 2;
        }
        const std::string command = argv[1];
        if (command != "search" && argc > 4) {
            throw std::invalid_argument("Too many arguments");
        }
        unsigned depth = 0;
        std::string input = argv[2];
        auto parsed = std::from_chars(input.data(), input.data() + input.size(),
                                      depth);
        if (parsed.ec != std::errc{} ||
            parsed.ptr != input.data() + input.size() || 
            depth > (command == "search" ? 12u : 8u)) {
            throw std::invalid_argument("Invalid depth for command");
        }
        const auto pos = argc >= 4 && std::string(argv[3]) != "startpos"
            ? Position::from_fen(argv[3]) : Position::start();
        auto start = std::chrono::steady_clock::now();
        if (command == "search") {
            renzy::chess::SearchLimits limits{depth};
            if (argc >= 5) {
                std::string seed = argv[4];
                auto value = std::from_chars(seed.data(),
                    seed.data() + seed.size(), limits.seed);
                if (value.ec != std::errc{} ||
                    value.ptr != seed.data() + seed.size()) {
                    throw std::invalid_argument("Invalid unsigned seed");
                }
            }
            if (argc >= 6) {
                std::string nodes = argv[5];
                auto value = std::from_chars(nodes.data(),
                    nodes.data() + nodes.size(), limits.nodes);
                if (value.ec != std::errc{} ||
                    value.ptr != nodes.data() + nodes.size()) {
                    throw std::invalid_argument("Invalid node limit");
                }
            }
            if (argc >= 7) {
                std::string qdepth = argv[6];
                auto value = std::from_chars(qdepth.data(),
                    qdepth.data() + qdepth.size(), limits.quiescence_depth);
                if (value.ec != std::errc{} ||
                    value.ptr != qdepth.data() + qdepth.size()) {
                    throw std::invalid_argument("Invalid quiescence depth");
                }
            }
            if (argc >= 8) {
                std::string hash = argv[7];
                auto value = std::from_chars(hash.data(),
                    hash.data() + hash.size(), limits.hash_mib);
                if (value.ec != std::errc{} ||
                    value.ptr != hash.data() + hash.size()) {
                    throw std::invalid_argument("Invalid hash size");
                }
            }
            if (argc >= 9) {
                std::string mode = argv[8];
                if (mode != "0" && mode != "1") {
                    throw std::invalid_argument("Optimized must be 0 or 1");
                }
                limits.optimized = mode == "1";
            }
            limits.advanced = limits.optimized;
            if (argc >= 10) {
                const std::string mode = argv[9];
                if (mode != "0" && mode != "1") {
                    throw std::invalid_argument("Advanced must be 0 or 1");
                }
                limits.advanced = mode == "1";
            }
            bool modern = limits.advanced;
            if (argc >= 11) {
                const std::string mode = argv[10];
                if (mode != "0" && mode != "1") {
                    throw std::invalid_argument("Modern must be 0 or 1");
                }
                modern = mode == "1";
            }
            limits.draw_rules = modern;
            limits.see_ordering = modern;
            limits.aspiration = modern;
            limits.null_move = modern;
            bool speed = modern;
            if (argc >= 12) {
                const std::string mode = argv[11];
                if (mode != "0" && mode != "1") {
                    throw std::invalid_argument("Speed must be 0 or 1");
                }
                speed = mode == "1";
            }
            limits.clustered_hash = speed;
            limits.adaptive_lmr = speed;
            if (argc >= 13) {
                const std::string mode = argv[12];
                if (mode != "0" && mode != "1") {
                    throw std::invalid_argument("Futility must be 0 or 1");
                }
                limits.futility = mode == "1";
            }
            limits.positional = speed;
            if (argc >= 14) {
                const std::string mode = argv[13];
                if (mode != "0" && mode != "1") {
                    throw std::invalid_argument("Positional must be 0 or 1");
                }
                limits.positional = mode == "1";
            }
            if (argc >= 15) {
                const std::string slots = argv[14];
                const auto value = std::from_chars(slots.data(),
                    slots.data() + slots.size(), limits.pawn_slots);
                if (value.ec != std::errc{} ||
                    value.ptr != slots.data() + slots.size()) {
                    throw std::invalid_argument("Invalid pawn cache slots");
                }
            }
            limits.endgame = limits.positional;
            if (argc >= 16) {
                const std::string mode = argv[15];
                if (mode != "0" && mode != "1") {
                    throw std::invalid_argument("Endgame must be 0 or 1");
                }
                limits.endgame = mode == "1";
            }
            limits.continuation = limits.optimized;
            const auto flag = [&](int index, bool fallback) {
                if (argc <= index) return fallback;
                const std::string value = argv[index];
                if (value != "0" && value != "1")
                    throw std::invalid_argument("Search flags must be 0 or 1");
                return value == "1";
            };
            limits.continuation = flag(16, limits.continuation);
            limits.singular = flag(17, false);
            limits.late_prune = flag(18, false);
            limits.q_prune = flag(19, false);
            limits.mate_safety = flag(20, true);
            limits.fast_picker = flag(21, true);
            limits.hash_age = flag(22, false);
            auto result = renzy::chess::search(pos, limits);
            std::cout << "Best move: "
                      << (result.best_move ? result.best_move->uci() : "none")
                      << "\nScore" << (result.completed || result.completed_depth > 0
                            ? ": " : " (fallback): ")
                      << result.score
                      << "\nDepth: " << result.completed_depth
                      << "\nNodes: " << result.nodes
                      << "\nQuiescence nodes: " << result.quiescence_nodes
                      << "\nHash hits: " << result.hash_hits
                      << "\nHash cutoffs: " << result.hash_cutoffs
                      << "\nHash bytes: " << result.hash_bytes
                      << "\nQuiet cutoffs: " << result.quiet_cutoffs
                      << "\nKiller cutoffs: " << result.killer_cutoffs
                      << "\nPVS re-searches: " << result.pvs_researches
                      << "\nReductions: " << result.reductions
                      << "\nReduction re-searches: " << result.reduction_researches
                      << "\nCheck extensions: " << result.check_extensions
                      << "\nAspiration retries: " << result.aspiration_retries
                      << "\nNull probes: " << result.null_probes
                      << "\nNull cutoffs: " << result.null_cutoffs
                      << "\nDraw nodes: " << result.draw_nodes
                      << "\nDeep reductions: " << result.deep_reductions
                      << "\nFutility skips: " << result.futility_skips
                      << "\nPawn probes: " << result.pawn_probes
                      << "\nPawn hits: " << result.pawn_hits
                      << "\nPawn bytes: " << result.pawn_bytes
                      << "\nKPK draw cutoffs: " << result.kpk_draw_cutoffs
                      << "\nCounter cutoffs: " << result.counter_cutoffs
                      << "\nContinuation updates: " << result.continuation_updates
                      << "\nSingular probes: " << result.singular_probes
                      << "\nSingular extensions: " << result.singular_extensions
                      << "\nLate prunes: " << result.late_prunes
                      << "\nQ prunes: " << result.q_prunes
                      << "\nPicker nodes: " << result.picker_nodes
                      << "\nPicker moves: " << result.picker_moves
                      << "\nPicker rated: " << result.picker_rated
                      << "\nHash rejections: " << result.hash_rejections
                      << "\nCompleted: " << (result.completed ? "yes" : "no")
                      << "\nSeconds: " << std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - start).count()
                      << '\n';
            return 0;
        }
        std::uint64_t count = 0;
        if (std::string(argv[1]) == "divide" && depth != 0) {
            for (const auto& move : pos.legal_moves()) {
                Position child = pos;
                if (!child.play(move)) throw std::logic_error("Illegal move");
                auto nodes = child.perft(depth - 1);
                count += nodes;
                std::cout << move.uci() << ": " << nodes << '\n';
            }
        } else {
            count = pos.perft(depth);
        }
        auto elapsed = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - start).count();
        std::cout << "Nodes: " << count << "\nSeconds: " << elapsed << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
