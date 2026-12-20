#!/usr/bin/env python3
"""Measure UCI clock behavior; elapsed includes pipe/scheduling overhead."""

import argparse
import csv
import subprocess
import sys
import time

POSITIONS = [
    ("opening", "startpos"),
    ("middlegame", "r1bq1rk1/ppp2ppp/2n2n2/2bp4/3P4/2N1PN2/PPQ1BPPP/R1B2RK1 w - - 0 9"),
    ("rook", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1"),
]
CLOCKS = [
    ("low", 100, 0, 30),
    ("normal", 1500, 0, 30),
    ("increment", 1000, 100, 20),
]


def run(engine, label, adaptive, runs):
    proc = subprocess.Popen([engine], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                            text=True, bufsize=1)

    def send(command):
        proc.stdin.write(command + "\n")
        proc.stdin.flush()

    def until(prefix):
        for line in proc.stdout:
            if line.startswith(prefix):
                return line.strip()
        raise RuntimeError("Engine closed before " + prefix)

    try:
        send("uci")
        until("uciok")
        if adaptive is not None:
            send("setoption name AdaptiveTime value " + str(adaptive).lower())
        send("isready")
        until("readyok")
        for name, fen in POSITIONS:
            for clock, remaining, increment, moves_to_go in CLOCKS:
                for trial in range(runs):
                    send("ucinewgame")
                    send("position " + ("startpos" if fen == "startpos" else "fen " + fen))
                    send("isready")
                    until("readyok")
                    started = time.monotonic_ns()
                    send(f"go wtime {remaining} btime {remaining} winc {increment} "
                         f"binc {increment} movestogo {moves_to_go}")
                    info = {}
                    for line in proc.stdout:
                        if line.startswith("info depth "):
                            tokens = line.split()
                            for field in ("depth", "nodes", "time"):
                                info[field] = int(tokens[tokens.index(field) + 1])
                        elif line.startswith("bestmove "):
                            move = line.split()[1]
                            break
                    else:
                        raise RuntimeError("No bestmove")
                    elapsed = (time.monotonic_ns() - started) / 1_000_000
                    yield dict(engine=label, position=name, clock=clock, trial=trial + 1,
                               remaining_ms=remaining, increment_ms=increment,
                               moves_to_go=moves_to_go, elapsed_ms=round(elapsed, 3),
                               depth=info.get("depth", 0), nodes=info.get("nodes", 0),
                               reported_ms=info.get("time", 0), move=move,
                               exceeds_remaining=elapsed > remaining)
    finally:
        send("quit")
        proc.wait(timeout=5)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine", default="./build/rce")
    parser.add_argument("--baseline", required=True)
    parser.add_argument("--runs", type=int, default=3)
    args = parser.parse_args()
    if args.runs < 1:
        parser.error("--runs must be positive")
    writer = None
    for engine, label, adaptive in ((args.baseline, "012", None),
                                    (args.engine, "013_legacy_clock", False),
                                    (args.engine, "013_adaptive_clock", True)):
        for row in run(engine, label, adaptive, args.runs):
            if writer is None:
                writer = csv.DictWriter(sys.stdout, fieldnames=list(row))
                writer.writeheader()
            writer.writerow(row)


if __name__ == "__main__":
    main()
