// Command-line options.
//
//   solve_omp_opt --base-property BASE.txt [--property name=PATH]... [--threads N] [--task-backlog T]
//                 [--report-every K] [--count-only] [--out-file results.bin] [--metadata-file results.json]
//                 [--write-nonzero-masks-only]
// The first positional argument may be used instead of --base-property.  A property given without "name=" is named
// after the file stem.  Without --metadata-file the metadata goes next to the output file with the extension .json.
#pragma once
#include "common.hpp"
#include "properties.hpp"

struct Options {
    std::string base_property;
    std::vector<PropertyInput> properties;
    int threads = std::max(1u, std::thread::hardware_concurrency());
    int task_backlog = 0;   // 0: 4 per thread
    uint64_t report_every = 1000000;
    bool count_only = false;
    bool write_nonzero_masks_only = false;
    std::string out_file;
    std::string metadata_file;
};

inline const char* usage_text() {
    return "Usage:\n"
           "  solve_omp_opt --base-property BASE.txt [--property name=PATH]...\n"
           "                [--threads N] [--task-backlog T] [--report-every K]\n"
           "                [--count-only] [--out-file results.bin]\n"
           "                [--write-nonzero-masks-only]\n"
           "                [--metadata-file results.json]\n"
           "\n"
           "Enumerates every Boolean solution of the base system and classifies it against the additional\n"
           "properties (bit i of a solution's mask = property i holds).  The first positional argument may be used\n"
           "instead of --base-property.  Without --out-file (or with --count-only) nothing but counts is produced.\n"
           "--task-backlog T: a subtree becomes an OpenMP task while fewer than T tasks are waiting or running\n"
           "(default 4 per thread).\n";
}

inline std::string default_metadata_path(const std::string& out_file) {
    std::filesystem::path path(out_file);
    path.replace_extension(".json");
    return path.string();
}

inline PropertyInput parse_property_input(const std::string& spec) {
    const auto pos = spec.find('=');
    PropertyInput input;
    if (pos == std::string::npos) {
        input.path = spec;
    } else {
        input.name = spec.substr(0, pos);
        input.path = spec.substr(pos + 1);
    }
    if (input.path.empty()) throw std::runtime_error("Bad --property specification: " + spec);
    if (input.name.empty()) input.name = std::filesystem::path(input.path).stem().string();
    return input;
}

inline Options parse_args(int argc, char** argv) {
    Options opt;
    auto value_of = [&](int& i, const std::string& flag) -> std::string {
        if (i + 1 >= argc) throw std::runtime_error(flag + " needs a value\n\n" + usage_text());
        return argv[++i];
    };
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--help" || a == "-h") {
            std::cout << usage_text();
            std::exit(0);
        } else if (a == "--base-property") {
            opt.base_property = value_of(i, a);
        } else if (a == "--property") {
            opt.properties.push_back(parse_property_input(value_of(i, a)));
        } else if (a == "--threads") {
            opt.threads = std::max(1, std::stoi(value_of(i, a)));
        } else if (a == "--task-backlog") {
            opt.task_backlog = std::max(1, std::stoi(value_of(i, a)));
        } else if (a == "--report-every") {
            opt.report_every = std::max<uint64_t>(1, std::stoull(value_of(i, a)));
        } else if (a == "--count-only") {
            opt.count_only = true;
        } else if (a == "--write-nonzero-masks-only") {
            opt.write_nonzero_masks_only = true;
        } else if (a == "--out-file") {
            opt.out_file = value_of(i, a);
        } else if (a == "--metadata-file") {
            opt.metadata_file = value_of(i, a);
        } else if (!a.empty() && a[0] != '-' && opt.base_property.empty()) {
            opt.base_property = a;
        } else {
            throw std::runtime_error("Unknown argument: " + a + "\n\n" + usage_text());
        }
    }
    if (opt.base_property.empty()) throw std::runtime_error(std::string("Missing --base-property\n\n") + usage_text());
    if (opt.properties.size() > 64) throw std::runtime_error("At most 64 additional properties are supported");
    if (!opt.out_file.empty() && opt.metadata_file.empty()) opt.metadata_file = default_metadata_path(opt.out_file);
    return opt;
}
