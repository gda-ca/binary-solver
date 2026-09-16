#!/bin/bash
# Build wrapper for the solver.
#
# Usage (from the repo root):
#   ./build.sh src/solve_omp_opt            # builds src/solve_omp_opt.cpp -> src/solve_omp_opt
#   CXX=g++-16 ./build.sh src/solve_omp_opt # with a GCC (Homebrew gcc on macOS, or any g++ on Linux)
#
# The argument is the output path WITHOUT the .cpp suffix; "$1.cpp" must exist.  Extra flags go in CXXFLAGS.
#
# Requirements: a C++23 compiler with OpenMP.  On macOS the default is Apple clang with Homebrew libomp
# (brew install libomp); with CXX set to a g++ (brew install gcc) GCC's own libgomp is used.  On Linux the default is
# g++ -fopenmp.
set -e

OS="$(uname -s)"
TARGET="$1"

if [[ -z "$TARGET" ]]; then
    echo "Usage: $0 <target-without-.cpp> (e.g. src/solve_omp_opt)"
    exit 1
fi
if [[ ! -f "$TARGET.cpp" ]]; then
    echo "Error: $TARGET.cpp not found"
    exit 1
fi

echo "Building $TARGET.cpp -> $TARGET"
if [[ -n "$CXX" && "$CXX" == *g++* ]]; then
    "$CXX" "$TARGET.cpp" -fopenmp -O3 -march=native --std=gnu++23 -Wall $CXXFLAGS -o "$TARGET"
elif [[ "$OS" == "Linux" ]]; then
    "${CXX:-g++}" "$TARGET.cpp" -fopenmp -O3 -march=native --std=gnu++23 -Wall $CXXFLAGS -o "$TARGET"
elif [[ "$OS" == "Darwin" ]]; then
    "${CXX:-c++}" -Xclang -fopenmp \
        -L/opt/homebrew/opt/libomp/lib -I/opt/homebrew/opt/libomp/include -lomp \
        "$TARGET.cpp" -Wall -O3 -march=native --std=gnu++23 $CXXFLAGS -o "$TARGET"
else
    echo "System not supported"
    exit 1
fi
echo "OK"
