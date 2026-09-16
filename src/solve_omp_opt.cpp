// binary-solver: exhaustive enumeration of the Boolean solutions of a sparse integer-linear system, with
// classification of every solution against further systems (see README.md and docs/).
//
// Enumeration: depth-first search over the variables in the static order of the SearchSystem.  search_parallel()
// runs the top of the tree: each consistent child gets a copy of the state and becomes an OpenMP task, down to
// --spawn-depth levels; below that search_sequential() searches in place with trail-based undo.  Propagation after
// every assignment runs to a fixpoint, so in practice almost every node of the tree has two feasible children and
// every leaf is a solution.  Every complete assignment is passed to record_solution() (output.hpp).
#include "common.hpp"
#include "model.hpp"
#include "properties.hpp"
#include "cli.hpp"
#include "search.hpp"
#include "output.hpp"

// The first variable of the branching order, from position pos on, that is still unassigned (nvars if none).
static int next_unassigned(const WorkerState& state, int pos) {
    const SearchSystem& S = *state.S;
    while (pos < S.nvars && state.x[S.var_order[pos]] != -1) ++pos;
    return pos;
}

// Sequential search below the spawn depth (one OpenMP task, hence one thread, hence one ThreadOutput).
static void search_sequential(WorkerState& state, int pos, Runtime& rt, ThreadOutput& out, int tid) {
    pos = next_unassigned(state, pos);
    if (pos == state.S->nvars) {
        record_solution(state, rt, out, tid);
        return;
    }
    const int v = state.S->var_order[pos];
    for (int value = 0; value <= 1; ++value) {
        state.begin_node();
        const std::size_t mark = state.mark();
        if (state.assign(v, value) && state.propagate()) search_sequential(state, pos + 1, rt, out, tid);
        state.undo(mark);
    }
}

// Parallel search above the spawn depth: each consistent child becomes an OpenMP task with its own copy of the state.
static void search_parallel(WorkerState state, int pos, int depth, Runtime& rt) {
    pos = next_unassigned(state, pos);
    const int tid = omp_get_thread_num();
    if (pos == state.S->nvars) {
        record_solution(state, rt, rt.threads[tid], tid);
        return;
    }
    if (depth <= 0) {
        search_sequential(state, pos, rt, rt.threads[tid], tid);
        return;
    }
    const int v = state.S->var_order[pos];
    for (int value = 0; value <= 1; ++value) {
        WorkerState child = state;
        child.begin_node();
        if (child.assign(v, value) && child.propagate()) {
            #pragma omp task default(none) firstprivate(child, pos, depth) shared(rt)
            search_parallel(std::move(child), pos + 1, depth - 1, rt);
        }
    }
    #pragma omp taskwait
}

static Runtime make_runtime(const Options& opt, const Model& base) {
    Runtime rt;
    rt.report_every = opt.report_every;
    rt.write_nonzero_masks_only = opt.write_nonzero_masks_only;
    rt.nvars = base.nvars;
    rt.solution_bytes = ((base.nvars + 63) / 64) * sizeof(uint64_t);
    rt.mask_bytes = (opt.properties.size() + 7) / 8;
    rt.out_file = opt.out_file;
    rt.metadata_file = opt.metadata_file;
    rt.write_output = !opt.count_only && !opt.out_file.empty();
    for (const PropertyInput& input : opt.properties) rt.properties.push_back(compile_property(input, base.nvars));
    if (rt.write_output) {
        std::filesystem::path out_path(rt.out_file);
        if (!out_path.parent_path().empty()) std::filesystem::create_directories(out_path.parent_path());
    }
    rt.threads = std::vector<ThreadOutput>(opt.threads);
    return rt;
}

int main(int argc, char** argv) {
    try {
        const Options opt = parse_args(argc, argv);
        const Model base = load_model(opt.base_property);
        const SearchSystem system(base);
        Runtime rt = make_runtime(opt, base);
        const auto start = std::chrono::steady_clock::now();

        // Exceptions cannot leave an OpenMP region: the first one is recorded and rethrown afterwards.
        std::string error;
        omp_set_num_threads(opt.threads);
        #pragma omp parallel default(none) shared(system, rt, error, start, opt)
        {
            const int tid = omp_get_thread_num();
            ThreadOutput& out = rt.threads[tid];
            out.start = start;
            out.next_report = rt.report_every;
            out.packed.assign(rt.solution_bytes / sizeof(uint64_t), 0);
            try {
                #pragma omp single
                {
                    WorkerState root(system);
                    if (root.initialise_root()) search_parallel(root, 0, opt.spawn_depth, rt);
                }
                if (rt.write_output) {
                    flush(out, rt, tid);
                    if (out.shard.is_open()) out.shard.close();
                }
            } catch (const std::exception& ex) {
                #pragma omp critical
                if (error.empty()) error = ex.what();
            }
        }
        if (!error.empty()) throw std::runtime_error(error);

        uint64_t total = 0;
        uint64_t written_total = 0;
        for (const ThreadOutput& thread : rt.threads) {
            total += thread.count;
            written_total += thread.written;
        }
        const std::map<uint64_t, uint64_t> mask_counts = total_mask_counts(rt.threads);
        const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

        if (rt.write_output) write_final_output(rt, written_total);
        if (!opt.metadata_file.empty()) write_metadata_json(opt, base, rt, total, written_total, elapsed, mask_counts);

        std::cout << "Total base-property solutions: " << total << "\nElapsed: " << elapsed << " s"
                  << "\nAverage: " << (elapsed > 0 ? total / elapsed : 0.0) << " sol/s" << std::endl;
        if (!rt.properties.empty()) {
            const auto counts = property_counts(rt.properties.size(), mask_counts);
            std::cout << "\nAdditional property counts:" << std::endl;
            for (std::size_t i = 0; i < rt.properties.size(); ++i) {
                std::cout << "  [" << i << "] " << rt.properties[i].name << ": " << counts[i] << std::endl;
            }
            std::cout << "\nExact mask counts:" << std::endl;
            for (const auto& [mask, count] : mask_counts) {
                std::cout << "  mask=0x" << std::hex << mask << std::dec << " count=" << count << std::endl;
            }
        }
        if (rt.write_output) {
            std::cout << "\nOutput file: " << rt.out_file << "\nWritten solution records: " << written_total << std::endl;
        }
        if (!opt.metadata_file.empty()) std::cout << "Metadata file: " << opt.metadata_file << std::endl;
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << std::endl;
        return 1;
    }
}
