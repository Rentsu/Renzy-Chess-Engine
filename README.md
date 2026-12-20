# Renzy Chess Engine

**Build 013 · v0.13.0 · C++17 · Android ARM64**

Standalone offline chess engine. No external chess libraries, evaluation
networks, opening books or runtime dependencies.

## Build

```sh
./build.sh
./build/rce perft 5
./build/rce search 6
./build/rce uci
```

Alternatively, use CMake 3.16 or newer:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Android ARM64

Install the Android NDK and CMake, then:

```sh
export ANDROID_NDK_HOME=/path/to/android-ndk
./build-android.sh
adb push build/android-arm64/rce /data/local/tmp/rce
adb shell chmod 755 /data/local/tmp/rce
adb shell /data/local/tmp/rce
```

The Android build produces a standalone ARM64 UCI executable (API 21+,
static C++ runtime). CMake rejects other Android ABIs. Desktop builds
remain portable. JNI integration and an APK are not included.

## UCI

Running the executable without arguments starts the UCI loop.

```text
uci
isready
setoption name Hash value 16
setoption name Advanced value true
setoption name Modern value true
setoption name Speed value true
setoption name Futility value false
setoption name Positional value true
setoption name PawnSlots value 4096
setoption name Endgame value true
setoption name Continuation value true
setoption name MateSafety value true
setoption name Singular value false
setoption name LatePrune value false
setoption name QPrune value false
setoption name FastPicker value true
setoption name HashAge value false
setoption name AdaptiveTime value true
setoption name MoveOverhead value 20
ucinewgame
position startpos moves e2e4 e7e5
go depth 6
```

Wait for `bestmove` before sending another search. Supported commands:

- `uci`, `isready`, `ucinewgame`, `stop`, `quit`
- `position startpos [moves ...]` and `position fen <six fields> [moves ...]`
- `go depth N`, `go nodes N`, `go movetime MS`
- `go wtime MS btime MS winc MS binc MS movestogo N`
- `go infinite` and `go searchmoves ...`
- `setoption name Hash value N` (0–64 MiB), `Advanced`, `Modern`, `Speed`, `Futility`, `Positional`, `Endgame`, `Continuation`, `MateSafety`, `Singular`, `LatePrune`, `QPrune`, `FastPicker`, `HashAge` and `AdaptiveTime` (true/false), `PawnSlots` (0–16,384), `MoveOverhead` (0–1000 ms)

One worker handles search while the main thread receives commands.
Stop, time and node limits return the last completed iteration, or a
legal fallback if no iteration completed. Info lines contain depth,
centipawn or mate score, nodes, time, NPS and legal PV prefix. Cache
cutoffs may truncate the PV. Terminal positions return `bestmove 0000`.

Depth is capped at 12, including infinite mode: if the cap is reached,
infinite mode waits for stop before returning the move. Pondering,
MultiPV, threads options and other specialized go parameters are not
implemented. AdaptiveTime allocates a soft target and a hard ceiling from the
remaining clock, moves-to-go and increment. MoveOverhead reserves
time for communication and scheduling. The soft target is checked
only between completed iterations and adapts to move stability and
score volatility. Fixed movetime still uses a hard limit only.
Timing is best effort, not a real-time guarantee.

## Search

Build 006 functionality remains available:

- Legal bitboard-based moves, all promotions, castling and en passant.
- FEN parsing, perft, checkmate and stalemate detection.
- Phase-aware handcrafted evaluation (material, piece placement, mobility,
  pawn structure, rook activity, bishop pair and king safety).
- Iterative deepening, negamax alpha-beta, quiescence, seeded root ordering.
- Incremental Zobrist hash, bounded per-search transposition table,
  mate normalization, PVS, killer moves and history ordering.

Build 007 adds:

- **Conservative late move reductions (LMR):** reduce one ply only for
  late, non-tactical, non-checking moves at null-window nodes of depth
  three or more. Exclude evasions, killers, captures and promotions.
  Verify any reduced search improving alpha at full depth.
- **Bounded check-evasion extension:** when quiescence reaches its
  normal cap in check, search legal evasions for up to two additional
  plies rather than immediately accepting a static evaluation.
- **PV tracking, iteration callback, cancellation and root restrictions.**
- **Search instrumentation:** reduction count, verification count,
  check extensions and existing hash/order statistics.

LMR is selective: a reduced fail-low can hide a deeper improvement.
It is not equivalent to exhaustive fixed-depth minimax. The bounded
check extension can still reach a hard cap while in check.

Build 008 adds:

- **Draw-aware search:** threefold repetition, 50-move clock, and
  standard insufficient-material cases. Checkmate takes precedence.
  Repetition identity ignores en passant unless a legal capture exists.
  UCI retains the history supplied by `position ... moves`. FEN alone
  cannot reconstruct earlier occurrences.
- **Context-sensitive hash bounds:** halfmove clock and a reversible
  history multiset digest must match before a cached score can be reused.
  Board-key matching alone is enough only for move ordering.
- **Static exchange evaluation (SEE):** estimates local capture sequences
  using least valuable legal recaptures, x-rays, pins, promotions and
  en passant. Losing captures are ordered after quiet moves, not pruned.
  Equal-value attacker selection and automatic queen recapture promotion
  make SEE an estimate, not an exhaustive exchange oracle.
- **Aspiration windows:** 35 cp around the last completed score from
  depth three; on fail-low/high retry with a full window. Interrupted
  retries never overwrite the last completed result.
- **Guarded null move:** null-window nodes, depth at least four,
  sufficient non-pawn material plus a pawn, static margin 100 cp,
  no check, no near-mate bounds, no near-50-move clock. Synthetic
  search never reads/writes the transposition table or draw history.
  This remains selective and cannot eliminate all zugzwang risk.

Draw rules treat claimable threefold/50-move draws as zero immediately;
at root, a legal fallback move is still returned to UCI. The match referee
adjudicates those draws externally. Automatic fivefold/75-move rules
are subsumed by this claim policy. Complex dead positions beyond the
standard insufficient-material cases are not recognized.

Build 009 adds:

- **Fast legal move filtering:** outside check, only king moves, pinned
  piece moves and en passant require a copy-and-check legality test.
  Check evasions retain full legality verification. Cached color
  occupancy is synchronized with bitboards in the square update path.
- **Staged tactical generation:** quiescence tests whether any legal move
  exists before static evaluation. It only generates captures/promotions
  if stand-pat does not cut off; in check it searches all legal evasions.
  The full copy-and-check generator remains available as a test oracle.
- **Incremental evaluation base:** material, non-king placement and raw
  phase are cached and updated with each square mutation, including
  castling, en passant and promotion. King placement is blended separately
  to preserve rounding; pawn structure, mobility, rook and king-safety
  terms remain dynamic. The original full evaluator is retained as a
  reference, and the fast evaluation is numerically identical.
- **Two-way transposition buckets:** same total memory budget, with
  context-aware lookup, depth/exact/main-search replacement preference,
  and support for separate reversible-history contexts of the same board.
- **Adaptive late move reductions:** use two plies only for sufficiently
  late, low-history quiet moves at depth six or more; improvements are
  verified with a full-depth search. The Build 007 one-ply safeguards
  stay in effect.
- **Experimental futility pruning:** disabled by default. At depth one,
  non-PV, non-check, alpha nonnegative, and static score at least 250 cp
  below alpha, consider skipping later quiet non-king/non-pawn moves.
  It excludes checks, tactical moves, killers, TT hints and near-draw
  clocks. This heuristic can still miss tactical or positional resources.

Build 010 adds:

- **Tapered piece-square evaluation:** separate middlegame/endgame
  contributions are updated incrementally alongside the legacy cache.
  Phase blending favors development, useful central squares and castle
  placement early, and king activity/pawn advancement late.
- **Pawn structure:** additional pawn island and backward-pawn penalties,
  protected and connected passer bonuses. Existing doubled/isolated
  pawn terms are retained.
- **Threat and outpost evaluation:** aggregate pseudo-attacks reward
  hanging targets and pawn attacks on pieces, and pawn-supported
  minor-piece outposts that opposing pawns cannot readily challenge.
- **King safety and activity:** coordinated enemy-zone attacks, pawn storm
  estimates and connected rooks.
- **Endgame evaluation:** dynamic king proximity to passers, blocked
  passers and bare-king conversion guidance, including bishop-colored
  corner guidance for bishop+knight. This is not a tablebase.
- **Pawn hash:** a private per-search direct-mapped cache verifying
  both pawn bitboards and the phase. It stores pawn scores and passed
  masks only; dynamic king, piece and threat terms are recomputed.
  Default 4096 entries (192 KiB on the test host), 0 disables caching,
  maximum 16,384 entries, rounded down to a power of two.
- Search deadline now starts before table allocation, so setup time is
  included in timed search budgets (still best-effort).

Build 011 adds:

- **Original embedded KPK bitbase:** retrograde analysis of king and
  pawn versus king. Color and file reflection reduce the table to
  196,608 byte-sized entries (192 KiB). Of these, 165,676 are legal
  canonical positions: 111,282 wins and 54,394 draws. Winning entries
  encode conversion distance; the longest is 38 plies. No third-party
  tablebase files or runtime loading are required.
- **Search integration:** exact theoretical KPK draws cut off non-root
  search nodes. Winning states receive a conversion-distance evaluation
  rather than a fabricated mate score. Root search still chooses a
  legal move. Normal repetition and fifty-move checks remain in place.
- **Pawn races and opposition:** bounded bonuses in pure pawn endings
  beyond KPK. Straight-file path clearance, king distance and pawn
  attacks inform race estimates; nearby kings can receive an opposition
  term. These are deliberately heuristic beyond the exact KPK domain.
- **Drawish-endgame scaling:** wrong-colored bishop plus rook pawn
  with the defending king in the promotion corner, and balanced
  opposite-colored bishop endings, receive reduced evaluation magnitude,
  not automatic rules draws.
- **Configurable weights:** race 90 cp, opposition 12 cp, wrong-bishop
  scale 10%, opposite-bishop scale 70%. The API exposes EndgameWeights;
  default race/opposition weights remain provisional.

Build 012 adds:

- **Countermove history:** remember a successful quiet response to the
  previous move, indexed by side and previous from/to squares. A legal
  countermove ranks below killers but above ordinary quiet history.
- **Continuation history:** signed, bounded previous-destination/current
  piece/current-destination scores (per side). Quiet cutoffs reward the
  successful move and apply a smaller penalty to earlier searched quiet
  alternatives. The update uses bounded gravity, and move-index scratch
  storage avoids heap allocation per node. Both mechanisms use search-local
  state, not a permanent learned network. The Continuation option enables
  both (default on). Countermoves are exempt from LMR in this mode.
- **Mate safety:** disable LMR in bare-king positions and mate-score
  windows. An independent forced-mate oracle exposed a missed mate in
  three inherited from Build 011. This guard recovers it (default on).
- **Experimental singular extensions:** at depth six or more, a compatible
  non-upper TT bound and legal move nominate a candidate at a non-PV
  node. All alternatives are searched with a reduced horizon and a
  threshold below the stored score. If every alternative fails low,
  search the candidate one ply deeper. Verification suppresses TT
  reads/writes, null move, LMR, other speculative pruning and history
  updates. At most one singular extension per search path. This is
  heuristic, not a proof of unique optimality.
- **Experimental late-move pruning:** only depth one/two, narrow
  nonnegative-alpha windows, a substantial static-score deficit and
  enough searched moves. Exclude captures, promotions, checks, evasions,
  pawn and king moves, TT moves, killers, countermoves, strong history,
  near-draw clocks and low phase. May miss nonchecking tactical resources.
- **Experimental quiescence pruning:** only non-check, narrow positive
  score windows with a static deficit, low SEE (< -150 cp), no promotion
  or giving check, sufficient phase and no near-draw clock. TT moves
  are preserved. SEE is an estimate and pruning can miss sacrifices.
- **Expanded regression suite:** 48 distinct oracle-verified mate-in-two
  and 12 mate-in-three KQK positions, plus selective-path, legal PV,
  determinism, compatibility, node-budget and stop tests.

Build 013 adds:

- **Reusable move generation:** per-ply vectors retain capacity across
  recursive calls. The same legal filtering and natural generation order
  are used, including castling, en passant, promotions, and evasions.
  The vector-returning public API remains available.
- **Staged move picker:** TT hint first, lazy selection of the first three
  moves, then sort the remainder only if needed. Priorities are computed
  once (except the TT hint), with original indices breaking ties. The
  per-ply rating vector also retains capacity. The experimental singular
  verifier keeps the original main-search ordering; quiescence still uses
  the fast path. FastPicker=false restores the old path.
- **Age-aware TT replacement (experimental):** one extra byte per slot
  within the configured hash budget. Each iterative-deepening pass advances
  the generation. Stale entries lose replacement priority; a fresh strong
  entry can reject a poor colliding candidate. Key, reversible-history
  context and equal-horizon cutoff checks are unchanged. HashAge is
  disabled by default because replacement can alter selective search.
- **Adaptive UCI time management:** the soft target uses available clock
  divided by moves-to-go plus half of increment; the hard ceiling is
  capped at three times target and available time after reserve. Three
  or more stable iterations reduce the soft target by roughly 25%;
  changed best moves or score swings of at least 80 cp can double it.
  Both are bounded by the hard ceiling. The hard limit, node limit and
  external stop remain independent. An expired soft target never discards
  a completed iteration. AdaptiveTime=false restores Build 012 timing.
- **MoveOverhead:** optional time reserve in milliseconds (default 20).
  Fixed-depth, node-only and fixed-movetime behavior is unchanged.

The legacy evaluation API remains unchanged. The C++ API preserves
Build 006-compatible search defaults; exact board optimizations remain
always enabled. CLI/UCI defaults enable Continuation, MateSafety and
FastPicker alongside Build 011 features. AdaptiveTime defaults on in
UCI clock mode only. Singular, LatePrune, QPrune, Futility and HashAge
are experimental and disabled by default.

```cpp
renzy::chess::SearchLimits limits;
limits.depth = 7;
limits.advanced = true;
limits.draw_rules = true;
limits.see_ordering = true;
limits.aspiration = true;
limits.null_move = true;
limits.clustered_hash = true;
limits.adaptive_lmr = true;
limits.positional = true;
limits.pawn_slots = 4096;
limits.endgame = true;
limits.continuation = true;
limits.mate_safety = true;
limits.fast_picker = true;
auto result = renzy::chess::search(position, limits);
```

Pass chronological `limits.prior_keys` for positions before the root
using `Position::repetition_key()`. The evaluation weights are available
through `limits.endgame_weights`. Endgame search features require
positional mode.

```text
rce search DEPTH [FEN|startpos] [seed] [nodes] [qdepth] [hashMiB] [optimized:0|1] [advanced:0|1] [modern:0|1] [speed:0|1] [futility:0|1] [positional:0|1] [pawnSlots] [endgame:0|1] [continuation:0|1] [singular:0|1] [latePrune:0|1] [qPrune:0|1] [mateSafety:0|1] [fastPicker:0|1] [hashAge:0|1]
rce perft|divide DEPTH [FEN]
rce eval [FEN] [positional:0|1] [endgame:0|1]
rce kpk FEN
```

Build 012-compatible search: final flags
`1 1 1 1 0 1 4096 1 1 0 0 0 1 0 0`; in UCI turn FastPicker and
AdaptiveTime off, leaving experimental flags off. Build 011-compatible
also disables Continuation and MateSafety. Build 010-compatible also
disables Endgame. Build 009-compatible also disables Positional.
For API timed searches set time_limit to the hard ceiling and
soft_time_limit to an optional target no greater than the hard ceiling.
These preserve search semantics, not wall-clock performance.
Depth 1–12, quiescence 0–12, hash 0–64 MiB, pawn cache 0–16,384 slots.
Perft/divide 0–8. CLI default node cap 1,000,000; UCI has no node cap
unless requested.

### KPK verification

```sh
./build/kpk_generate build/kpk_data.regenerated.inc
cmp src/kpk_data.inc build/kpk_data.regenerated.inc
./build/rce_endgame_tests
./build/rce kpk "8/8/4k3/8/4K3/4P3/8/8 w - - 0 1"
```

The generator is original C++17 code. It solves the finite-state game
with both sides' optimal play, including capture, stalemate and safe
queen/rook promotion. The test independently uses the engine's full
legal-move generator to verify win/draw and conversion-distance equations
for all legal canonical positions, with additional symmetry and search
tests. Conversion distance is not distance to mate. The bitbase itself
does not account for clocks or repetition history.

## Benchmark

```sh
python3 tools/benchmark.py --runs 3 --hash-age
python3 tools/benchmark.py --baseline /path/to/build012/rce --runs 3 --hash-age
./build/rce_match time 12 120 90 12 all default
./build/rce_match nodes 5000 120 90 12 all experimental
python3 tools/time_benchmark.py --baseline /path/to/build012/rce --runs 3
```

The fixed-depth script compares actual Build 012 with the new default
and optional age-aware hash. Compatibility uses the old picker and
hash policy. The nine performance fixtures include a depth-nine rook
ending. The timed tournament compares old and new pickers with equal
hard deadlines; the fixed-node experimental tournament also enables
HashAge. The clock study measures identical UCI clock commands across
Build 012 and both Build 013 time allocation modes. It measures
host pipe/scheduling overhead in addition to engine runtime.

Measured nine performance fixtures (five runs per configuration,
summed median search time):

| Configuration | Nodes | Seconds | Basic tactics | KPK |
|---|---:|---:|---:|---:|
| Build 012 | 1,468,421 | 2.166304 | 5/5 | 6/6 |
| Build 013 default | 1,468,421 | 2.004680 | 5/5 | 6/6 |
| Build 013 HashAge | 1,354,565 | 1.773275 | 5/5 | 6/6 |

Default 013 preserves moves, scores, nodes and completed depth across
all 22 fixtures, with 7.46% less summed median host time on the nine
performance fixtures. HashAge reduced nodes by 7.75% on these fixtures,
but altered the search tree and remains experimentally gated.
The two historical shallow-quiescence reference differences persist.

| Paired tournament (32 games each) | 013 wins | Losses | Draws | Unfinished |
|---|---:|---:|---:|---:|
| Default, 12 ms/move | 6 | 7 | 13 | 6 |
| HashAge, 5000 nodes/move | 9 | 9 | 10 | 4 |

Both use a 120-ply cap; asymmetric conversion positions are paired by
color. No illegal moves. Unfinished games are not draws.

UCI clock study: three positions, three clock regimes, three repeats
per engine/mode (81 searches). Median elapsed milliseconds:

| Engine / mode | 100 ms remaining | 1500 ms remaining | 1000 ms + 100 ms increment |
|---|---:|---:|---:|
| 012 | 3.257 | 50.330 | 100.374 |
| 013 legacy clock | 3.224 | 50.288 | 100.364 |
| 013 adaptive clock | 4.358 | 84.907 | 254.972 |

No measured elapsed time exceeded the remaining clock. Adaptive mode
used more time on these clock settings and achieved higher average
completed depths; this is not a time-matched performance or strength
comparison. Very fast clocks and scheduling still require device tests.
See the CSV files and verification report in benchmarks/.

## Limitations

- Exact theoretical results cover KPK only. Larger endgames use
  heuristic evaluation.
- Age-aware hash, singular extensions and both pruning experiments
  remain optional; selective-search results can differ.
- Soft/hard time handling is best effort. Scheduler stalls, setup,
  protocol overhead and system load can overshoot the intended deadline.
- Search depth remains capped at 12. No calibrated Elo or general
  playing-strength improvement is established.
- Android ARM64 cross-build and physical device execution remain
  unverified: CMake and NDK were unavailable on the test host.
- No opening book, NNUE, larger endgame tablebases, persistent hash,
  pondering, MultiPV, multithreaded search or JNI.

**KISSBNTM — Keep It Simple, Stupid, But Not Too Much.**
