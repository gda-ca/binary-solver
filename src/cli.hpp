// Command-line options.
//
//   solve_omp_opt --base-property BASE.txt [--property name=PATH]... [--threads N] [--spawn-depth D]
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
    int spawn_depth = 8;
    uint64_t report_every = 1000000;
    bool count_only = false;
    bool write_nonzero_masks_only = false;
    std::string out_file;
    std::string metadata_file;
};

static std::string default_metadata_path(const std::string& out_file) {
    std::filesystem::path path(out_file);
    path.replace_extension(".json");
    return path.string();
}

static PropertyInput parse_property_input(const std::string& spec) {
    auto pos = spec.find('=');
    PropertyInput input;
    if (pos == std::string::npos) {
        input.path = spec;
        input.name = std::filesystem::path(spec).stem().string();
    } else {
        input.name = spec.substr(0, pos);
        input.path = spec.substr(pos + 1);
    }
    if (input.path.empty()) throw std::runtime_error("Bad --property specification: " + spec);
    if (input.name.empty()) input.name = std::filesystem::path(input.path).stem().string();
    return input;
}

static Options parse_args(int argc, char** argv) {
    Options opt;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--base-property" && i + 1 < argc) {
            opt.base_property = argv[++i];
        } else if (a == "--property" && i + 1 < argc) {
            opt.properties.push_back(parse_property_input(argv[++i]));
        } else if (a == "--threads" && i + 1 < argc) {
            opt.threads = std::max(1, std::stoi(argv[++i]));
        } else if (a == "--spawn-depth" && i + 1 < argc) {
            opt.spawn_depth = std::max(0, std::stoi(argv[++i]));
        } else if (a == "--report-every" && i + 1 < argc) {
            opt.report_every = std::max<uint64_t>(1, std::stoull(argv[++i]));
        } else if (a == "--count-only") {
            opt.count_only = true;
        } else if (a == "--write-nonzero-masks-only") {
            opt.write_nonzero_masks_only = true;
        } else if (a == "--out-file" && i + 1 < argc) {
            opt.out_file = argv[++i];
        } else if (a == "--metadata-file" && i + 1 < argc) {
            opt.metadata_file = argv[++i];
        } else if (!a.empty() && a[0] != '-' && opt.base_property.empty()) {
            opt.base_property = a;
        } else {
            throw std::runtime_error(
                "Usage:\n"
                "  solve_omp_opt --base-property BASE.txt [--property name=PATH]...\n"
                "                [--threads N] [--spawn-depth D] [--report-every K]\n"
                "                [--count-only] [--out-file results.bin]\n"
                "                [--write-nonzero-masks-only]\n"
                "                [--metadata-file results.json]\n"
                "\n"
                "The first positional argument may also be used as --base-property."
            );
        }
    }

    if (opt.base_property.empty()) {
        throw std::runtime_error("Missing --base-property");
    }
    if (opt.properties.size() > 64) {
        throw std::runtime_error("At most 64 additional properties are supported");
    }
    if (!opt.out_file.empty() && opt.metadata_file.empty()) {
        opt.metadata_file = default_metadata_path(opt.out_file);
    }
    return opt;
}
