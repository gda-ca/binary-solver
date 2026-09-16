// Output: per-thread buffers and shards, the final CPM1 file, the JSON metadata.
//
// Every thread counts its solutions and their masks in thread-local storage (tls) and appends records to its own
// shard file "<out-file>.part.<tid>": mask_bytes bytes of mask (little-endian) followed by solution_bytes bytes of
// the solution packed as little-endian 64-bit words (bit v = x_{v+1}).  After the search the shards are concatenated
// behind a 32-byte header:
//   magic "CPM1", uint32 version=1, uint32 nvars, uint32 nproperties, uint32 mask_bytes, uint32 solution_bytes,
//   uint64 total_records.
// The metadata JSON (format "ca_property_mask_v1") records the base system, the compiled properties, the totals,
// the elapsed time, the count of solutions with each property and the count of every exact mask.
#pragma once
#include "common.hpp"
#include "model.hpp"
#include "properties.hpp"
#include "cli.hpp"
#include "search.hpp"

struct Runtime {
    bool write_output = false;
    bool write_nonzero_masks_only = false;
    uint64_t report_every = 1000000;
    int nvars = 0;
    std::size_t solution_bytes = 0;
    std::size_t mask_bytes = 0;
    std::size_t record_bytes = 0;
    std::string out_file;
    std::string metadata_file;
    std::vector<CompiledProperty> properties;
    std::vector<std::string> shard_files;
};

struct TLSData {
    uint64_t count = 0;
    uint64_t written = 0;
    uint64_t next = 1000000;
    std::chrono::steady_clock::time_point start;
    std::vector<uint64_t> pack;
    std::vector<char> io_buffer;
    std::unordered_map<uint64_t, uint64_t> mask_counts;
    std::ofstream shard;
};

static thread_local TLSData tls;

// Minimal JSON string escaping for the metadata file.
static std::string escape_json(const std::string& s) {
    std::ostringstream out;
    for (char ch : s) {
        switch (ch) {
            case '\\': out << "\\\\"; break;
            case '"': out << "\\\""; break;
            case '\n': out << "\\n"; break;
            case '\r': out << "\\r"; break;
            case '\t': out << "\\t"; break;
            default:
                if (static_cast<unsigned char>(ch) < 0x20) {
                    out << "\\u"
                        << std::hex << std::uppercase
                        << std::setw(4) << std::setfill('0')
                        << static_cast<int>(static_cast<unsigned char>(ch))
                        << std::dec << std::nouppercase;
                } else {
                    out << ch;
                }
        }
    }
    return out.str();
}

// Bit i of the mask = the i-th additional property holds for the complete assignment.
static uint64_t classify_solution(const WorkerState& state, const Runtime& rt) {
    uint64_t mask = 0;
    for (std::size_t i = 0; i < rt.properties.size(); ++i) {
        if (rt.properties[i].check(state.x)) mask |= (uint64_t(1) << i);
    }
    return mask;
}

static void flush_thread_output() {
    if (!tls.shard.is_open() || tls.io_buffer.empty()) return;
    tls.shard.write(tls.io_buffer.data(), static_cast<std::streamsize>(tls.io_buffer.size()));
    tls.io_buffer.clear();
}

static void append_mask_bytes(uint64_t mask, std::size_t mask_bytes) {
    for (std::size_t i = 0; i < mask_bytes; ++i) {
        tls.io_buffer.push_back(static_cast<char>((mask >> (8 * i)) & 0xFF));
    }
}

// Called for every complete solution: count it, classify it, buffer its record (unless --count-only or filtered by
// --write-nonzero-masks-only), print a progress line every --report-every solutions of this thread.
static void record_solution(const WorkerState& state, Runtime& rt) {
    ++tls.count;
    uint64_t mask = classify_solution(state, rt);
    ++tls.mask_counts[mask];

    bool should_write = rt.write_output && (!rt.write_nonzero_masks_only || mask != 0);
    if (should_write) {
        ++tls.written;
        std::fill(tls.pack.begin(), tls.pack.end(), 0);
        for (int v = 0; v < state.M->nvars; ++v) {
            if (state.x[v] == 1) tls.pack[v >> 6] |= (uint64_t(1) << (v & 63));
        }
        append_mask_bytes(mask, rt.mask_bytes);
        const char* bytes = reinterpret_cast<const char*>(tls.pack.data());
        tls.io_buffer.insert(tls.io_buffer.end(), bytes, bytes + rt.solution_bytes);
        if (tls.io_buffer.size() >= 1 << 20) flush_thread_output();
    }

    if (tls.count >= tls.next) {
        auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - tls.start).count();
        std::cerr << "[thread " << omp_get_thread_num() << "] count=" << tls.count
                  << " rate=" << (elapsed > 0 ? tls.count / elapsed : 0.0) << " sol/s" << std::endl;
        tls.next += rt.report_every;
    }
}

struct OutputHeader {
    char magic[4];
    uint32_t version;
    uint32_t nvars;
    uint32_t nproperties;
    uint32_t mask_bytes;
    uint32_t solution_bytes;
    uint64_t total_records;
};

// Write the CPM1 header and concatenate the per-thread shards into the output file (the shards are deleted).
static void write_final_output(const Runtime& rt, uint64_t total_records) {
    if (!rt.write_output) return;

    std::filesystem::path out_path(rt.out_file);
    if (!out_path.parent_path().empty()) {
        std::filesystem::create_directories(out_path.parent_path());
    }

    std::ofstream out(rt.out_file, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("Cannot open output file: " + rt.out_file);

    OutputHeader header{{'C', 'P', 'M', '1'},
                        1u,
                        static_cast<uint32_t>(rt.nvars),
                        static_cast<uint32_t>(rt.properties.size()),
                        static_cast<uint32_t>(rt.mask_bytes),
                        static_cast<uint32_t>(rt.solution_bytes),
                        total_records};
    out.write(reinterpret_cast<const char*>(&header), sizeof(header));

    std::vector<char> buffer(1 << 20);
    for (const auto& shard : rt.shard_files) {
        std::ifstream in(shard, std::ios::binary);
        if (!in) throw std::runtime_error("Cannot open shard file: " + shard);
        while (in) {
            in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            std::streamsize got = in.gcount();
            if (got > 0) out.write(buffer.data(), got);
        }
        in.close();
        std::filesystem::remove(shard);
    }
}

// Per-property counts from the counts of exact masks.
static std::vector<uint64_t> compute_property_counts(
    const std::vector<CompiledProperty>& properties,
    const std::unordered_map<uint64_t, uint64_t>& exact_counts
) {
    std::vector<uint64_t> counts(properties.size(), 0);
    for (const auto& kv : exact_counts) {
        uint64_t mask = kv.first;
        uint64_t count = kv.second;
        for (std::size_t i = 0; i < properties.size(); ++i) {
            if (mask & (uint64_t(1) << i)) counts[i] += count;
        }
    }
    return counts;
}

static void write_metadata_json(
    const Options& opt,
    const Model& base,
    const Runtime& rt,
    uint64_t total_solutions,
    uint64_t written_solutions,
    double elapsed_seconds,
    const std::unordered_map<uint64_t, uint64_t>& exact_counts
) {
    if (opt.metadata_file.empty()) return;

    std::ofstream out(opt.metadata_file, std::ios::trunc);
    if (!out) throw std::runtime_error("Cannot open metadata file: " + opt.metadata_file);

    auto property_counts = compute_property_counts(rt.properties, exact_counts);
    std::vector<std::pair<uint64_t, uint64_t>> exact_sorted(exact_counts.begin(), exact_counts.end());
    std::sort(exact_sorted.begin(), exact_sorted.end());

    out << "{\n";
    out << "  \"format\": \"ca_property_mask_v1\",\n";
    out << "  \"base_property\": {\n";
    out << "    \"path\": \"" << escape_json(opt.base_property) << "\",\n";
    out << "    \"nvars\": " << base.nvars << ",\n";
    out << "    \"nrows\": " << base.nrows << "\n";
    out << "  },\n";
    out << "  \"additional_properties\": [\n";
    for (std::size_t i = 0; i < rt.properties.size(); ++i) {
        const auto& prop = rt.properties[i];
        out << "    {\n";
        out << "      \"bit\": " << i << ",\n";
        out << "      \"name\": \"" << escape_json(prop.name) << "\",\n";
        out << "      \"path\": \"" << escape_json(prop.path) << "\",\n";
        out << "      \"nrows\": " << prop.nrows << ",\n";
        out << "      \"fixed_checks\": " << prop.fixed_checks.size() << ",\n";
        out << "      \"relation_checks\": " << prop.relation_checks.size() << ",\n";
        out << "      \"implication_checks\": " << prop.implication_checks.size() << ",\n";
        out << "      \"generic_rows\": " << prop.generic_rows.size() << "\n";
        out << "    }" << (i + 1 == rt.properties.size() ? "\n" : ",\n");
    }
    out << "  ],\n";
    out << "  \"mask_bits_are_little_endian\": true,\n";
    out << "  \"mask_bytes_per_record\": " << rt.mask_bytes << ",\n";
    out << "  \"solution_bytes_per_record\": " << rt.solution_bytes << ",\n";
    out << "  \"write_nonzero_masks_only\": " << (rt.write_nonzero_masks_only ? "true" : "false") << ",\n";
    out << "  \"total_base_solutions\": " << total_solutions << ",\n";
    out << "  \"written_solution_records\": " << written_solutions << ",\n";
    out << "  \"elapsed_seconds\": " << elapsed_seconds << ",\n";
    out << "  \"property_counts\": [\n";
    for (std::size_t i = 0; i < rt.properties.size(); ++i) {
        out << "    {\n";
        out << "      \"bit\": " << i << ",\n";
        out << "      \"name\": \"" << escape_json(rt.properties[i].name) << "\",\n";
        out << "      \"count\": " << property_counts[i] << "\n";
        out << "    }" << (i + 1 == rt.properties.size() ? "\n" : ",\n");
    }
    out << "  ],\n";
    out << "  \"exact_mask_counts\": [\n";
    for (std::size_t i = 0; i < exact_sorted.size(); ++i) {
        uint64_t mask = exact_sorted[i].first;
        uint64_t count = exact_sorted[i].second;
        out << "    {\n";
        out << "      \"mask\": " << mask << ",\n";
        out << "      \"mask_hex\": \"0x" << std::hex << mask << std::dec << "\",\n";
        out << "      \"count\": " << count << "\n";
        out << "    }" << (i + 1 == exact_sorted.size() ? "\n" : ",\n");
    }
    out << "  ]\n";
    out << "}\n";
}
