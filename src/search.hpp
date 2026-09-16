// The search state of one worker (one thread / one OpenMP task).
//
// x[v] is -1 (unassigned), 0 or 1.  For every row r the state keeps
//   target[r]   = rhs minus the contribution of the assigned variables,
//   pos_rem[r]  = sum of the positive coefficients of the unassigned variables (the maximum the rest can still add),
//   neg_rem[r]  = sum of the negative coefficients of the unassigned variables (the minimum).
// A row is satisfiable iff neg_rem <= target <= pos_rem; assign_var() maintains the three numbers incrementally,
// fails as soon as a row becomes unsatisfiable, follows the implications of the assigned value, and queues the
// touched rows.  propagate() drains the queue: for every unassigned variable of a queued row it checks whether the
// value 0 and the value 1 each leave the row satisfiable; if only one does, the variable is assigned (which may queue
// more rows); if none does, the branch is dead.  All changes are recorded on two trails (variables; row snapshots,
// one per row per search node thanks to the stamp) so that undo() restores the state of the parent node in O(changes).
// Copying a WorkerState gives an independent search state (used when a subtree becomes an OpenMP task).
#pragma once
#include "common.hpp"
#include "model.hpp"

struct WorkerState {
    const Model* M;
    std::vector<signed char> x;
    std::vector<int> target;
    std::vector<int> pos_rem;
    std::vector<int> neg_rem;
    std::vector<int> queue;
    std::vector<int> row_seen;
    std::vector<int> row_saved;
    std::vector<int> var_trail;

    struct RowSnap {
        int r;
        int t;
        int p;
        int n;
    };

    std::vector<RowSnap> row_trail;
    int stamp = 1;

    explicit WorkerState(const Model& model) : M(&model) {
        x.assign(M->nvars, -1);
        target.assign(M->nrows, 0);
        pos_rem.assign(M->nrows, 0);
        neg_rem.assign(M->nrows, 0);
        row_seen.assign(M->nrows, 0);
        row_saved.assign(M->nrows, 0);

        for (int r = 0; r < M->nrows; ++r) {
            target[r] = M->rhs[r];
            int p = 0;
            int n = 0;
            for (int i = M->row_offsets[r]; i < M->row_offsets[r + 1]; ++i) {
                int c = M->all_coeffs[i];
                if (c > 0) p += c;
                else n += c;
            }
            pos_rem[r] = p;
            neg_rem[r] = n;
        }

        queue.reserve(M->nrows);
        var_trail.reserve(M->nvars);
        row_trail.reserve(M->nrows);
    }

    inline bool assign_var(int v, int val) {
        if (x[v] != -1) return x[v] == val;
        x[v] = static_cast<signed char>(val);
        var_trail.push_back(v);

        for (const auto& rc : M->var_adj[v]) {
            int r = rc.first;
            int c = rc.second;
            if (row_saved[r] != stamp) {
                row_saved[r] = stamp;
                row_trail.push_back({r, target[r], pos_rem[r], neg_rem[r]});
            }
            target[r] -= c * val;
            if (c > 0) pos_rem[r] -= c;
            else neg_rem[r] -= c;
            if (target[r] < neg_rem[r] || target[r] > pos_rem[r]) return false;
            if (row_seen[r] != stamp) {
                row_seen[r] = stamp;
                queue.push_back(r);
            }
        }
        const auto& implications = (val == 0) ? M->implications_when_zero[v] : M->implications_when_one[v];
        for (const auto& implied : implications) {
            if (!assign_var(implied.first, static_cast<int>(implied.second))) return false;
        }
        return true;
    }

    bool propagate() {
        std::size_t head = 0;
        while (head < queue.size()) {
            int r = queue[head++];
            int mc = M->row_max_coeff[r];
            for (int i = M->row_offsets[r]; i < M->row_offsets[r + 1]; ++i) {
                int v = M->all_vars[i];
                if (x[v] != -1) continue;
                int c = M->all_coeffs[i];
                int t = target[r];
                int p = pos_rem[r];
                int n = neg_rem[r];
                if (t > n + mc - 1 && t < p - mc + 1) continue;
                bool ok0 = (t >= n + (c < 0 ? -c : 0) && t <= p - (c > 0 ? c : 0));
                bool ok1 = (t - c >= n + (c < 0 ? -c : 0) && t - c <= p - (c > 0 ? c : 0));
                if (!ok0 && !ok1) return false;
                if (!ok0 || !ok1) {
                    if (!assign_var(v, ok1 ? 1 : 0)) return false;
                }
            }
        }
        return true;
    }

    void undo(std::size_t v_cp, std::size_t r_cp) {
        for (std::size_t i = var_trail.size(); i-- > v_cp;) x[var_trail[i]] = -1;
        var_trail.resize(v_cp);
        for (std::size_t i = row_trail.size(); i-- > r_cp;) {
            const auto& snap = row_trail[i];
            target[snap.r] = snap.t;
            pos_rem[snap.r] = snap.p;
            neg_rem[snap.r] = snap.n;
        }
        row_trail.resize(r_cp);
    }
};
