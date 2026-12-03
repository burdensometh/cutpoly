cmake_minimum_required(VERSION 3.20)
project(cutpoly VERSION 0.1.0 LANGUAGES CXX)

option(CUTPOLY_BUILD_TESTS "Build CutPoly native tests" ON)
option(CUTPOLY_ENABLE_SANITIZERS "Enable address and undefined sanitizers" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(cutpoly_lib
  src/geometry/rational.cpp
  src/geometry/predicates.cpp
  src/noding/noder.cpp
  src/classify/fill.cpp
  src/topology/overlay.cpp
  src/topology/witness.cpp
  src/normalize/normalize.cpp
  src/verify/verifier.cpp
  src/verify/grid_oracle.cpp
  src/protocol/json.cpp
  src/protocol/snapshot.cpp
  src/engine.cpp
)
target_include_directories(cutpoly_lib PUBLIC include PRIVATE src)
target_compile_options(cutpoly_lib PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)

if(CUTPOLY_ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(cutpoly_lib PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
  target_link_options(cutpoly_lib PRIVATE -fsanitize=address,undefined)
endif()

add_executable(cutpoly src/cli/main.cpp)
target_link_libraries(cutpoly PRIVATE cutpoly_lib)

if(CUTPOLY_BUILD_TESTS)
  enable_testing()
  add_executable(cutpoly_tests tests/test_main.cpp)
  target_link_libraries(cutpoly_tests PRIVATE cutpoly_lib)
  target_include_directories(cutpoly_tests PRIVATE src)
  add_test(NAME cutpoly_native COMMAND cutpoly_tests)
  add_test(NAME cutpoly_witness_cli
    COMMAND bash ${CMAKE_SOURCE_DIR}/tests/witness_cli_check.sh
            $<TARGET_FILE:cutpoly> ${CMAKE_SOURCE_DIR})
endif()

install(TARGETS cutpoly cutpoly_lib)
install(DIRECTORY include/ DESTINATION include)
