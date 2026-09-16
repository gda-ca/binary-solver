// binary-solver: shared includes.
//
// The solver is organised as small header-only modules (all code is in one translation unit, exactly as in the
// original single-file version; the split is for readability only):
//   model.hpp       -- the equation system: text format, parsing, the sparse Model
//   properties.hpp  -- classifier systems compiled into cheap per-solution checks
//   cli.hpp         -- command-line options
//   search.hpp      -- the search state: assignment, propagation, undo
//   output.hpp      -- per-thread output buffers, the CPM1 file, the JSON metadata
//   solve_omp_opt.cpp -- the depth-first enumeration (sequential + OpenMP tasks) and main()
#pragma once
#include <omp.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>
