#!/usr/bin/env sh
set -eu

cd "$(dirname "$0")"
mkdir -p build
CXX=${CXX:-c++}
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude \
    src/chess.cpp src/search.cpp src/evaluation.cpp src/endgame.cpp src/main.cpp src/uci.cpp -pthread -o build/rce
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude \
    src/chess.cpp tests/chess_tests.cpp -o build/rce_tests
build/rce_tests
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude \
    src/chess.cpp src/search.cpp src/evaluation.cpp src/endgame.cpp tests/search_tests.cpp -o build/rce_search_tests
build/rce_search_tests
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude \
    src/chess.cpp src/search.cpp src/evaluation.cpp src/endgame.cpp tests/hash_tests.cpp -o build/rce_hash_tests
build/rce_hash_tests
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude \
    src/chess.cpp src/evaluation.cpp src/endgame.cpp tests/evaluation_tests.cpp \
    -o build/rce_evaluation_tests
build/rce_evaluation_tests
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude \
    src/chess.cpp src/search.cpp src/evaluation.cpp src/endgame.cpp tests/optimization_tests.cpp \
    -o build/rce_optimization_tests
build/rce_optimization_tests
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude \
    src/chess.cpp src/search.cpp src/evaluation.cpp src/endgame.cpp tests/advanced_tests.cpp \
    -o build/rce_advanced_tests
build/rce_advanced_tests
if command -v python3 >/dev/null 2>&1; then
    python3 tests/uci_tests.py build/rce
fi
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude \
    src/chess.cpp src/search.cpp src/evaluation.cpp src/endgame.cpp tests/modern_tests.cpp \
    -o build/rce_modern_tests
build/rce_modern_tests
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude \
    src/chess.cpp src/search.cpp src/evaluation.cpp src/endgame.cpp tools/match.cpp \
    -o build/rce_match
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude \
    src/chess.cpp src/search.cpp src/evaluation.cpp src/endgame.cpp tests/performance_tests.cpp \
    -o build/rce_performance_tests
build/rce_performance_tests
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude \
    src/chess.cpp src/search.cpp src/evaluation.cpp src/endgame.cpp tests/positional_tests.cpp \
    -o build/rce_positional_tests
build/rce_positional_tests
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic tools/kpk_generate.cpp -o build/kpk_generate
build/kpk_generate build/kpk_data.regenerated.inc
cmp src/kpk_data.inc build/kpk_data.regenerated.inc
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude \
    src/chess.cpp src/search.cpp src/evaluation.cpp src/endgame.cpp tests/endgame_tests.cpp \
    -o build/rce_endgame_tests
build/rce_endgame_tests
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude \
    src/chess.cpp src/search.cpp src/evaluation.cpp src/endgame.cpp tests/selective_tests.cpp \
    -o build/rce_selective_tests
build/rce_selective_tests
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude \
    src/chess.cpp src/search.cpp src/evaluation.cpp src/endgame.cpp tests/mobile_tests.cpp \
    -o build/rce_mobile_tests
build/rce_mobile_tests
