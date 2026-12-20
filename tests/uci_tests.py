#!/usr/bin/env python3
"""Exercise the real UCI subprocess, including async stop and readiness."""

import queue
import re
import subprocess
import sys
import threading
import time


def main():
    process = subprocess.Popen(
        [sys.argv[1]], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
        stderr=subprocess.PIPE, text=True, bufsize=1,
    )
    lines = queue.Queue()

    def read():
        for line in process.stdout:
            lines.put(line.strip())

    threading.Thread(target=read, daemon=True).start()
    checks = 0

    def check(condition, message):
        nonlocal checks
        checks += 1
        if not condition:
            raise AssertionError(message)

    def send(line):
        process.stdin.write(line + "\n")
        process.stdin.flush()

    def until(prefix, timeout=5):
        end = time.monotonic() + timeout
        received = []
        while time.monotonic() < end:
            try:
                line = lines.get(timeout=max(0.01, end - time.monotonic()))
            except queue.Empty:
                break
            received.append(line)
            if line.startswith(prefix):
                return received
        raise AssertionError(f"Timeout waiting for {prefix}: {received}")

    try:
        send("uci")
        reply = until("uciok")
        check(any("0.13.0" in line for line in reply), "Build identification")
        check(any("option name Hash" in line for line in reply), "Hash advertised")
        check(any("option name Positional" in line for line in reply), "Positional advertised")
        check(any("option name PawnSlots" in line for line in reply), "Pawn slots advertised")
        check(any("option name Endgame" in line for line in reply), "Endgame advertised")
        for option in ("Continuation", "Singular", "LatePrune", "QPrune", "MateSafety"):
            check(any(f"option name {option} " in line for line in reply),
                  f"{option} advertised")
            send(f"setoption name {option} value true")
        for option in ("FastPicker", "HashAge", "AdaptiveTime", "MoveOverhead"):
            check(any(f"option name {option} " in line for line in reply),
                  f"{option} advertised")
        send("setoption name MoveOverhead value 1001")
        until("info string MoveOverhead range")
        send("setoption name MoveOverhead value 10")
        send("setoption name FastPicker value true")
        send("setoption name HashAge value true")
        send("setoption name AdaptiveTime value true")
        send("setoption name QPrune value invalid")
        until("info string Expected true or false")
        send("setoption name PawnSlots value 16385")
        until("info string PawnSlots range")
        send("isready")
        until("readyok")
        send("setoption name Hash value 0")
        send("setoption name Advanced value false")
        send("setoption name Speed value false")
        send("setoption name Positional value false")
        send("setoption name Endgame value false")
        send("position startpos moves e2e4 e7e5")
        send("go depth 3 searchmoves g1f3")
        reply = until("bestmove")
        check(reply[-1] == "bestmove g1f3", "Root move restriction")
        check(any("info depth 3 score cp" in line for line in reply), "Depth info")
        check(any(" pv g1f3" in line for line in reply), "PV output")
        send("setoption name Advanced value true")
        send("setoption name Speed value true")
        send("setoption name Positional value true")
        send("setoption name Endgame value true")
        send("setoption name PawnSlots value 1024")
        send("setoption name Futility value false")
        send("position fen 4k3/8/8/3q4/4P3/8/8/4K3 w - - 0 1")
        send("go depth 2")
        check(until("bestmove")[-1] == "bestmove e4d5", "FEN capture")
        send("position startpos moves e2e5")
        until("info string Illegal move")
        send("go depth 2")
        check(until("bestmove")[-1] == "bestmove e4d5", "Atomic invalid position")
        send("position fen 7k/5Q2/6K1/8/8/8/8/8 w - - 0 1")
        send("go depth 1")
        reply = until("bestmove")
        check(any("score mate 1" in line for line in reply), "Mate score")
        send("position fen 7k/6Q1/6K1/8/8/8/8/8 b - - 0 1")
        send("go depth 1")
        check(until("bestmove")[-1] == "bestmove 0000", "Terminal root")
        send("ucinewgame")
        send("position startpos moves g1f3 g8f6 f3g1 f6g8 g1f3 g8f6 f3g1 f6g8")
        send("go depth 3")
        reply = until("bestmove")
        check(any("info depth 0 score cp 0" in line for line in reply),
              "UCI position history detects repetition")
        send("position startpos moves e2e5")
        until("info string Illegal move")
        send("go depth 3")
        reply = until("bestmove")
        check(any("info depth 0 score cp 0" in line for line in reply),
              "Invalid position preserves history")
        send("ucinewgame")
        send("go nodes 1")
        reply = until("bestmove")
        check(any(" nodes 1 " in line for line in reply), "Node limit")
        check(re.fullmatch(r"bestmove [a-h][1-8][a-h][1-8]", reply[-1]), "Fallback")
        send("go infinite")
        until("info depth 1")
        send("isready")
        until("readyok")
        send("stop")
        check(until("bestmove")[-1] != "bestmove 0000", "Async stop")
        send("go movetime 40")
        check(until("bestmove")[-1] != "bestmove 0000", "Movetime")
        send("go wtime 1000 btime 1000 winc 10 binc 10 movestogo 20")
        check(until("bestmove")[-1] != "bestmove 0000", "Clock allocation")
        send("go infinite")
        send("quit")
        check(process.wait(timeout=5) == 0, "Quit joins worker")
        print(f"PASS: {checks} UCI assertions")
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()


if __name__ == "__main__":
    main()
