#!/usr/bin/env python3
"""Reproducible fixed-depth and tactical comparison, with CSV output."""

import argparse
import csv
import statistics
import subprocess
import sys

POSITIONS = [
    ("opening", "startpos", 6, 6, ""),
    ("opening deep", "startpos", 7, 6, ""),
    ("kiwipete", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 4, 6, ""),
    ("middlegame", "r1bq1rk1/ppp2ppp/2n2n2/2bp4/3P4/2N1PN2/PPQ1BPPP/R1B2RK1 w - - 0 9", 5, 6, ""),
    ("middlegame deep", "r1bq1rk1/ppp2ppp/2n2n2/2bp4/3P4/2N1PN2/PPQ1BPPP/R1B2RK1 w - - 0 9", 6, 6, ""),
    ("rook endgame", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 6, 6, ""),
    ("rook deep", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 8, 6, ""),
    ("opening depth eight", "startpos", 8, 6, ""),
    ("rook depth nine", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 9, 6, ""),
    ("mate in three regression", "k7/8/8/8/3K4/8/1Q6/8 w - - 0 1", 5, 6, "mate:3"),
    ("hanging queen", "4k3/8/8/3q4/4P3/8/8/4K3 w - - 0 1", 3, 6, "e4d5"),
    ("promotion", "7k/P7/8/8/8/8/8/4K3 w - - 0 1", 1, 0, "a7a8q"),
    ("mate in one", "7k/5Q2/6K1/8/8/8/8/8 w - - 0 1", 1, 6, "mate:1"),
    ("horizon A", "r1bqkb1r/pp2p3/2np4/5p1p/1PNP2n1/P1P1B2N/4P1PP/R2QKB1R b Qkq - 0 13", 1, 1, "c8e6"),
    ("horizon B", "rnbqkb1r/pp1ppppp/2p4n/8/2B5/4PN2/PPPP1PPP/RNBQK2R b KQkq - 3 3", 1, 1, "d7d6"),
    ("kpk promote", "8/4P1k1/4K3/8/8/8/8/8 w - - 0 1", 3, 6, "e7e8q"),
    ("kpk rook pawn draw", "k7/P7/2K5/8/8/8/8/8 w - - 0 1", 4, 6, "wdl:draw"),
    ("kpk opposition draw", "8/8/4k3/8/4K3/4P3/8/8 w - - 0 1", 4, 6, "wdl:draw"),
    ("kpk opposition win", "8/8/4k3/8/4K3/4P3/8/8 b - - 0 1", 4, 6, "wdl:loss"),
    ("kpk rook underpromotion", "8/k1P5/2K5/8/8/8/8/8 w - - 0 1", 1, 0, "c7c8r"),
    ("kpk black pawn draw", "8/8/8/8/8/2k5/p7/K7 b - - 0 1", 4, 6, "wdl:draw"),
    ("poisoned capture", "7k/8/2p5/3r4/4Q3/8/8/K7 w - - 0 1", 1, 6, "!e4d5"),
]


def run(engine, position, mode, runs, pawn_slots=None):
    name, fen, depth, quiet, expected = position
    command = [engine, "search", str(depth), fen, "0", "3000000",
               str(quiet), "4", "1"]
    if mode is not None:
        command.extend(["1", "1", "1", "0", "1"])
        command.extend([str(pawn_slots if pawn_slots is not None else 4096), "1", *mode])
    data = []
    for _ in range(runs):
        output = subprocess.check_output(command, text=True, timeout=120)
        data.append(dict(line.split(": ", 1) for line in output.splitlines()
                         if ": " in line))
    first = data[0]
    for sample in data[1:]:
        for field in ("Nodes", "Best move", "Score", "Depth", "Completed"):
            if sample[field] != first[field]:
                raise RuntimeError(f"Nondeterministic result: {name} {field}")
    seconds = statistics.median(float(sample["Seconds"]) for sample in data)
    nodes = int(first["Nodes"])
    score = int(first.get("Score", first.get("Score (fallback)", 0)))
    move = first["Best move"]
    complete = first["Completed"] == "yes"
    success = ""
    if expected:
        if expected.startswith("mate:"):
            success = score == 30000 - (2 * int(expected[5:]) - 1)
        elif expected.startswith("wdl:"):
            target = expected[4:]
            success = (score == 0 if target == "draw" else
                       score > 0 if target == "win" else score < 0)
        elif expected.startswith("!"):
            success = move != expected[1:]
        else:
            success = move == expected
        success = complete and success
    return dict(position=name, category=("legacy_reference" if name.startswith("horizon") else "endgame" if name.startswith("kpk") else "tactical" if expected else "performance"),
                requested_depth=depth, qdepth=quiet,
                completed_depth=first["Depth"], complete=complete,
                nodes=nodes, seconds=f"{seconds:.6f}",
                nps=round(nodes / max(seconds, 1e-9)), move=move,
                score=score, expected=expected, tactical_pass=success,
                reductions=first.get("Reductions", 0),
                check_extensions=first.get("Check extensions", 0),
                aspiration_retries=first.get("Aspiration retries", 0),
                null_cutoffs=first.get("Null cutoffs", 0),
                draw_nodes=first.get("Draw nodes", 0),
                deep_reductions=first.get("Deep reductions", 0),
                futility_skips=first.get("Futility skips", 0),
                pawn_probes=first.get("Pawn probes", 0),
                pawn_hits=first.get("Pawn hits", 0),
                pawn_bytes=first.get("Pawn bytes", 0),
                kpk_draw_cutoffs=first.get("KPK draw cutoffs", 0),
                counter_cutoffs=first.get("Counter cutoffs", 0),
                continuation_updates=first.get("Continuation updates", 0),
                singular_probes=first.get("Singular probes", 0),
                singular_extensions=first.get("Singular extensions", 0),
                late_prunes=first.get("Late prunes", 0),
                q_prunes=first.get("Q prunes", 0),
                picker_nodes=first.get("Picker nodes", 0),
                picker_moves=first.get("Picker moves", 0),
                picker_rated=first.get("Picker rated", 0),
                hash_rejections=first.get("Hash rejections", 0))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine", default="./build/rce")
    parser.add_argument("--baseline", help="Original Build 012 binary; otherwise use compatibility mode")
    parser.add_argument("--hash-age", action="store_true",
                        help="Also test the experimental age-aware hash")
    parser.add_argument("--experimental", action="store_true",
                        help="Also test all selective search features")
    parser.add_argument("--runs", type=int, default=3)
    parser.add_argument("--cache-study", action="store_true",
                        help="Compare identical positional search with pawn cache off/on")
    args = parser.parse_args()
    if args.runs < 1:
        parser.error("--runs must be positive")
    rows = []
    if args.cache_study:
        for position in POSITIONS:
            if position[4]:
                continue
            for label, slots in [("uncached", 0), ("cached", 4096)]:
                rows.append(dict(engine=label,
                                 **run(args.engine, position, ("1", "0", "0", "0", "1", "1", "0"), args.runs, slots)))
    else:
        for position in POSITIONS:
            for label, path, mode in [
                ("012" if args.baseline else "compat", args.baseline or args.engine,
                 None if args.baseline else ("1", "0", "0", "0", "1", "0", "0")),
                ("013", args.engine, ("1", "0", "0", "0", "1", "1", "0")),
                *([("hash_age", args.engine, ("1", "0", "0", "0", "1", "1", "1"))]
                  if args.hash_age else []),
                *([("experimental", args.engine, ("1", "1", "1", "1", "1", "1", "1"))]
                  if args.experimental else []),
            ]:
                rows.append(dict(engine=label, **run(path, position, mode, args.runs)))
    writer = csv.DictWriter(sys.stdout, fieldnames=list(rows[0]))
    writer.writeheader()
    writer.writerows(rows)


if __name__ == "__main__":
    main()
