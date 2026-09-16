// binary-solver: shared includes and the one type used by every module.
//
// The solver is organised as small header-only modules compiled into a single translation unit:
//   model.hpp       -- the equation system: text grammar, parsing, the Model
//   search.hpp      -- SearchSystem (the read-only search form of a Model) and WorkerState (assignment,
//                      propagation, undo)
//   properties.hpp  -- classifier systems compiled into cheap per-solution checks
//   cli.hpp         -- command-line options
//   output.hpp      -- per-thread counters and buffers, the CPM1 file, the JSON metadata
//   solve_omp_opt.cpp -- the depth-first enumeration (sequential + OpenMP tasks) and main()
#pragma once
#include <omp.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

// A variable together with a value: x_{var+1} = value (variables are 0-based internally, 1-based in text).
struct Literal {
    int var = 0;
    int value = 0;
    friend bool operator==(const Literal&, const Literal&) = default;
};
