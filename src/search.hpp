// The search: a SearchSystem (the read-only form of a Model shared by all workers) and a WorkerState (the
// mutable state of one worker: current assignment, per-row slacks, propagation queue, undo trail).
//
// Row bookkeeping.  For a row  sum_i c_i x_i = rhs  with the assigned variables A and the unassigned ones U let
//   T = rhs - sum_{i in A} c_i x_i        (what the unassigned part still has to contribute),
//   N = sum_{i in U, c_i < 0} c_i         (the least the unassigned part can contribute),
//   P = sum_{i in U, c_i > 0} c_i         (the most).
// The row can still be satisfied only if N <= T <= P (the interval bounds the attainable sums, which may have gaps).
// The state keeps the two slacks
//   slack[0] = T - N   and   slack[1] = P - T,
// both non-negative whenever the row is still satisfiable, with slack[0] + slack[1] = sum_{i in U} |c_i|.  Assigning x_i moves
// exactly one slack down by |c_i|:  the value 0 consumes slack[1] if c_i > 0 and slack[0] if c_i < 0, the value 1
// consumes the other one ("side_of_zero" of an Occurrence is the slack consumed by the value 0).  A value is
// impossible for x_i if |c_i| exceeds the slack it would consume (a sufficient test, not a complete one); if this
// excludes both values the row is violated, if it excludes exactly one, the other is forced.  The test cannot fire while both slacks are at least the
// largest |c| in the row, so only rows whose slack dropped below it are queued for propagation.
//
// Propagation (WorkerState::propagate) runs to a fixpoint: a row is re-queued whenever one of its slacks drops
// below the largest coefficient, also when that happens while it is being examined.  Per row the unassigned terms
// are found with a 64-bit mask of open positions (rows longer than 64 terms are scanned in full).
//
// Undo replays the trail of assigned variables backwards, restoring the slacks and open masks arithmetically; no
// snapshots are taken.
#pragma once
#include "common.hpp"
#include "model.hpp"

struct SearchSystem {
    // One occurrence of a variable in a row, as seen from the variable.
    struct Occurrence {
        int row = 0;
        int magnitude = 0;      // |coefficient|
        int side_of_zero = 0;   // the slack consumed by assigning the value 0 (1 if the coefficient is positive)
        int position = 0;       // index of the term inside the row (capped at 63, only used for the open mask)
    };

    int nvars = 0;
    int nrows = 0;
    std::vector<int> row_begin;                  // terms of row r: terms[row_begin[r] ... row_begin[r+1])
    std::vector<Term> terms;
    std::vector<int> rhs;
    std::vector<int> row_max_magnitude;          // largest |coefficient| of the row (0 for an empty row)
    std::vector<int> var_begin;                  // occurrences of v: occurrences[var_begin[v] ... var_begin[v+1])
    std::vector<Occurrence> occurrences;
    std::vector<int> var_order;                  // static branching order (see below)
    std::vector<std::vector<Literal>> implied_by_zero;   // implied_by_zero[v]: literals implied by x_v = 0
    std::vector<std::vector<Literal>> implied_by_one;
    bool has_implications = false;

    // The branching order is static: variables sorted by the sum of |coefficients| over their rows (most constrained
    // first), then by the number of rows, then by index.  Among the reasonable orders this one is near the best on
    // the NCCA systems (a few percent apart); the reverse order is catastrophically slower.
    explicit SearchSystem(const Model& model) : nvars(model.nvars), nrows(model.nrows()) {
        row_begin.push_back(0);
        std::vector<int> weight(nvars, 0);
        std::vector<int> degree(nvars, 0);
        for (const Row& row : model.rows) {
            int max_magnitude = 0;
            for (const Term& term : row.terms) {
                terms.push_back(term);
                weight[term.var] += std::abs(term.coeff);
                degree[term.var] += 1;
                max_magnitude = std::max(max_magnitude, std::abs(term.coeff));
            }
            rhs.push_back(row.rhs);
            row_max_magnitude.push_back(max_magnitude);
            row_begin.push_back(static_cast<int>(terms.size()));
        }

        var_begin.assign(nvars + 1, 0);
        for (int v = 0; v < nvars; ++v) var_begin[v + 1] = var_begin[v] + degree[v];
        occurrences.resize(terms.size());
        std::vector<int> next(var_begin.begin(), var_begin.end() - 1);
        for (int r = 0; r < nrows; ++r) {
            for (int i = row_begin[r]; i < row_begin[r + 1]; ++i) {
                const Term& term = terms[i];
                occurrences[next[term.var]++] = Occurrence{r, std::abs(term.coeff), term.coeff > 0 ? 1 : 0,
                                                           std::min(i - row_begin[r], 63)};
            }
        }

        var_order.resize(nvars);
        std::iota(var_order.begin(), var_order.end(), 0);
        std::sort(var_order.begin(), var_order.end(), [&](int a, int b) {
            if (weight[a] != weight[b]) return weight[a] > weight[b];
            if (degree[a] != degree[b]) return degree[a] > degree[b];
            return a < b;
        });

        implied_by_zero.assign(nvars, {});
        implied_by_one.assign(nvars, {});
        for (const Implication& implication : model.implications) {
            auto& bucket = (implication.when.value == 0) ? implied_by_zero : implied_by_one;
            bucket[implication.when.var].push_back(implication.then);
            has_implications = true;
        }
    }
};

struct WorkerState {
    struct RowState {
        int slack[2] = {0, 0};
        int max_magnitude = 0;
        bool scan_all = false;   // more than 64 terms: the open mask is not maintained, scans check every term
        uint64_t open = 0;       // bit k set iff term k of the row is unassigned
    };

    const SearchSystem* S;
    std::vector<signed char> x;     // -1 unassigned, 0 or 1
    std::vector<RowState> row;
    std::vector<int> queue;         // rows to examine (propagate() drains it)
    std::vector<char> in_queue;
    std::vector<int> trail;         // assigned variables in order of assignment

    explicit WorkerState(const SearchSystem& system) : S(&system) {
        x.assign(S->nvars, -1);
        row.resize(S->nrows);
        in_queue.assign(S->nrows, 0);
        for (int r = 0; r < S->nrows; ++r) {
            int least = 0, most = 0;
            for (int i = S->row_begin[r]; i < S->row_begin[r + 1]; ++i) {
                const int c = S->terms[i].coeff;
                if (c > 0) most += c;
                else least += c;
            }
            const int length = S->row_begin[r + 1] - S->row_begin[r];
            RowState& rs = row[r];
            rs.slack[0] = S->rhs[r] - least;
            rs.slack[1] = most - S->rhs[r];
            rs.max_magnitude = S->row_max_magnitude[r];
            rs.scan_all = length > 64;
            rs.open = rs.scan_all ? ~uint64_t(0) : (length == 64 ? ~uint64_t(0) : ((uint64_t(1) << length) - 1));
        }
        queue.reserve(S->nrows);
        trail.reserve(S->nvars);
    }

    // Position on the trail; undo(mark) returns to it.
    std::size_t mark() const { return trail.size(); }

    // Start a search node: forget the queue of the previous node.
    void begin_node() {
        for (int r : queue) in_queue[r] = 0;
        queue.clear();
    }

    // Assign x_v = value, update the rows of v, queue the rows that may now force something, follow the
    // implications of the literal.  Returns false if a row becomes unsatisfiable (the state is still consistent
    // and undo() restores it).
    bool assign(int v, int value) {
        if (x[v] != -1) return x[v] == value;
        x[v] = static_cast<signed char>(value);
        trail.push_back(v);

        bool violated = false;
        for (int k = S->var_begin[v], end = S->var_begin[v + 1]; k < end; ++k) {
            const SearchSystem::Occurrence& occ = S->occurrences[k];
            RowState& rs = row[occ.row];
            const int slack = (rs.slack[occ.side_of_zero ^ value] -= occ.magnitude);
            rs.open &= ~(uint64_t(1) << occ.position);
            violated |= slack < 0;
            if (slack < rs.max_magnitude && !in_queue[occ.row]) {
                in_queue[occ.row] = 1;
                queue.push_back(occ.row);
            }
        }
        if (violated) return false;

        if (S->has_implications) {
            const auto& implied = (value == 0) ? S->implied_by_zero[v] : S->implied_by_one[v];
            for (const Literal& literal : implied) {
                if (!assign(literal.var, literal.value)) return false;
            }
        }
        return true;
    }

    // Drain the queue, assigning every forced variable, until no row can force anything more.
    // Returns false on a contradiction.
    bool propagate() {
        for (std::size_t head = 0; head < queue.size(); ++head) {
            const int r = queue[head];
            in_queue[r] = 0;
            if (!settle_row(r)) return false;
        }
        return true;
    }

    // Check every row and propagate all of them once (the root of the search).  Returns false if the system has no
    // solution.
    bool initialise_root() {
        begin_node();
        for (int r = 0; r < S->nrows; ++r) {
            if (row[r].slack[0] < 0 || row[r].slack[1] < 0) return false;
            if (!in_queue[r]) {
                in_queue[r] = 1;
                queue.push_back(r);
            }
        }
        return propagate();
    }

    // Return to the state at the given mark: unassign the variables assigned since, restoring slacks and masks.
    void undo(std::size_t mark) {
        for (std::size_t i = trail.size(); i-- > mark;) {
            const int v = trail[i];
            const int value = x[v];
            x[v] = -1;
            for (int k = S->var_begin[v], end = S->var_begin[v + 1]; k < end; ++k) {
                const SearchSystem::Occurrence& occ = S->occurrences[k];
                RowState& rs = row[occ.row];
                rs.slack[occ.side_of_zero ^ value] += occ.magnitude;
                rs.open |= uint64_t(1) << occ.position;
            }
        }
        trail.resize(mark);
    }

private:
    // Examine the unassigned terms of row r as long as the row can force something; assign the forced values.
    bool settle_row(int r) {
        RowState& rs = row[r];
        const int begin = S->row_begin[r];
        const int end = S->row_begin[r + 1];
        for (;;) {
            if (rs.slack[0] >= rs.max_magnitude && rs.slack[1] >= rs.max_magnitude) return true;
            bool changed = false;
            if (rs.scan_all) {
                for (int i = begin; i < end; ++i) {
                    if (x[S->terms[i].var] != -1) continue;
                    if (!settle_term(rs, i, changed)) return false;
                }
            } else {
                for (uint64_t todo = rs.open; todo; todo &= todo - 1) {
                    const int k = __builtin_ctzll(todo);
                    if (!((rs.open >> k) & 1)) continue;   // assigned meanwhile (through an implication)
                    if (!settle_term(rs, begin + k, changed)) return false;
                }
            }
            if (!changed) return true;   // a full pass without a new assignment: nothing more to force
        }
    }

    // Term i of a row whose variable is unassigned: assign it if only one value keeps the row satisfiable.
    bool settle_term(RowState& rs, int i, bool& changed) {
        const Term& term = S->terms[i];
        const int magnitude = std::abs(term.coeff);
        const int side_of_zero = term.coeff > 0 ? 1 : 0;
        const bool zero_impossible = magnitude > rs.slack[side_of_zero];
        const bool one_impossible = magnitude > rs.slack[side_of_zero ^ 1];
        if (zero_impossible && one_impossible) return false;
        if (zero_impossible || one_impossible) {
            if (!assign(term.var, zero_impossible ? 1 : 0)) return false;
            changed = true;
        }
        return true;
    }
};
