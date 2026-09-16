// binary-solver: exhaustive enumeration of the Boolean solutions of a sparse integer-linear system, with
// classification of every solution against further systems (see README.md and docs/).
//
// Enumeration: depth-first search over the variables in the static order of the Model.  dfs_task() runs the top of
// the tree: each child gets a copy of the state and becomes an OpenMP task, down to --spawn-depth levels; below
// that dfs_seq() searches sequentially in place with trail-based undo.  Every complete assignment is a solution and
// is passed to record_solution() (output.hpp).  The root node starts by applying the fixed assignments of the base
// system and propagating every row once.
#include "common.hpp"
#include "model.hpp"
#include "properties.hpp"
#include "cli.hpp"
#include "search.hpp"
#include "output.hpp"

// Sequential search below the spawn depth: try 0 and 1 for the next unassigned variable of the static order,
// propagate, recurse, undo.
static void dfs_seq(WorkerState& state, int v_idx, Runtime& rt) {
    while (v_idx < state.M->nvars && state.x[state.M->var_order[v_idx]] != -1) ++v_idx;
    if (v_idx == state.M->nvars) {
        record_solution(state, rt);
        return;
    }

    int v = state.M->var_order[v_idx];
    for (int val = 0; val <= 1; ++val) {
        ++state.stamp;
        state.queue.clear();
        std::size_t v_cp = state.var_trail.size();
        std::size_t r_cp = state.row_trail.size();
        if (state.assign_var(v, val) && state.propagate()) dfs_seq(state, v_idx + 1, rt);
        state.undo(v_cp, r_cp);
    }
}

// Parallel search above the spawn depth: each consistent child becomes an OpenMP task with its own copy of the state.
static void dfs_task(WorkerState state, int v_idx, int depth, Runtime& rt) {
    while (v_idx < state.M->nvars && state.x[state.M->var_order[v_idx]] != -1) ++v_idx;
    if (v_idx == state.M->nvars) {
        record_solution(state, rt);
        return;
    }
    if (depth <= 0) {
        dfs_seq(state, v_idx, rt);
        return;
    }

    int v = state.M->var_order[v_idx];
    for (int val = 0; val <= 1; ++val) {
        WorkerState child = state;
        ++child.stamp;
        child.queue.clear();
        if (child.assign_var(v, val) && child.propagate()) {
            #pragma omp task default(none) firstprivate(child, v_idx, depth) shared(rt)
            dfs_task(child, v_idx + 1, depth - 1, rt);
        }
    }
    #pragma omp taskwait
}

int main(int argc, char** argv) {
    try {
        Options opt = parse_args(argc, argv);
        Model base = load_model(opt.base_property);

        Runtime rt;
        rt.report_every = opt.report_every;
        rt.write_nonzero_masks_only = opt.write_nonzero_masks_only;
        rt.nvars = base.nvars;
        rt.solution_bytes = ((base.nvars + 63) / 64) * sizeof(uint64_t);
        rt.mask_bytes = (opt.properties.size() + 7) / 8;
        rt.record_bytes = rt.mask_bytes + rt.solution_bytes;
        rt.out_file = opt.out_file;
        rt.metadata_file = opt.metadata_file;
        rt.write_output = !opt.count_only && !opt.out_file.empty();

        rt.properties.reserve(opt.properties.size());
        for (const auto& input : opt.properties) {
            rt.properties.push_back(compile_property(input, base.nvars));
        }

        if (rt.write_output) {
            std::filesystem::path out_path(rt.out_file);
            if (!out_path.parent_path().empty()) {
                std::filesystem::create_directories(out_path.parent_path());
            }
            rt.shard_files.resize(opt.threads);
            for (int tid = 0; tid < opt.threads; ++tid) {
                rt.shard_files[tid] = rt.out_file + ".part." + std::to_string(tid);
            }
        }

        std::vector<uint64_t> totals(opt.threads, 0);
        std::vector<uint64_t> written_totals(opt.threads, 0);
        std::vector<std::unordered_map<uint64_t, uint64_t>> exact_by_thread(opt.threads);
        auto start = std::chrono::steady_clock::now();

        omp_set_num_threads(opt.threads);
        #pragma omp parallel default(none) shared(base, rt, opt, totals, written_totals, exact_by_thread)
        {
            int tid = omp_get_thread_num();
            tls.count = 0;
            tls.written = 0;
            tls.next = rt.report_every;
            tls.start = std::chrono::steady_clock::now();
            tls.pack.assign((base.nvars + 63) / 64, 0);
            tls.io_buffer.clear();
            tls.mask_counts.clear();
            if (rt.write_output) {
                tls.shard.open(rt.shard_files[tid], std::ios::binary | std::ios::trunc);
                if (!tls.shard) throw std::runtime_error("Cannot open shard file");
            }

            #pragma omp single
            {
                WorkerState root(base);
                ++root.stamp;
                root.queue.clear();
                bool ok = true;
                for (const auto& fixed : base.fixed_assignments) {
                    if (!root.assign_var(fixed.first, static_cast<int>(fixed.second))) {
                        ok = false;
                        break;
                    }
                }
                for (int r = 0; ok && r < base.nrows; ++r) {
                    if (root.row_seen[r] != root.stamp) {
                        root.row_seen[r] = root.stamp;
                        root.queue.push_back(r);
                    }
                }
                if (ok && root.propagate()) dfs_task(root, 0, opt.spawn_depth, rt);
            }

            flush_thread_output();
            if (tls.shard.is_open()) tls.shard.close();
            totals[tid] = tls.count;
            written_totals[tid] = tls.written;
            exact_by_thread[tid] = std::move(tls.mask_counts);
        }

        uint64_t total = 0;
        for (uint64_t value : totals) total += value;
        uint64_t written_total = 0;
        for (uint64_t value : written_totals) written_total += value;

        std::unordered_map<uint64_t, uint64_t> exact_counts;
        for (auto& local : exact_by_thread) {
            for (const auto& kv : local) exact_counts[kv.first] += kv.second;
        }

        auto end = std::chrono::steady_clock::now();
        double elapsed = std::chrono::duration<double>(end - start).count();

        if (rt.write_output) write_final_output(rt, written_total);
        write_metadata_json(opt, base, rt, total, written_total, elapsed, exact_counts);

        std::cout << "Total base-property solutions: " << total
                  << "\nElapsed: " << elapsed << " s"
                  << "\nAverage: " << (elapsed > 0 ? total / elapsed : 0.0) << " sol/s"
                  << std::endl;

        if (!rt.properties.empty()) {
            auto property_counts = compute_property_counts(rt.properties, exact_counts);
            std::cout << "\nAdditional property counts:" << std::endl;
            for (std::size_t i = 0; i < rt.properties.size(); ++i) {
                std::cout << "  [" << i << "] " << rt.properties[i].name
                          << ": " << property_counts[i] << std::endl;
            }
            std::vector<std::pair<uint64_t, uint64_t>> exact_sorted(exact_counts.begin(), exact_counts.end());
            std::sort(exact_sorted.begin(), exact_sorted.end());
            std::cout << "\nExact mask counts:" << std::endl;
            for (const auto& kv : exact_sorted) {
                std::cout << "  mask=0x" << std::hex << kv.first << std::dec
                          << " count=" << kv.second << std::endl;
            }
        }

        if (rt.write_output) {
            std::cout << "\nOutput file: " << rt.out_file << std::endl;
            std::cout << "Written solution records: " << written_total << std::endl;
        }
        if (!opt.metadata_file.empty()) {
            std::cout << "Metadata file: " << opt.metadata_file << std::endl;
        }
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << std::endl;
        return 1;
    }
}
