// Classifier ("additional property") systems.
//
// An additional property is an equation system over the same variables as the base system.  It is not searched:
// every complete solution of the base system is tested against it, and the result becomes one bit of the solution's
// mask.  To make the test cheap, compile_property() turns the rows into
//   fixed checks        x_v = c
//   relation checks     x_a xor x_b = c      (from two-variable affine rows x_a - x_b = 0, x_a + x_b = 1, and the
//                                            transitive closure of such rows, found with a union-find with parity)
//   implication checks  x_lhs = 1 => x_rhs = 1
//   generic rows        evaluated arithmetically (everything that is not of the forms above)
// A system whose affine part is already inconsistent is marked always_false.  The union-find (DSU) has a
// distinguished node 0 standing for the constant 0; variable v is node v+1, and a parity between two nodes records
// whether the two values are equal (0) or complementary (1).
#pragma once
#include "common.hpp"
#include "model.hpp"

struct PropertyInput {
    std::string name;
    std::string path;
};

struct RelationCheck {
    int a = 0;
    int b = 0;
    unsigned char xor_value = 0;
};

struct FixedCheck {
    int var = 0;
    unsigned char value = 0;
};

struct ImplicationCheck {
    int lhs = 0;
    int rhs = 0;
};

struct CompiledProperty {
    std::string name;
    std::string path;
    int nrows = 0;
    bool always_false = false;
    std::vector<FixedCheck> fixed_checks;
    std::vector<RelationCheck> relation_checks;
    std::vector<ImplicationCheck> implication_checks;
    std::vector<Row> generic_rows;

    bool check(const std::vector<signed char>& x) const {
        if (always_false) return false;

        for (const auto& check : fixed_checks) {
            if (x[check.var] != static_cast<signed char>(check.value)) return false;
        }
        for (const auto& check : relation_checks) {
            if (((x[check.a] ^ x[check.b]) & 1) != check.xor_value) return false;
        }
        for (const auto& check : implication_checks) {
            if (x[check.lhs] == 1 && x[check.rhs] == 0) return false;
        }
        for (const auto& row : generic_rows) {
            int sum = 0;
            for (std::size_t k = 0; k < row.vars.size(); ++k) {
                sum += row.coeffs[k] * static_cast<int>(x[row.vars[k]]);
            }
            if (sum != row.rhs) return false;
        }
        return true;
    }
};

struct DSU {
    std::vector<int> parent;
    std::vector<unsigned char> rank;
    std::vector<unsigned char> parity_to_parent;
    bool ok = true;

    explicit DSU(int n) : parent(n), rank(n, 0), parity_to_parent(n, 0) {
        std::iota(parent.begin(), parent.end(), 0);
    }

    std::pair<int, unsigned char> find(int x) {
        if (parent[x] == x) return {x, 0};
        auto root = find(parent[x]);
        parity_to_parent[x] ^= root.second;
        parent[x] = root.first;
        return {parent[x], parity_to_parent[x]};
    }

    bool unite(int a, int b, unsigned char xor_value) {
        auto fa = find(a);
        auto fb = find(b);
        if (fa.first == fb.first) {
            if ((fa.second ^ fb.second) != xor_value) ok = false;
            return ok;
        }

        if (rank[fa.first] < rank[fb.first]) std::swap(fa, fb);
        parent[fb.first] = fa.first;
        parity_to_parent[fb.first] = fa.second ^ fb.second ^ xor_value;
        if (rank[fa.first] == rank[fb.first]) ++rank[fa.first];
        return true;
    }
};

// Rows of the forms a*x = rhs (a fixed value), x_i - x_j = 0 and x_i + x_j = 1 are recorded in the union-find and
// need no arithmetic at check time; returns false for any other row (kept as a generic row).  Inconsistencies set
// dsu.ok = false.
static bool try_absorb_affine_row(const Row& row, DSU& dsu) {
    if (row.vars.empty()) {
        if (row.rhs != 0) dsu.ok = false;
        return true;
    }

    std::vector<int> coeffs = row.coeffs;
    int rhs = row.rhs;
    if (coeffs[0] < 0) {
        for (int& coeff : coeffs) coeff = -coeff;
        rhs = -rhs;
    }

    if (coeffs.size() == 1) {
        int a = coeffs[0];
        if (a == 0) {
            if (rhs != 0) dsu.ok = false;
            return true;
        }
        if (rhs % a != 0) return false;
        int value = rhs / a;
        if (value < 0 || value > 1) return false;
        dsu.unite(row.vars[0] + 1, 0, static_cast<unsigned char>(value));
        return true;
    }

    if (coeffs.size() == 2) {
        int a = coeffs[0];
        int b = coeffs[1];
        if (a == -b && rhs == 0) {
            dsu.unite(row.vars[0] + 1, row.vars[1] + 1, 0);
            return true;
        }
        if (a == b && rhs == a) {
            dsu.unite(row.vars[0] + 1, row.vars[1] + 1, 1);
            return true;
        }
    }

    return false;
}

// Compile one classifier system: parse it, absorb its affine rows into a DSU, then emit one fixed check per
// variable that is tied to the constant node and one relation check per further variable of every DSU class (all
// relative to the first variable of the class, the "anchor"); implications and the remaining rows are kept as such.
static CompiledProperty compile_property(const PropertyInput& input, int expected_nvars) {
    Model model = load_model(input.path);
    if (model.nvars > expected_nvars) {
        throw std::runtime_error(
            "Property variable count mismatch for " + input.path + ": expected " +
            std::to_string(expected_nvars) + " or fewer, got " + std::to_string(model.nvars)
        );
    }

    CompiledProperty property;
    property.name = input.name;
    property.path = input.path;
    property.nrows = model.nrows;
    for (const auto& fixed : model.fixed_assignments) {
        property.fixed_checks.push_back({fixed.first, fixed.second});
    }
    for (int v = 0; v < model.nvars; ++v) {
        for (const auto& implied : model.implications_when_one[v]) {
            if (implied.second == 1) property.implication_checks.push_back({v, implied.first});
        }
        for (const auto& implied : model.implications_when_zero[v]) {
            if (implied.second == 0) property.implication_checks.push_back({implied.first, v});
        }
    }

    DSU dsu(expected_nvars + 1);
    for (int r = 0; r < model.nrows; ++r) {
        Row row;
        row.rhs = model.rhs[r];
        for (int i = model.row_offsets[r]; i < model.row_offsets[r + 1]; ++i) {
            row.vars.push_back(model.all_vars[i]);
            row.coeffs.push_back(model.all_coeffs[i]);
        }
        if (!try_absorb_affine_row(row, dsu)) property.generic_rows.push_back(std::move(row));
    }

    if (!dsu.ok) {
        property.always_false = true;
        property.generic_rows.clear();
        return property;
    }

    const auto const_info = dsu.find(0);
    const int const_root = const_info.first;
    const unsigned char const_parity_to_root = const_info.second;
    std::unordered_map<int, int> anchor_by_root;
    std::unordered_map<int, unsigned char> anchor_parity;

    for (int v = 0; v < expected_nvars; ++v) {
        auto fv = dsu.find(v + 1);
        int root = fv.first;
        unsigned char parity_to_root = fv.second;

        auto it = anchor_by_root.find(root);
        if (it == anchor_by_root.end()) {
            anchor_by_root[root] = v;
            anchor_parity[root] = parity_to_root;
            if (root == const_root) {
                // DSU parity is recorded relative to the component root, not relative to the
                // distinguished constant node 0. If node 0 is not itself the root, we need to
                // translate through the constant node's parity to recover the actual fixed value.
                property.fixed_checks.push_back({
                    v,
                    static_cast<unsigned char>(parity_to_root ^ const_parity_to_root),
                });
            }
            continue;
        }

        unsigned char xor_value = static_cast<unsigned char>(anchor_parity[root] ^ parity_to_root);
        property.relation_checks.push_back({it->second, v, xor_value});
    }

    return property;
}
