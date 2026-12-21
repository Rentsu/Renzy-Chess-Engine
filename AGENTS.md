# AGENTS.md

## Scope

- Standalone offline C++17 chess engine; no application UI, APK, external chess library, NNUE network or runtime dependency unless the owner explicitly changes scope.
- Keep desktop builds portable; Android target is arm64-v8a only. Preserve the UCI executable interface and existing callers. Renzy Arcade integration is a separate task.
- Follow KISSBNTM: clear modules, minimal dependencies, readable formatting and measurable improvements.

## Engine correctness

- Preserve legal move generation, FEN, perft, castling, promotions, en passant, draw adjudication and mate precedence.
- Preserve UCI responsiveness, legal fallback moves, cancellation and last-completed-iteration semantics under interrupts, time and node limits.
- Do not present selective search as exhaustive or estimate Elo without an adequately controlled match. Compare search changes against a pinned baseline using identical limits, positions and repeatable seeds where applicable.
- Keep experimental heuristics opt-in until regression and benchmark evidence supports changing defaults. Test transposition-table bounds and history-dependent draw context.

## Build and delivery

- Inspect README, current build scripts and CI before editing. Run `./build.sh`, CMake/CTest as applicable, perft and UCI regression checks; verify the Android ARM64 build when changing native code.
- Do not publish APKs or invent supported platforms. Distinguish host tests, cross-compilation and physical-device validation.
- Follow direct-to-main workflow when authorized; inspect head, preserve unrelated changes, commit descriptively and check Actions. Link actual results and artifacts; disclose untested behavior.
