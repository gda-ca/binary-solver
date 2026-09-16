// The equation system.
//
// Unknowns are Boolean variables x_1, x_2, ... (1-based in the text format, 0-based internally: x_w -> w-1).
// One relation per text line:
//   linear equality      sum of (+/-c *) x_w  = rhs        e.g.  x_7 + x_56 - 2*x_448 = 1
//   implication          x_i <= x_j   (or x_i >= x_j)      meaning x_i = 1  =>  x_j = 1
//   exclusive or         x_i != x_j                        meaning x_i + x_j = 1
//   constants            x_i = 0 / x_i = 1 / 0 != x_i / x_i <= 0 ...  become fixed assignments
// Inequalities and inequations may compare a variable with a literal 0 or 1; both sides may be literals (then the
// line is a tautology or a contradiction).  Blank lines are ignored; spaces are irrelevant.
//
// load_model() reads such a file into a Model: rows in compressed-sparse form (row_offsets / all_vars / all_coeffs /
// rhs), the reverse adjacency var -> (row, coefficient) used by propagation, per-row maximal |coefficient|, the
// fixed assignments and implications, and a static variable order for the search: variables sorted by the sum of
// |coefficients| over their rows (most constrained first), then by degree, then by index.
#pragma once
#include "common.hpp"

struct Row {
    std::vector<int> vars;
    std::vector<int> coeffs;
    int rhs = 0;
};

struct Model {
    int nvars = 0;
    int nrows = 0;
    std::vector<int> row_offsets;
    std::vector<int> all_vars;
    std::vector<int> all_coeffs;
    std::vector<int> rhs;
    std::vector<std::vector<std::pair<int, int>>> var_adj;
    std::vector<int> var_order;
    std::vector<int> row_max_coeff;
    std::vector<std::pair<int, unsigned char>> fixed_assignments;
    std::vector<std::vector<std::pair<int, unsigned char>>> implications_when_zero;
    std::vector<std::vector<std::pair<int, unsigned char>>> implications_when_one;
};

// Remove all white space (the text grammar is space-insensitive).
static std::string strip_spaces(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        if (!std::isspace(static_cast<unsigned char>(ch))) out.push_back(ch);
    }
    return out;
}

struct BoolAtom {
    bool is_const = false;
    int value = 0;
    int var = -1;
};

struct ParsedLine {
    std::vector<Row> rows;
    std::vector<std::pair<int, unsigned char>> fixed_assignments;
    std::vector<std::tuple<int, unsigned char, int, unsigned char>> implications;
};

// Parse an optionally signed integer starting at s[i]; advances i.
static int parse_signed_int(const std::string& s, std::size_t& i) {
    bool neg = false;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
        neg = (s[i] == '-');
        ++i;
    }
    long long v = 0;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
        v = 10 * v + (s[i] - '0');
        ++i;
    }
    if (neg) v = -v;
    return static_cast<int>(v);
}

// A side of a relation: the literal 0/1 or a variable x_w (mapped to index w-1; tracks the largest index seen).
static BoolAtom parse_bool_atom(const std::string& s, int& max_var_seen) {
    if (s == "0" || s == "1") return BoolAtom{true, s[0] - '0', -1};
    if (s.size() >= 3 && s[0] == 'x' && s[1] == '_') {
        int var = std::stoi(s.substr(2)) - 1;
        max_var_seen = std::max(max_var_seen, var);
        return BoolAtom{false, 0, var};
    }
    throw std::runtime_error("Expected Boolean atom x_i or literal 0/1, got: " + s);
}

// Parse the left-hand side "+/-c*x_w +/- ..." of an equality; coefficients of repeated variables are merged, zero
// coefficients dropped, variables sorted.
static Row parse_equality_row(const std::string& lhs, int rhs, int& max_var_seen) {
    Row row;
    row.rhs = rhs;
    std::unordered_map<int, int> merged;
    std::size_t i = 0;
    while (i < lhs.size()) {
        int sign = +1;
        while (i < lhs.size() && (lhs[i] == '+' || lhs[i] == '-')) {
            if (lhs[i] == '-') sign = -sign;
            ++i;
        }
        int coeff = 1;
        std::size_t c0 = i;
        while (i < lhs.size() && std::isdigit(static_cast<unsigned char>(lhs[i]))) ++i;
        if (i > c0) {
            coeff = std::stoi(lhs.substr(c0, i - c0));
            if (i < lhs.size() && lhs[i] == '*') ++i;
        }
        i += 2;
        std::size_t v0 = i;
        while (i < lhs.size() && std::isdigit(static_cast<unsigned char>(lhs[i]))) ++i;
        int var = std::stoi(lhs.substr(v0, i - v0)) - 1;
        max_var_seen = std::max(max_var_seen, var);
        merged[var] += sign * coeff;
    }

    std::vector<std::pair<int, int>> items;
    for (const auto& kv : merged) {
        if (kv.second != 0) items.push_back(kv);
    }
    std::sort(items.begin(), items.end());
    for (const auto& kv : items) {
        row.vars.push_back(kv.first);
        row.coeffs.push_back(kv.second);
    }
    return row;
}

// Parse one text line into rows / fixed assignments / implications (see the file comment for the grammar).
// "!=" and "<="/">=" between two variables give a two-variable row resp. a pair of implications; against a literal
// they give a fixed assignment; between two literals a tautology (nothing) or a contradiction (an empty row with
// rhs 1, which makes the system unsatisfiable).
static ParsedLine parse_line(const std::string& line, int& max_var_seen) {
    std::string s = strip_spaces(line);
    if (s.empty()) return ParsedLine{};

    ParsedLine out;
    auto neq = s.find("!=");
    auto leq = s.find("<=");
    auto geq = s.find(">=");
    if (neq != std::string::npos || leq != std::string::npos || geq != std::string::npos) {
        std::string op;
        std::size_t pos = std::string::npos;
        if (neq != std::string::npos) {
            op = "!=";
            pos = neq;
        } else if (leq != std::string::npos) {
            op = "<=";
            pos = leq;
        } else {
            op = ">=";
            pos = geq;
        }
        BoolAtom lhs = parse_bool_atom(s.substr(0, pos), max_var_seen);
        BoolAtom rhs = parse_bool_atom(s.substr(pos + 2), max_var_seen);

        if (op == ">=") std::swap(lhs, rhs);

        if (op == "!=") {
            if (lhs.is_const && rhs.is_const) {
                if (lhs.value == rhs.value) out.rows.push_back(Row{{}, {}, 1});
                return out;
            }
            if (lhs.is_const) {
                out.fixed_assignments.push_back({rhs.var, static_cast<unsigned char>(1 - lhs.value)});
                return out;
            }
            if (rhs.is_const) {
                out.fixed_assignments.push_back({lhs.var, static_cast<unsigned char>(1 - rhs.value)});
                return out;
            }
            Row row;
            row.vars = {lhs.var, rhs.var};
            row.coeffs = {1, 1};
            row.rhs = 1;
            out.rows.push_back(std::move(row));
            return out;
        }

        if (lhs.is_const && rhs.is_const) {
            if (lhs.value > rhs.value) out.rows.push_back(Row{{}, {}, 1});
            return out;
        }
        if (lhs.is_const) {
            if (lhs.value == 1) out.fixed_assignments.push_back({rhs.var, 1});
            return out;
        }
        if (rhs.is_const) {
            if (rhs.value == 0) out.fixed_assignments.push_back({lhs.var, 0});
            return out;
        }
        out.implications.push_back({lhs.var, 1, rhs.var, 1});
        out.implications.push_back({rhs.var, 0, lhs.var, 0});
        return out;
    }

    auto eq = s.find('=');
    if (eq == std::string::npos) throw std::runtime_error("Missing supported relation operator");
    std::string lhs = s.substr(0, eq);
    std::string rhs_s = s.substr(eq + 1);
    std::size_t rp = 0;
    int rhs = parse_signed_int(rhs_s, rp);
    out.rows.push_back(parse_equality_row(lhs, rhs, max_var_seen));
    return out;
}

// Read a whole equation file and build the Model (sparse rows, adjacency, variable order, fixed values, implications).
static Model load_model(const std::string& filename) {
    std::ifstream fin(filename);
    if (!fin) throw std::runtime_error("Cannot open file: " + filename);

    Model model;
    std::string line;
    int max_var_seen = -1;
    std::vector<Row> rows;
    std::vector<std::pair<int, unsigned char>> fixed_assignments;
    std::vector<std::tuple<int, unsigned char, int, unsigned char>> implications;
    while (std::getline(fin, line)) {
        if (!strip_spaces(line).empty()) {
            ParsedLine parsed = parse_line(line, max_var_seen);
            rows.insert(rows.end(), parsed.rows.begin(), parsed.rows.end());
            fixed_assignments.insert(
                fixed_assignments.end(), parsed.fixed_assignments.begin(), parsed.fixed_assignments.end()
            );
            implications.insert(implications.end(), parsed.implications.begin(), parsed.implications.end());
        }
    }

    model.nvars = max_var_seen + 1;
    model.nrows = static_cast<int>(rows.size());
    model.var_adj.assign(model.nvars, {});
    model.implications_when_zero.assign(model.nvars, {});
    model.implications_when_one.assign(model.nvars, {});

    std::vector<int> score(model.nvars, 0);
    std::vector<int> degree(model.nvars, 0);
    model.row_offsets.push_back(0);

    for (int r = 0; r < model.nrows; ++r) {
        model.rhs.push_back(rows[r].rhs);
        int max_coeff = 0;
        for (std::size_t k = 0; k < rows[r].vars.size(); ++k) {
            int v = rows[r].vars[k];
            int c = rows[r].coeffs[k];
            model.all_vars.push_back(v);
            model.all_coeffs.push_back(c);
            model.var_adj[v].push_back({r, c});
            score[v] += std::abs(c);
            degree[v] += 1;
            max_coeff = std::max(max_coeff, std::abs(c));
        }
        model.row_max_coeff.push_back(max_coeff);
        model.row_offsets.push_back(static_cast<int>(model.all_vars.size()));
    }

    model.var_order.resize(model.nvars);
    for (int v = 0; v < model.nvars; ++v) model.var_order[v] = v;
    std::sort(model.var_order.begin(), model.var_order.end(), [&](int a, int b) {
        if (score[a] != score[b]) return score[a] > score[b];
        if (degree[a] != degree[b]) return degree[a] > degree[b];
        return a < b;
    });

    auto add_fixed = [&](int var, unsigned char value) {
        model.fixed_assignments.push_back({var, value});
    };
    for (const auto& fixed : fixed_assignments) add_fixed(fixed.first, fixed.second);

    for (const auto& implication : implications) {
        int src = std::get<0>(implication);
        unsigned char src_val = std::get<1>(implication);
        int dst = std::get<2>(implication);
        unsigned char dst_val = std::get<3>(implication);
        auto& bucket = (src_val == 0) ? model.implications_when_zero[src] : model.implications_when_one[src];
        bucket.push_back({dst, dst_val});
    }

    return model;
}
