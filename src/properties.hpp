// Classifier ("additional property") systems.
//
// An additional property is an equation system over the same variables as the base system.  It is not searched:
// every complete solution of the base system is tested against it, and the result becomes one bit of the solution's
// mask.  To make the test cheap, compile_property() turns the system into
//   fixed checks        x_v = c
//   relation checks     x_a xor x_b = c        (from the affine rows a*x = c, x_a - x_b = 0 and x_a + x_b = 1,
//                                              closed transitively with a union-find with parity)
//   implication checks  x_a = 1 => x_b = 1
//   generic rows        evaluated arithmetically (every row of another form)
// A system whose affine rows are already inconsistent is marked always_false.
//
// The union-find (ParityDSU) has a distinguished node 0 standing for the constant 0; variable v is node v+1, and the
// parity between two nodes of a class records whether their values are equal (0) or complementary (1).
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
    int xor_value = 0;
};

struct ImplicationCheck {
    int when_one = 0;   // if x_{when_one} = 1 ...
    int then_one = 0;   // ... then x_{then_one} = 1
};

struct CompiledProperty {
    std::string name;
    std::string path;
    int nrows = 0;
    bool always_false = false;
    std::vector<Literal> fixed_checks;
    std::vector<RelationCheck> relation_checks;
    std::vector<ImplicationCheck> implication_checks;
    std::vector<Row> generic_rows;

    // Does the complete assignment x satisfy the property?
    bool check(const std::vector<signed char>& x) const {
        if (always_false) return false;
        for (const Literal& fixed : fixed_checks) {
            if (x[fixed.var] != fixed.value) return false;
        }
        for (const RelationCheck& relation : relation_checks) {
            if ((x[relation.a] ^ x[relation.b]) != relation.xor_value) return false;
        }
        for (const ImplicationCheck& implication : implication_checks) {
            if (x[implication.when_one] == 1 && x[implication.then_one] == 0) return false;
        }
        for (const Row& row : generic_rows) {
            int sum = 0;
            for (const Term& term : row.terms) sum += term.coeff * x[term.var];
            if (sum != row.rhs) return false;
        }
        return true;
    }
};

// Union-find over Boolean values with parity: unite(a, b, p) records x_a xor x_b = p.
struct ParityDSU {
    std::vector<int> parent;
    std::vector<unsigned char> rank;
    std::vector<unsigned char> parity_to_parent;
    bool consistent = true;

    explicit ParityDSU(int n) : parent(n), rank(n, 0), parity_to_parent(n, 0) {
        std::iota(parent.begin(), parent.end(), 0);
    }

    // The root of x and the parity between x and the root (with path compression).
    std::pair<int, int> find(int x) {
        int root = x;
        int parity = 0;
        while (parent[root] != root) {
            parity ^= parity_to_parent[root];
            root = parent[root];
        }
        // second pass: point every node on the path at the root with its parity to the root
        int node = x;
        int parity_to_root = parity;
        while (parent[node] != root && node != root) {
            const int next = parent[node];
            const int next_parity = parity_to_root ^ parity_to_parent[node];
            parent[node] = root;
            parity_to_parent[node] = static_cast<unsigned char>(parity_to_root);
            node = next;
            parity_to_root = next_parity;
        }
        return {root, parity};
    }

    // Record x_a xor x_b = xor_value; returns false (and marks the structure inconsistent) on a contradiction.
    bool unite(int a, int b, int xor_value) {
        auto [ra, pa] = find(a);
        auto [rb, pb] = find(b);
        if (ra == rb) {
            if ((pa ^ pb) != xor_value) consistent = false;
            return consistent;
        }
        if (rank[ra] < rank[rb]) {
            std::swap(ra, rb);
            std::swap(pa, pb);
        }
        parent[rb] = ra;
        parity_to_parent[rb] = static_cast<unsigned char>(pa ^ pb ^ xor_value);
        if (rank[ra] == rank[rb]) ++rank[ra];
        return true;
    }
};

// Record a row in the union-find if it is of one of the forms  a*x = rhs  (a fixed value),  x_i - x_j = 0,
// x_i + x_j = 1  (up to a common sign).  Returns false for any other row (which then stays a generic row).
// An empty row with a non-zero right-hand side makes the structure inconsistent.
inline bool absorb_affine_row(const Row& row, ParityDSU& dsu) {
    if (row.terms.empty()) {
        if (row.rhs != 0) dsu.consistent = false;
        return true;
    }
    const int sign = row.terms[0].coeff < 0 ? -1 : 1;
    const int rhs = sign * row.rhs;

    if (row.terms.size() == 1) {
        const int a = sign * row.terms[0].coeff;
        if (rhs % a != 0) {
            dsu.consistent = false;   // a*x = rhs with rhs not a multiple of a: never satisfied
            return true;
        }
        const int value = rhs / a;
        if (value < 0 || value > 1) {
            dsu.consistent = false;
            return true;
        }
        dsu.unite(row.terms[0].var + 1, 0, value);
        return true;
    }
    if (row.terms.size() == 2) {
        const int a = sign * row.terms[0].coeff;
        const int b = sign * row.terms[1].coeff;
        if (a == -b && rhs == 0) {   // x_i - x_j = 0
            dsu.unite(row.terms[0].var + 1, row.terms[1].var + 1, 0);
            return true;
        }
        if (a == b && rhs == a) {    // x_i + x_j = 1 (times a)
            dsu.unite(row.terms[0].var + 1, row.terms[1].var + 1, 1);
            return true;
        }
    }
    return false;
}

// Compile one classifier system (see the file comment).  Every variable tied to the constant node gives a fixed
// check; every further variable of a union-find class gives a relation check against the first variable of the
// class; the implications and the rows that are not affine are kept as such.
inline CompiledProperty compile_property(const PropertyInput& input, int base_nvars) {
    Model model = load_model(input.path);
    if (model.nvars > base_nvars) {
        throw std::runtime_error("Property " + input.path + " uses " + std::to_string(model.nvars) +
                                 " variables, the base system only " + std::to_string(base_nvars));
    }

    CompiledProperty property;
    property.name = input.name;
    property.path = input.path;
    property.nrows = model.nrows();

    ParityDSU dsu(base_nvars + 1);
    for (const Row& row : model.rows) {
        if (!absorb_affine_row(row, dsu)) property.generic_rows.push_back(row);
    }
    // every "x_i <= x_j" line is recorded as two implications (x_i = 1 => x_j = 1 and x_j = 0 => x_i = 0); one
    // check per line suffices
    for (const Implication& implication : model.implications) {
        if (implication.when.value == 1 && implication.then.value == 1) {
            property.implication_checks.push_back(ImplicationCheck{implication.when.var, implication.then.var});
        }
    }
    if (!dsu.consistent) {
        property.always_false = true;
        property.generic_rows.clear();
        property.implication_checks.clear();
        return property;
    }

    const auto [const_root, const_parity] = dsu.find(0);
    std::unordered_map<int, Literal> anchor_of_root;   // root -> (first variable of the class, its parity to the root)
    for (int v = 0; v < base_nvars; ++v) {
        const auto [root, parity] = dsu.find(v + 1);
        if (root == const_root) {
            property.fixed_checks.push_back(Literal{v, parity ^ const_parity});
            continue;
        }
        auto it = anchor_of_root.find(root);
        if (it == anchor_of_root.end()) {
            anchor_of_root[root] = Literal{v, parity};
        } else {
            property.relation_checks.push_back(RelationCheck{it->second.var, v, it->second.value ^ parity});
        }
    }
    return property;
}
