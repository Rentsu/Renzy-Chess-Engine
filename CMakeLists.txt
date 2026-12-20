cmake_minimum_required(VERSION 3.16)
project(RenzyChessEngine VERSION 0.13.0 LANGUAGES CXX)

# Android distribution is ARM64-only. Host testing remains portable.
if(ANDROID AND NOT ANDROID_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "Renzy Android builds require arm64-v8a")
endif()

add_library(renzy_chess src/chess.cpp src/search.cpp src/evaluation.cpp src/endgame.cpp)
target_include_directories(renzy_chess PUBLIC include)
target_compile_features(renzy_chess PUBLIC cxx_std_17)
set_target_properties(renzy_chess PROPERTIES CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
add_executable(rce src/main.cpp src/uci.cpp)
target_link_libraries(rce PRIVATE renzy_chess Threads::Threads)

enable_testing()
add_executable(rce_tests tests/chess_tests.cpp)
target_link_libraries(rce_tests PRIVATE renzy_chess)
add_test(NAME chess_core COMMAND rce_tests)

add_executable(rce_search_tests tests/search_tests.cpp)
target_link_libraries(rce_search_tests PRIVATE renzy_chess)
add_test(NAME chess_search COMMAND rce_search_tests)

add_executable(rce_hash_tests tests/hash_tests.cpp)
target_link_libraries(rce_hash_tests PRIVATE renzy_chess)
add_test(NAME chess_hash COMMAND rce_hash_tests)

add_executable(rce_evaluation_tests tests/evaluation_tests.cpp)
target_link_libraries(rce_evaluation_tests PRIVATE renzy_chess)
add_test(NAME chess_evaluation COMMAND rce_evaluation_tests)

add_executable(rce_optimization_tests tests/optimization_tests.cpp)
target_link_libraries(rce_optimization_tests PRIVATE renzy_chess)
add_test(NAME chess_optimization COMMAND rce_optimization_tests)

add_executable(rce_advanced_tests tests/advanced_tests.cpp)
target_link_libraries(rce_advanced_tests PRIVATE renzy_chess)
add_test(NAME chess_advanced COMMAND rce_advanced_tests)

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND AND NOT CMAKE_CROSSCOMPILING)
    add_test(NAME chess_uci COMMAND ${Python3_EXECUTABLE}
             ${CMAKE_CURRENT_SOURCE_DIR}/tests/uci_tests.py $<TARGET_FILE:rce>)
endif()

add_executable(rce_modern_tests tests/modern_tests.cpp)
target_link_libraries(rce_modern_tests PRIVATE renzy_chess)
add_test(NAME chess_modern COMMAND rce_modern_tests)

add_executable(rce_match tools/match.cpp)
target_link_libraries(rce_match PRIVATE renzy_chess)

add_executable(rce_performance_tests tests/performance_tests.cpp)
target_link_libraries(rce_performance_tests PRIVATE renzy_chess)
add_test(NAME chess_performance COMMAND rce_performance_tests)

add_executable(rce_positional_tests tests/positional_tests.cpp)
target_link_libraries(rce_positional_tests PRIVATE renzy_chess)
add_test(NAME chess_positional COMMAND rce_positional_tests)

add_executable(rce_endgame_tests tests/endgame_tests.cpp)
target_link_libraries(rce_endgame_tests PRIVATE renzy_chess)
add_test(NAME chess_endgame COMMAND rce_endgame_tests)

add_executable(kpk_generate tools/kpk_generate.cpp)
target_compile_features(kpk_generate PRIVATE cxx_std_17)

add_executable(rce_selective_tests tests/selective_tests.cpp)
target_link_libraries(rce_selective_tests PRIVATE renzy_chess)
add_test(NAME chess_selective COMMAND rce_selective_tests)

add_executable(rce_mobile_tests tests/mobile_tests.cpp)
target_link_libraries(rce_mobile_tests PRIVATE renzy_chess)
add_test(NAME chess_mobile COMMAND rce_mobile_tests)
