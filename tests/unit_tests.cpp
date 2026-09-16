// Unit tests of the solver modules: the line grammar, load_model, the search state (assignment, fixpoint
// propagation, undo, long rows), the union-find with parity, property compilation, mask counting, argument parsing.
// Build and run with tests/run_unit_tests.sh.  Assert-based, no framework.
#include "../src/common.hpp"
#include "../src/model.hpp"
#include "../src/properties.hpp"
#include "../src/cli.hpp"
#include "../src/search.hpp"
#include "../src/output.hpp"
#include <cstdio>
#include <random>

static int checks = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { std::fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)
#define CHECK_THROWS(expr) do { ++checks; bool thrown = false; try { (void)(expr); } catch (const std::exception&) { thrown = true; } \
    if (!thrown) { std::fprintf(stderr, "FAILED %s:%d: no exception from %s\n", __FILE__, __LINE__, #expr); return 1; } } while (0)

static std::string write_temp(const std::string& name, const std::string& text) {
    std::string path = (std::filesystem::temp_directory_path() / name).string();
    std::ofstream out(path, std::ios::trunc);
    out << text;
    return path;
}

static Model model_of(const std::string& text) { return load_model(write_temp("bs_unit_test_model.txt", text)); }

using Assignment = std::vector<int>;

static bool satisfies(const Model& m, const Assignment& x) {
    for (const Row& row : m.rows) {
        int sum = 0;
        for (const Term& t : row.terms) sum += t.coeff * x[t.var];
        if (sum != row.rhs) return false;
    }
    for (const Implication& imp : m.implications) if (x[imp.when.var] == imp.when.value && x[imp.then.var] != imp.then.value) return false;
    return true;
}

// all Boolean assignments of a small Model that satisfy every row, fixed value and implication
static std::vector<Assignment> brute_force(const Model& m) {
    std::vector<Assignment> sols;
    for (int bits = 0; bits < (1 << m.nvars); ++bits) {
        Assignment x(m.nvars);
        for (int v = 0; v < m.nvars; ++v) x[v] = (bits >> v) & 1;
        if (satisfies(m, x)) sols.push_back(x);
    }
    std::sort(sols.begin(), sols.end());
    return sols;
}

// The fixpoint property of propagate(): after it succeeds, no row can force any of its unassigned variables, and no
// row is violated.
static bool at_fixpoint(const WorkerState& st) {
    const SearchSystem& S = *st.S;
    for (int r = 0; r < S.nrows; ++r) {
        int target = S.rhs[r], least = 0, most = 0;
        for (int i = S.row_begin[r]; i < S.row_begin[r + 1]; ++i) {
            const Term& t = S.terms[i];
            if (st.x[t.var] != -1) target -= t.coeff * st.x[t.var];
            else if (t.coeff > 0) most += t.coeff;
            else least += t.coeff;
        }
        if (target < least || target > most) return false;
        if (st.row[r].slack[0] != target - least || st.row[r].slack[1] != most - target) return false;   // bookkeeping
        for (int i = S.row_begin[r]; i < S.row_begin[r + 1]; ++i) {
            const Term& t = S.terms[i];
            if (st.x[t.var] != -1) continue;
            // value 0: the term leaves the unassigned part; value 1: it also contributes to the target
            const bool ok0 = (target >= least - std::min(t.coeff, 0)) && (target <= most - std::max(t.coeff, 0));
            const bool ok1 = (target - t.coeff >= least - std::min(t.coeff, 0)) && (target - t.coeff <= most - std::max(t.coeff, 0));
            if (!(ok0 && ok1)) return false;
        }
    }
    return true;
}

// the solver's search on a Model, sequential, collecting the solutions and checking the fixpoint at every node
static void collect(WorkerState& st, int pos, std::vector<Assignment>& out, bool& fixpoint_ok) {
    const SearchSystem& S = *st.S;
    while (pos < S.nvars && st.x[S.var_order[pos]] != -1) ++pos;
    if (pos == S.nvars) { out.emplace_back(st.x.begin(), st.x.end()); return; }
    const int v = S.var_order[pos];
    for (int value = 0; value <= 1; ++value) {
        st.begin_node();
        const std::size_t mark = st.mark();
        if (st.assign(v, value) && st.propagate()) {
            fixpoint_ok = fixpoint_ok && at_fixpoint(st);
            collect(st, pos + 1, out, fixpoint_ok);
        }
        st.undo(mark);
    }
}
static std::vector<Assignment> search(const Model& m, bool* fixpoint_ok = nullptr) {
    SearchSystem S(m);
    WorkerState root(S);
    std::vector<Assignment> out;
    bool fp = true;
    if (root.initialise_root()) {
        fp = at_fixpoint(root);
        collect(root, 0, out, fp);
    }
    std::sort(out.begin(), out.end());
    if (fixpoint_ok) *fixpoint_ok = fp;
    return out;
}

static std::string random_system(std::mt19937& rng, int nvars) {
    std::uniform_int_distribution<int> kind(0, 5), var(1, nvars), coeff(-2, 2), rhs(-1, 3), len(1, std::min(4, nvars));
    std::string text;
    const int nrows = std::uniform_int_distribution<int>(1, 5)(rng);
    for (int r = 0; r < nrows; ++r) {
        const int k = kind(rng);
        if (k <= 2) {
            const int n = len(rng);
            for (int i = 0; i < n; ++i) {
                int c = coeff(rng);
                if (c == 0) c = 1;
                text += (c < 0 ? " - " : (i ? " + " : " ")) + (std::abs(c) == 1 ? std::string() : std::to_string(std::abs(c)) + "*") + "x_" + std::to_string(var(rng));
            }
            text += " = " + std::to_string(rhs(rng)) + "\n";
        } else if (k == 3) {
            text += "x_" + std::to_string(var(rng)) + " <= x_" + std::to_string(var(rng)) + "\n";
        } else if (k == 4) {
            text += "x_" + std::to_string(var(rng)) + " + x_" + std::to_string(var(rng)) + " = 1\n";   // exclusive or
        } else {
            text += "x_" + std::to_string(var(rng)) + " = " + std::to_string(rng() % 2) + "\n";        // fixed value
        }
    }
    text += "0*x_" + std::to_string(nvars) + " = 0\n";   // pins the number of variables
    return text;
}

int main() {
    // --- the line grammar (exactly what the generator writes)
    {
        ParsedLine p = parse_line(" x_7 + x_56 - 2*x_448 = 1 ");
        CHECK(p.rows.size() == 1 && p.rows[0].terms == std::vector<Term>({{6, 1}, {55, 1}, {447, -2}}) && p.rows[0].rhs == 1 && p.max_var == 447);
        p = parse_line("x_3 + x_3 - x_3 = 0");                     // merged coefficients
        CHECK(p.rows.size() == 1 && p.rows[0].terms == std::vector<Term>({{2, 1}}) && p.rows[0].rhs == 0);
        p = parse_line("-x_2 + 3*x_1 = -4");                       // leading minus, negative right-hand side
        CHECK(p.rows.size() == 1 && p.rows[0].terms == std::vector<Term>({{0, 3}, {1, -1}}) && p.rows[0].rhs == -4);
        p = parse_line("x_1 - x_1 = 0"); CHECK(p.rows.empty() && p.max_var == 0);     // 0 = 0, but x_1 is mentioned
        p = parse_line("0*x_9 = 0"); CHECK(p.rows.empty() && p.max_var == 8);         // declares x_9
        p = parse_line("x_1 - x_1 = 1");                            // 0 = 1: contradiction
        CHECK(p.rows.size() == 1 && p.rows[0].terms.empty() && p.rows[0].rhs == 1);
        p = parse_line("0 = 1"); CHECK(p.rows.size() == 1 && p.rows[0].terms.empty() && p.rows[0].rhs == 1);
        p = parse_line("0 = 0"); CHECK(p.rows.empty());
        p = parse_line("x_1 <= x_2");
        CHECK(p.rows.empty() && p.implications.size() == 2 && p.max_var == 1);
        CHECK(p.implications[0].when == (Literal{0, 1}) && p.implications[0].then == (Literal{1, 1}));
        CHECK(p.implications[1].when == (Literal{1, 0}) && p.implications[1].then == (Literal{0, 0}));
        p = parse_line("x_4 <= x_4"); CHECK(p.implications.empty() && p.max_var == 3);   // tautology
        p = parse_line("   "); CHECK(p.rows.empty() && p.implications.empty() && p.max_var == -1);
        CHECK_THROWS(parse_line("x_0 = 0"));                       // x_0 is not an unknown
        CHECK_THROWS(parse_line("x_1 = x_2"));                     // right-hand side must be an integer
        CHECK_THROWS(parse_line("x_1 == 1"));
        CHECK_THROWS(parse_line("x_1 + 1 = 2"));                   // no constants in the sum
        CHECK_THROWS(parse_line("x_1 + x_2"));                     // no relation
        CHECK_THROWS(parse_line("x_1 <= x_2 <= x_3"));
        CHECK_THROWS(parse_line("x_1 + x_2 <= x_3"));              // only single variables around <=
        CHECK_THROWS(parse_line("x_1 >= x_2"));
        CHECK_THROWS(parse_line("x_1 != x_2"));
        CHECK_THROWS(parse_line("1 <= x_2"));
        CHECK_THROWS(parse_line("y_1 = 1"));
        CHECK_THROWS(parse_line("x_ = 1"));
        CHECK_THROWS(parse_line("x_1 x_2 = 1"));
        CHECK_THROWS(parse_line("2x_1 = 1"));                      // coefficient needs '*'
        CHECK_THROWS(parse_line("+x_1 = 1"));
        CHECK_THROWS(parse_line("x_1 + = 1"));
        CHECK_THROWS(parse_line("x_1 + -x_2 = 1"));
        CHECK_THROWS(parse_line("x_99999999999 = 1"));
    }
    // --- load_model
    {
        Model m = model_of("x_1 + x_2 = 1\nx_2 + x_3 + x_4 = 2\nx_4 <= x_1\n\nx_3 = 1\nx_2 = 0\n");
        CHECK(m.nvars == 4 && m.nrows() == 4);                      // "x_3 = 1" and "x_2 = 0" are one-variable rows
        CHECK(m.rows[1].terms.size() == 3 && m.rows[1].rhs == 2);
        CHECK(m.implications.size() == 2);
        SearchSystem S(m);
        CHECK(S.row_begin == std::vector<int>({0, 2, 5, 6, 7}));
        CHECK(S.var_begin[2] - S.var_begin[1] == 3);                // x_2 is in three rows
        CHECK(S.var_order[0] == 1 && S.has_implications);           // largest |coefficient| sum first
        CHECK(S.implied_by_one[3].size() == 1 && S.implied_by_one[3][0] == (Literal{0, 1}));
        CHECK(S.implied_by_zero[0].size() == 1 && S.implied_by_zero[0][0] == (Literal{3, 0}));
        CHECK(search(m) == brute_force(m) && search(m).size() == 1);   // (1,0,1,1)
        CHECK_THROWS(model_of("x_1 = 1\nx_0 = 0\n"));               // error message names the line
        try { model_of("x_1 = 1\nbogus\n"); } catch (const std::exception& e) { CHECK(std::string(e.what()).find(":2:") != std::string::npos); }
        CHECK_THROWS(load_model("/nonexistent/file.txt"));
    }
    // --- search: hand-written systems against brute force, with the fixpoint invariant at every node
    {
        const char* systems[] = {
            "x_1 + x_2 + x_3 = 2\nx_3 - x_4 = 0\nx_1 <= x_4\n",
            "x_1 - x_2 = 0\nx_2 + x_3 = 1\nx_3 + x_4 + x_5 - x_6 = 1\nx_6 + x_1 = 1\n",
            "2*x_1 + x_2 - x_3 = 1\nx_4 = 0\nx_1 <= x_5\n",
            "x_1 + x_2 = 3\n",                                        // unsatisfiable
            "x_1 <= x_2\nx_2 <= x_3\nx_3 <= x_1\nx_1 + x_4 = 1\n",       // x_1 = x_2 = x_3
            "x_1 + x_2 = 1\n0 = 1\n",                                  // contradiction line: no solutions
            "x_1 - x_1 = 1\nx_2 = 0\n",                                // 0 = 1: no solutions
            "x_3 = 1\n",                                              // x_1, x_2 free
            "x_1 + x_2 = 1\n0*x_4 = 0\n",                              // x_3, x_4 free (x_4 only declared)
            "x_1 + x_2 + x_3 + x_4 = 2\nx_1 + x_2 = 1\nx_3 - x_4 = 0\n",  // fixpoint needs re-queueing of the first row
        };
        for (const char* text : systems) {
            Model m = model_of(text);
            bool fp = true;
            CHECK(search(m, &fp) == brute_force(m));
            CHECK(fp);
        }
        std::mt19937 rng(2024);
        for (int trial = 0; trial < 300; ++trial) {
            Model m = model_of(random_system(rng, 2 + trial % 8));
            bool fp = true;
            CHECK(search(m, &fp) == brute_force(m));
            CHECK(fp);
        }
    }
    // --- search state: propagation, undo, contradiction on assignment
    {
        Model m = model_of("x_1 + x_2 + x_3 = 2\n");
        SearchSystem S(m);
        WorkerState st(S);
        CHECK(st.initialise_root());
        CHECK(st.row[0].slack[0] == 2 && st.row[0].slack[1] == 1 && st.row[0].open == 7);
        st.begin_node();
        const std::size_t mark = st.mark();
        CHECK(st.assign(0, 0) && st.propagate());                   // x_1 = 0 forces x_2 = x_3 = 1
        CHECK(st.x[1] == 1 && st.x[2] == 1 && st.trail.size() == 3);
        CHECK(st.row[0].slack[0] == 0 && st.row[0].slack[1] == 0 && st.row[0].open == 0);
        st.undo(mark);
        CHECK(st.x[0] == -1 && st.x[1] == -1 && st.x[2] == -1 && st.trail.empty());
        CHECK(st.row[0].slack[0] == 2 && st.row[0].slack[1] == 1 && st.row[0].open == 7);
        st.begin_node();
        CHECK(st.assign(0, 1) && st.propagate() && st.x[1] == -1);  // x_1 = 1 leaves x_2 + x_3 = 1 open
        CHECK(st.assign(1, 1) && st.propagate() && st.x[2] == 0);
        st.undo(mark);
        st.begin_node();
        CHECK(st.assign(0, 1) && st.assign(1, 0) && !st.assign(2, 0));   // 1 + 0 + 0 != 2
        st.undo(mark);
        CHECK(at_fixpoint(st));
    }
    // --- rows longer than 64 terms (scanned without the open mask)
    {
        std::string text;
        for (int v = 1; v <= 70; ++v) text += (v > 1 ? " + x_" : "x_") + std::to_string(v);
        Model one = model_of(text + " = 1\n");                       // 70 solutions
        Model all_but_one = model_of(text + " = 69\n");              // 70 solutions
        Model two = model_of(text + " = 2\nx_1 = 1\n");              // 69 solutions
        CHECK(search(one).size() == 70 && search(all_but_one).size() == 70 && search(two).size() == 69);
        bool fp = true;
        CHECK(search(two, &fp).size() == 69 && fp);
        for (const Assignment& x : search(two)) CHECK(satisfies(two, x));
    }
    // --- union-find with parity and the affine rows
    {
        ParityDSU d(5);
        CHECK(d.unite(1, 2, 1) && d.unite(2, 3, 1));                 // x1 != x2, x2 != x3  => x1 == x3
        CHECK(d.find(1).first == d.find(3).first && ((d.find(1).second ^ d.find(3).second) == 0));
        CHECK(d.unite(1, 3, 0) && d.consistent);
        d.unite(1, 3, 1); CHECK(!d.consistent);                     // contradiction
        ParityDSU e(3);
        Row r{{{0, 1}, {1, -1}}, 0};                                 // x_1 - x_2 = 0
        CHECK(absorb_affine_row(r, e) && e.find(1).first == e.find(2).first);
        r.terms = {{0, 1}, {1, 1}}; r.rhs = 1; CHECK(absorb_affine_row(r, e));   // x_1 + x_2 = 1: still consistent (complementary)
        CHECK(!e.consistent);                                       // ... no: x_1 = x_2 and x_1 != x_2 contradict
        ParityDSU g(3);
        r.terms = {{0, 1}, {1, 2}}; r.rhs = 1; CHECK(!absorb_affine_row(r, g));  // not affine-absorbable
        r.terms = {{0, -2}, {1, -2}}; r.rhs = -2; CHECK(absorb_affine_row(r, g) && (g.find(1).second ^ g.find(2).second) == 1);   // -2x_1 - 2x_2 = -2
        Row f{{{0, 2}}, 2}; CHECK(absorb_affine_row(f, g) && g.find(1).first == g.find(0).first && (g.find(1).second ^ g.find(0).second) == 1);   // 2*x_1 = 2
        Row h{{{2, 2}}, 1}; ParityDSU k(4); CHECK(absorb_affine_row(h, k) && !k.consistent);   // 2*x_3 = 1: impossible
        Row empty{{}, 1}; ParityDSU l(2); CHECK(absorb_affine_row(empty, l) && !l.consistent);
    }
    // --- property compilation and checks
    {
        PropertyInput in{"p", write_temp("bs_unit_test_prop.txt", "x_1 - x_2 = 0\nx_2 + x_3 = 1\nx_4 = 1\nx_1 + x_2 + x_6 = 2\nx_5 <= x_1\n2*x_7 = 2\n")};
        CompiledProperty cp = compile_property(in, 8);
        CHECK(!cp.always_false && cp.nrows == 5);                    // five rows; the implication is not a row
        CHECK(cp.fixed_checks.size() == 2);                         // x_4 = 1 and x_7 = 1
        CHECK(cp.relation_checks.size() == 2 && cp.implication_checks.size() == 1 && cp.generic_rows.size() == 1);
        std::vector<signed char> x = {1, 1, 0, 1, 1, 0, 1, 0};
        CHECK(cp.check(x));
        x[5] = 1; CHECK(!cp.check(x));                              // generic row fails
        x[5] = 0; x[6] = 0; CHECK(!cp.check(x)); x[6] = 1;          // fixed check x_7 fails
        x[0] = 0; CHECK(!cp.check(x));                              // relation x_1 = x_2 (and the implication) fail
        x = {0, 0, 1, 1, 0, 1, 1, 0}; CHECK(!cp.check(x));          // x_1 = x_2 = 0: the generic row needs x_6 = 2
        PropertyInput bad{"bad", write_temp("bs_unit_test_bad.txt", "x_1 + x_2 = 1\nx_1 - x_2 = 0\n")};
        CompiledProperty cq = compile_property(bad, 2); CHECK(cq.always_false && !cq.check({0, 1}));
        PropertyInput bad2{"bad2", write_temp("bs_unit_test_bad2.txt", "x_1 = 1\nx_1 = 0\n")};
        CHECK(compile_property(bad2, 2).always_false);              // two fixed values in conflict
        PropertyInput bad3{"bad3", write_temp("bs_unit_test_bad3.txt", "x_1 + x_2 = 1\n0 = 1\n")};
        CHECK(compile_property(bad3, 2).always_false);              // constant contradiction
        PropertyInput big{"big", write_temp("bs_unit_test_big.txt", "x_9 = 1\n")};
        CHECK_THROWS(compile_property(big, 8));                     // more variables than the base system
        // brute-force agreement: mask of every assignment equals the truth of the system
        std::mt19937 rng(7);
        for (int trial = 0; trial < 200; ++trial) {
            const int nvars = 2 + trial % 6;
            const std::string text = random_system(rng, nvars);
            Model m = model_of(text);
            CompiledProperty c = compile_property(PropertyInput{"r", write_temp("bs_unit_test_model.txt", text)}, nvars);
            for (int bits = 0; bits < (1 << nvars); ++bits) {
                Assignment a(nvars);
                std::vector<signed char> xs(nvars);
                for (int v = 0; v < nvars; ++v) { a[v] = (bits >> v) & 1; xs[v] = static_cast<signed char>(a[v]); }
                CHECK(c.check(xs) == satisfies(m, a));
            }
        }
    }
    // --- mask counting, property counts
    {
        ThreadOutput t;
        t.count_mask(3); t.count_mask(3); t.count_mask(0); t.count_mask(3);
        CHECK(t.mask_counts.size() == 2 && t.mask_counts[3] == 3 && t.mask_counts[0] == 1);
        std::map<uint64_t, uint64_t> totals = {{3, 3}, {0, 1}, {2, 5}};
        CHECK(property_counts(2, totals) == std::vector<uint64_t>({3, 8}));
    }
    // --- argument parsing
    {
        const char* argv[] = {"solver", "base.txt", "--property", "rot=rot.txt", "--property", "p.txt", "--threads", "3", "--count-only"};
        Options o = parse_args(9, const_cast<char**>(argv));
        CHECK(o.base_property == "base.txt" && o.properties.size() == 2 && o.properties[0].name == "rot" && o.properties[1].name == "p" && o.properties[1].path == "p.txt");
        CHECK(o.threads == 3 && o.count_only && o.task_backlog == 0 && o.metadata_file.empty());
        const char* argv2[] = {"solver", "--base-property", "b.txt", "--out-file", "out/x.bin"};
        Options o2 = parse_args(5, const_cast<char**>(argv2));
        CHECK(o2.metadata_file == "out/x.json");
        const char* argv3[] = {"solver", "--threads"};
        CHECK_THROWS(parse_args(2, const_cast<char**>(argv3)));
        const char* argv4[] = {"solver", "--bogus", "b.txt"};
        CHECK_THROWS(parse_args(3, const_cast<char**>(argv4)));
        CHECK(default_metadata_path("out/x.bin") == "out/x.json");
    }
    std::printf("unit tests OK (%d checks)\n", checks);
    return 0;
}
