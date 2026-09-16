#!/bin/sh
# Build and run the C++ unit tests (same compiler flags as build.sh).
set -e
cd "$(dirname "$0")/.."
OS="$(uname -s)"
if [ "$OS" = "Darwin" ]; then
    c++ -Xclang -fopenmp -L/opt/homebrew/opt/libomp/lib -I/opt/homebrew/opt/libomp/include -lomp tests/unit_tests.cpp -Wall -Wno-unused-function -O1 --std=gnu++23 -o tests/unit_tests
else
    g++ tests/unit_tests.cpp -fopenmp -O1 --std=gnu++23 -Wall -o tests/unit_tests
fi
tests/unit_tests
