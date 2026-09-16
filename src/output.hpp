// Output: per-thread counters and buffers, the final CPM1 file, the JSON metadata.
//
// Every thread counts its solutions and their masks in its own ThreadOutput and appends records to its own shard
// file "<out-file>.part.<tid>": mask_bytes bytes of mask (little-endian) followed by solution_bytes bytes of the
// solution packed as little-endian 64-bit words (bit v = x_{v+1}).  After the search the shards are concatenated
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

// What one thread accumulates.  Over-aligned so that the counters of different threads never share a cache line.
struct alignas(128) ThreadOutput {
    uint64_t count = 0;                 // solutions seen by this thread
    uint64_t written = 0;               // records written by this thread
    uint64_t next_report = 0;           // print a progress line when count reaches this
    std::chrono::steady_clock::time_point start;
    std::unordered_map<uint64_t, uint64_t> mask_counts;
    uint64_t last_mask = 0;             // one-entry cache in front of mask_counts (masks repeat a lot)
    uint64_t* last_count = nullptr;
    std::vector<uint64_t> packed;       // scratch: the current solution as 64-bit words
    std::vector<char> buffer;           // records not yet written to the shard
    std::string shard_path;             // empty until the shard is opened (lazily, at the first write)
    std::ofstream shard;

    void count_mask(uint64_t mask) {
        if (last_count == nullptr || mask != last_mask) {
            last_mask = mask;
            last_count = &mask_counts[mask];   // pointers into an unordered_map stay valid
        }
        ++*last_count;
    }
};

struct Runtime {
    bool write_output = false;
    bool write_nonzero_masks_only = false;
    uint64_t report_every = 1000000;
    int nvars = 0;
    std::size_t solution_bytes = 0;
    std::size_t mask_bytes = 0;
    std::string out_file;
    std::string metadata_file;
    std::vector<CompiledProperty> properties;
    std::vector<ThreadOutput> threads;   // indexed by the OpenMP thread number

    static constexpr std::size_t buffer_flush_bytes = std::size_t(1) << 20;

    std::string shard_path(int tid) const { return out_file + ".part." + std::to_string(tid); }
};

// Bit i of the mask = the i-th additional property holds for the complete assignment.
inline uint64_t classify(const std::vector<signed char>& x, const std::vector<CompiledProperty>& properties) {
    uint64_t mask = 0;
    for (std::size_t i = 0; i < properties.size(); ++i) {
        if (properties[i].check(x)) mask |= uint64_t(1) << i;
    }
    return mask;
}

inline void flush(ThreadOutput& out, const Runtime& rt, int tid) {
    if (out.buffer.empty()) return;
    if (!out.shard.is_open()) {
        out.shard_path = rt.shard_path(tid);
        out.shard.open(out.shard_path, std::ios::binary | std::ios::trunc);
        if (!out.shard) throw std::runtime_error("Cannot open shard file " + out.shard_path);
    }
    out.shard.write(out.buffer.data(), static_cast<std::streamsize>(out.buffer.size()));
    if (!out.shard) throw std::runtime_error("Write error on shard file " + out.shard_path);
    out.buffer.clear();
}

// Called for every complete solution: count it, classify it, buffer its record (unless --count-only or filtered
// out by --write-nonzero-masks-only), print a progress line every --report-every solutions of this thread.
inline void record_solution(const WorkerState& state, Runtime& rt, ThreadOutput& out, int tid) {
    ++out.count;
    const uint64_t mask = classify(state.x, rt.properties);
    out.count_mask(mask);

    if (rt.write_output && (!rt.write_nonzero_masks_only || mask != 0)) {
        ++out.written;
        for (std::size_t i = 0; i < rt.mask_bytes; ++i) out.buffer.push_back(static_cast<char>((mask >> (8 * i)) & 0xFF));
        std::fill(out.packed.begin(), out.packed.end(), 0);
        for (int v = 0; v < rt.nvars; ++v) {
            if (state.x[v] == 1) out.packed[v >> 6] |= uint64_t(1) << (v & 63);
        }
        const char* bytes = reinterpret_cast<const char*>(out.packed.data());
        out.buffer.insert(out.buffer.end(), bytes, bytes + rt.solution_bytes);
        if (out.buffer.size() >= Runtime::buffer_flush_bytes) flush(out, rt, tid);
    }

    if (out.count >= out.next_report) {
        const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - out.start).count();
        std::cerr << "[thread " << tid << "] count=" << out.count
                  << " rate=" << (elapsed > 0 ? out.count / elapsed : 0.0) << " sol/s" << std::endl;
        out.next_report += rt.report_every;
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
static_assert(sizeof(OutputHeader) == 32);

// Write the CPM1 header and concatenate the shards of the threads that wrote any (the shards are deleted).
inline void write_final_output(const Runtime& rt, uint64_t total_records) {
    std::filesystem::path out_path(rt.out_file);
    if (!out_path.parent_path().empty()) std::filesystem::create_directories(out_path.parent_path());
    std::ofstream out(rt.out_file, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("Cannot open output file: " + rt.out_file);

    OutputHeader header{{'C', 'P', 'M', '1'}, 1u, static_cast<uint32_t>(rt.nvars),
                        static_cast<uint32_t>(rt.properties.size()), static_cast<uint32_t>(rt.mask_bytes),
                        static_cast<uint32_t>(rt.solution_bytes), total_records};
    out.write(reinterpret_cast<const char*>(&header), sizeof(header));

    std::vector<char> buffer(Runtime::buffer_flush_bytes);
    for (const ThreadOutput& thread : rt.threads) {
        if (thread.shard_path.empty()) continue;
        std::ifstream in(thread.shard_path, std::ios::binary);
        if (!in) throw std::runtime_error("Cannot open shard file: " + thread.shard_path);
        while (in) {
            in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            const std::streamsize got = in.gcount();
            if (got > 0) out.write(buffer.data(), got);
        }
        in.close();
        std::filesystem::remove(thread.shard_path);
    }
    if (!out) throw std::runtime_error("Write error on output file: " + rt.out_file);
}

// Sum of the per-thread mask counts.
inline std::map<uint64_t, uint64_t> total_mask_counts(const std::vector<ThreadOutput>& threads) {
    std::map<uint64_t, uint64_t> totals;
    for (const ThreadOutput& thread : threads) {
        for (const auto& [mask, count] : thread.mask_counts) totals[mask] += count;
    }
    return totals;
}

// Per-property counts from the counts of exact masks.
inline std::vector<uint64_t> property_counts(std::size_t nproperties, const std::map<uint64_t, uint64_t>& mask_counts) {
    std::vector<uint64_t> counts(nproperties, 0);
    for (const auto& [mask, count] : mask_counts) {
        for (std::size_t i = 0; i < nproperties; ++i) {
            if (mask & (uint64_t(1) << i)) counts[i] += count;
        }
    }
    return counts;
}

// Minimal JSON string escaping for the metadata file.
inline std::string escape_json(const std::string& s) {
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
                    out << "\\u" << std::hex << std::uppercase << std::setw(4) << std::setfill('0')
                        << static_cast<int>(static_cast<unsigned char>(ch)) << std::dec << std::nouppercase;
                } else {
                    out << ch;
                }
        }
    }
    return out.str();
}

inline void write_metadata_json(const Options& opt, const Model& base, const Runtime& rt, uint64_t total_solutions,
                                uint64_t written_solutions, double elapsed_seconds,
                                const std::map<uint64_t, uint64_t>& mask_counts) {
    std::ofstream out(opt.metadata_file, std::ios::trunc);
    if (!out) throw std::runtime_error("Cannot open metadata file: " + opt.metadata_file);
    const auto counts = property_counts(rt.properties.size(), mask_counts);
    const std::size_t n = rt.properties.size();

    out << "{\n";
    out << "  \"format\": \"ca_property_mask_v1\",\n";
    out << "  \"base_property\": {\n";
    out << "    \"path\": \"" << escape_json(opt.base_property) << "\",\n";
    out << "    \"nvars\": " << base.nvars << ",\n";
    out << "    \"nrows\": " << base.nrows() << "\n";
    out << "  },\n";
    out << "  \"additional_properties\": [\n";
    for (std::size_t i = 0; i < n; ++i) {
        const CompiledProperty& p = rt.properties[i];
        out << "    {\n";
        out << "      \"bit\": " << i << ",\n";
        out << "      \"name\": \"" << escape_json(p.name) << "\",\n";
        out << "      \"path\": \"" << escape_json(p.path) << "\",\n";
        out << "      \"nrows\": " << p.nrows << ",\n";
        out << "      \"always_false\": " << (p.always_false ? "true" : "false") << ",\n";
        out << "      \"fixed_checks\": " << p.fixed_checks.size() << ",\n";
        out << "      \"relation_checks\": " << p.relation_checks.size() << ",\n";
        out << "      \"implication_checks\": " << p.implication_checks.size() << ",\n";
        out << "      \"generic_rows\": " << p.generic_rows.size() << "\n";
        out << "    }" << (i + 1 == n ? "\n" : ",\n");
    }
    out << "  ],\n";
    out << "  \"mask_bits_are_little_endian\": true,\n";
    out << "  \"mask_bytes_per_record\": " << rt.mask_bytes << ",\n";
    out << "  \"solution_bytes_per_record\": " << rt.solution_bytes << ",\n";
    out << "  \"write_nonzero_masks_only\": " << (rt.write_nonzero_masks_only ? "true" : "false") << ",\n";
    out << "  \"total_base_solutions\": " << total_solutions << ",\n";
    out << "  \"written_solution_records\": " << written_solutions << ",\n";
    out << "  \"elapsed_seconds\": " << elapsed_seconds << ",\n";
    out << "  \"threads\": " << opt.threads << ",\n";
    out << "  \"property_counts\": [\n";
    for (std::size_t i = 0; i < n; ++i) {
        out << "    {\n";
        out << "      \"bit\": " << i << ",\n";
        out << "      \"name\": \"" << escape_json(rt.properties[i].name) << "\",\n";
        out << "      \"count\": " << counts[i] << "\n";
        out << "    }" << (i + 1 == n ? "\n" : ",\n");
    }
    out << "  ],\n";
    out << "  \"exact_mask_counts\": [\n";
    std::size_t i = 0;
    for (const auto& [mask, count] : mask_counts) {
        out << "    {\n";
        out << "      \"mask\": " << mask << ",\n";
        out << "      \"mask_hex\": \"0x" << std::hex << mask << std::dec << "\",\n";
        out << "      \"count\": " << count << "\n";
        out << "    }" << (++i == mask_counts.size() ? "\n" : ",\n");
    }
    out << "  ]\n";
    out << "}\n";
}
