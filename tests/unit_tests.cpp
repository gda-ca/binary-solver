// Unit tests of the solver modules (parsing, propagation/undo, union-find with parity, property compilation).
// Build and run with tests/run_unit_tests.sh.  Assert-based, no framework.
#include "../src/common.hpp"
#include "../src/model.hpp"
#include "../src/properties.hpp"
#include "../src/cli.hpp"
#include "../src/search.hpp"
#include "../src/output.hpp"
#include <cassert>
#include <cstdio>

static int tests_run = 0;
#define CHECK(cond) do { ++tests_run; if (!(cond)) { std::fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

static std::string write_temp(const std::string& name, const std::string& text) {
    std::string path = (std::filesystem::temp_directory_path() / name).string();
    std::ofstream out(path, std::ios::trunc); out << text; return path;
}

// brute force: all Boolean assignments of a small Model that satisfy every row, fixed value and implication
static std::vector<std::vector<int>> brute_force(const Model& m) {
    std::vector<std::vector<int>> sols;
    for (int bits = 0; bits < (1 << m.nvars); ++bits) {
        std::vector<int> x(m.nvars);
        for (int v = 0; v < m.nvars; ++v) x[v] = (bits >> v) & 1;
        bool ok = true;
        for (int r = 0; ok && r < m.nrows; ++r) {
            int sum = 0;
            for (int i = m.row_offsets[r]; i < m.row_offsets[r + 1]; ++i) sum += m.all_coeffs[i] * x[m.all_vars[i]];
            ok = (sum == m.rhs[r]);
        }
        for (const auto& f : m.fixed_assignments) if (x[f.first] != f.second) ok = false;
        for (int v = 0; ok && v < m.nvars; ++v) {
            for (const auto& imp : m.implications_when_one[v]) if (x[v] == 1 && x[imp.first] != imp.second) ok = false;
            for (const auto& imp : m.implications_when_zero[v]) if (x[v] == 0 && x[imp.first] != imp.second) ok = false;
        }
        if (ok) sols.push_back(x);
    }
    std::sort(sols.begin(), sols.end());
    return sols;
}

// the solver's search on a Model, sequential, collecting the solutions
static void collect(WorkerState& st, int v_idx, std::vector<std::vector<int>>& out) {
    while (v_idx < st.M->nvars && st.x[st.M->var_order[v_idx]] != -1) ++v_idx;
    if (v_idx == st.M->nvars) { out.emplace_back(st.x.begin(), st.x.end()); return; }
    int v = st.M->var_order[v_idx];
    for (int val = 0; val <= 1; ++val) {
        ++st.stamp; st.queue.clear();
        std::size_t vc = st.var_trail.size(), rc = st.row_trail.size();
        if (st.assign_var(v, val) && st.propagate()) collect(st, v_idx + 1, out);
        st.undo(vc, rc);
    }
}
static std::vector<std::vector<int>> search(const Model& m) {
    WorkerState root(m); ++root.stamp; root.queue.clear(); bool ok = true;
    for (const auto& f : m.fixed_assignments) if (!root.assign_var(f.first, f.second)) { ok = false; break; }
    for (int r = 0; ok && r < m.nrows; ++r) if (root.row_seen[r] != root.stamp) { root.row_seen[r] = root.stamp; root.queue.push_back(r); }
    std::vector<std::vector<int>> out;
    if (ok && root.propagate()) collect(root, 0, out);
    std::sort(out.begin(), out.end()); return out;
}

int main() {
    // --- parsing
    {
        int mv = -1;
        ParsedLine p = parse_line(" x_7 + x_56 - 2*x_448 = 1 ", mv);
        CHECK(p.rows.size() == 1 && p.rows[0].vars == std::vector<int>({6, 55, 447}) && p.rows[0].coeffs == std::vector<int>({1, 1, -2}) && p.rows[0].rhs == 1);
        CHECK(mv == 447);
        p = parse_line("x_3 + x_3 - x_3 = 0", mv);          // merged coefficients
        CHECK(p.rows.size() == 1 && p.rows[0].vars == std::vector<int>({2}) && p.rows[0].coeffs == std::vector<int>({1}));
        p = parse_line("x_1 <= x_2", mv);
        CHECK(p.rows.empty() && p.implications.size() == 2);
        CHECK(std::get<0>(p.implications[0]) == 0 && std::get<1>(p.implications[0]) == 1 && std::get<2>(p.implications[0]) == 1 && std::get<3>(p.implications[0]) == 1);
        p = parse_line("x_5 >= x_9", mv);                    // same as x_9 <= x_5
        CHECK(p.implications.size() == 2 && std::get<0>(p.implications[0]) == 8 && std::get<2>(p.implications[0]) == 4);
        p = parse_line("x_2 != x_4", mv);
        CHECK(p.rows.size() == 1 && p.rows[0].vars == std::vector<int>({1, 3}) && p.rows[0].coeffs == std::vector<int>({1, 1}) && p.rows[0].rhs == 1);
        p = parse_line("x_6 != 1", mv);                      // fixed value 0
        CHECK(p.fixed_assignments.size() == 1 && p.fixed_assignments[0].first == 5 && p.fixed_assignments[0].second == 0);
        p = parse_line("1 <= x_6", mv);                      // fixed value 1
        CHECK(p.fixed_assignments.size() == 1 && p.fixed_assignments[0].second == 1);
        p = parse_line("x_6 <= 1", mv);                      // tautology
        CHECK(p.fixed_assignments.empty() && p.rows.empty() && p.implications.empty());
        p = parse_line("1 <= 0", mv);                        // contradiction: empty row with rhs 1
        CHECK(p.rows.size() == 1 && p.rows[0].vars.empty() && p.rows[0].rhs == 1);
        p = parse_line("", mv); CHECK(p.rows.empty());
    }
    // --- load_model: sparse structure and variable order
    {
        std::string path = write_temp("bs_test_model.txt", "x_1 + x_2 = 1\nx_2 + x_3 + x_4 = 2\nx_4 <= x_1\n\nx_3 = 1\n");
        Model m = load_model(path);
        CHECK(m.nvars == 4 && m.nrows == 3);                 // "x_3 = 1" is an ordinary one-variable equality row
        CHECK(m.rhs == std::vector<int>({1, 2, 1}));
        CHECK(m.row_offsets == std::vector<int>({0, 2, 5, 6}));
        CHECK(m.var_adj[1].size() == 2);                     // x_2 is in two rows
        CHECK(m.fixed_assignments.empty());                  // fixed values arise only from "!=" / "<=" against a literal
        CHECK(m.implications_when_one[3].size() == 1 && m.implications_when_one[3][0].first == 0);
        CHECK(m.implications_when_zero[0].size() == 1 && m.implications_when_zero[0][0].first == 3);
        CHECK(m.var_order[0] == 1);                           // largest |coefficient| sum first
        auto sols = search(m); auto brute = brute_force(m);
        CHECK(sols == brute && sols.size() == 2);            // (x_1,x_2,x_3,x_4) in {(1,0,1,0), (1,0,1,1)}
    }
    // --- propagation and undo on a small system; agreement with brute force on several systems
    {
        const char* systems[] = {
            "x_1 + x_2 + x_3 = 2\nx_3 - x_4 = 0\nx_1 <= x_4\n",
            "x_1 - x_2 = 0\nx_2 + x_3 = 1\nx_3 + x_4 + x_5 - x_6 = 1\nx_6 != x_1\n",
            "2*x_1 + x_2 - x_3 = 1\nx_4 = 0\nx_5 >= x_1\n",
            "x_1 + x_2 = 3\n",                                     // unsatisfiable
            "x_1 <= x_2\nx_2 <= x_3\nx_3 <= x_1\nx_1 + x_4 = 1\n",    // x_1 = x_2 = x_3
        };
        for (const char* text : systems) {
            Model m = load_model(write_temp("bs_test_sys.txt", text));
            CHECK(search(m) == brute_force(m));
        }
        Model m = load_model(write_temp("bs_test_undo.txt", "x_1 + x_2 + x_3 = 2\n"));
        WorkerState st(m); ++st.stamp; st.queue.clear();
        CHECK(st.assign_var(0, 0) && st.propagate());        // x_1 = 0 forces x_2 = x_3 = 1
        CHECK(st.x[1] == 1 && st.x[2] == 1);
        st.undo(0, 0);
        CHECK(st.x[0] == -1 && st.x[1] == -1 && st.x[2] == -1 && st.target[0] == 2 && st.pos_rem[0] == 3);
        ++st.stamp; st.queue.clear();
        CHECK(st.assign_var(0, 1) && st.propagate() && st.x[1] == -1);   // x_1 = 1 leaves x_2 + x_3 = 1 open
    }
    // --- union-find with parity
    {
        DSU d(5);
        CHECK(d.unite(1, 2, 1) && d.unite(2, 3, 1));          // x1 != x2, x2 != x3  => x1 == x3
        CHECK(d.find(1).first == d.find(3).first && ((d.find(1).second ^ d.find(3).second) == 0));
        CHECK(d.unite(1, 3, 0) && d.ok);
        d.unite(1, 3, 1); CHECK(!d.ok);                       // contradiction
        DSU e(3); Row r; r.vars = {0, 1}; r.coeffs = {1, -1}; r.rhs = 0;
        CHECK(try_absorb_affine_row(r, e) && e.find(1).first == e.find(2).first);
        r.coeffs = {1, 1}; r.rhs = 1; CHECK(try_absorb_affine_row(r, e));
        r.coeffs = {1, 2}; r.rhs = 1; CHECK(!try_absorb_affine_row(r, e));    // not affine-absorbable
        Row f; f.vars = {0}; f.coeffs = {2}; f.rhs = 2; DSU g(3); CHECK(try_absorb_affine_row(f, g) && g.find(1).first == g.find(0).first && (g.find(1).second ^ g.find(0).second) == 1);
    }
    // --- compile_property and check()
    {
        PropertyInput in; in.name = "p"; in.path = write_temp("bs_test_prop.txt", "x_1 - x_2 = 0\nx_2 + x_3 = 1\nx_4 = 1\nx_5 <= x_1\nx_1 + x_2 + x_6 = 2\n");
        CompiledProperty cp = compile_property(in, 6);
        CHECK(!cp.always_false && cp.nrows == 4);       // four equality rows (x_4 = 1 is one of them); the implication is not a row
        CHECK(cp.fixed_checks.size() == 1 && cp.fixed_checks[0].var == 3 && cp.fixed_checks[0].value == 1);
        // one class {x_1, x_2, x_3} -> two relation checks; "x_5 <= x_1" is stored as two (equivalent) implication checks
        CHECK(cp.relation_checks.size() == 2 && cp.implication_checks.size() == 2 && cp.generic_rows.size() == 1);
        std::vector<signed char> x = {1, 1, 0, 1, 0, 0};       // satisfies everything
        CHECK(cp.check(x));
        x[5] = 1; CHECK(!cp.check(x));                        // generic row fails
        x[5] = 0; x[4] = 1; CHECK(cp.check(x)); x[0] = 0; CHECK(!cp.check(x));   // implication x_5 <= x_1 fails
        PropertyInput bad; bad.name = "q"; bad.path = write_temp("bs_test_bad.txt", "x_1 - x_2 = 0\nx_1 + x_2 = 1\n");
        CompiledProperty cq = compile_property(bad, 2); CHECK(cq.always_false && !cq.check({0, 0}));
    }
    // --- command line
    {
        const char* argv[] = {"solver", "base.txt", "--property", "rot=r.txt", "--property", "p.txt", "--threads", "3", "--count-only"};
        Options o = parse_args(9, const_cast<char**>(argv));
        CHECK(o.base_property == "base.txt" && o.properties.size() == 2 && o.properties[0].name == "rot" && o.properties[1].name == "p" && o.properties[1].path == "p.txt");
        CHECK(o.threads == 3 && o.count_only && o.spawn_depth == 8);
        CHECK(default_metadata_path("out/x.bin") == "out/x.json");
    }
    std::printf("unit tests: %d checks passed\n", tests_run);
    return 0;
}
