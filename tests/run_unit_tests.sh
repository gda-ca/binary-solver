#!/bin/sh
# Build and run the C++ unit tests (same compiler selection as build.sh: CXX=g++-16 for GCC).
set -e
cd "$(dirname "$0")/.."
OS="$(uname -s)"
case "${CXX:-}" in
    *g++*) "$CXX" tests/unit_tests.cpp -fopenmp -O1 --std=gnu++23 -Wall -o tests/unit_tests ;;
    *) if [ "$OS" = "Darwin" ]; then
           "${CXX:-c++}" -Xclang -fopenmp -L/opt/homebrew/opt/libomp/lib -I/opt/homebrew/opt/libomp/include -lomp tests/unit_tests.cpp -Wall -O1 --std=gnu++23 -o tests/unit_tests
       else
           "${CXX:-g++}" tests/unit_tests.cpp -fopenmp -O1 --std=gnu++23 -Wall -o tests/unit_tests
       fi ;;
esac
tests/unit_tests
