// The equation system.
//
// Unknowns are Boolean variables x_1, x_2, ... (1-based in the text format; internally x_w is variable w-1).
// A system is a text file with one relation per line, in exactly the syntax written by the generator
// (tools/generate_functional_equation_system.py); white space is ignored:
//
//   sum '=' integer          linear equality, e.g.  x_7 + x_56 - 2*x_448 = 1
//   variable '<=' variable   implication between 0/1 values: x_i <= x_j means x_i = 1 => x_j = 1
//
//   sum      := '0' | ['-'] term { ('+' | '-') term }       ("0 = c" states a constant relation)
//   term     := [integer '*'] variable
//   variable := 'x_' integer                                (the integer is at least 1)
//   integer  := ['-'] digit+                                (negative only on the right-hand side)
//
// Coefficients of a repeated variable are merged and zero coefficients dropped; "0 = 0" (or a sum that cancels to
// 0 = 0) is a tautology and gives no row, "0 = c" with c != 0 gives an empty row that makes the system
// unsatisfiable, "x_i <= x_i" gives nothing.  Every variable mentioned in a file counts as an unknown, also when
// its line turned out to be a tautology.  Anything else is an error, x_0 in particular: truth-table entry 0 is not
// an unknown (the generator eliminates x_0 = f(0...0) = 0 and x_{2^n-1} = f(1...1) = 1).
//
// load_model() reads such a file into a Model: the rows (terms sorted by variable) and the implications.  The Model
// is a plain description of the system; search.hpp compiles it into the form used by the search.
#pragma once
#include "common.hpp"

struct Term {
    int var = 0;
    int coeff = 0;
    friend bool operator==(const Term&, const Term&) = default;
};

// sum of coeff * x_var over the terms = rhs
struct Row {
    std::vector<Term> terms;
    int rhs = 0;
};

// when.var = when.value  =>  then.var = then.value
struct Implication {
    Literal when;
    Literal then;
};

struct Model {
    int nvars = 0;
    std::vector<Row> rows;
    std::vector<Implication> implications;

    int nrows() const { return static_cast<int>(rows.size()); }
};

// The result of parsing one line: a row, or the two implications of an "x_i <= x_j" line, or nothing.  max_var is the
// largest variable mentioned on the line (-1 if none).
struct ParsedLine {
    std::vector<Row> rows;
    std::vector<Implication> implications;
    int max_var = -1;
};

namespace parsing {

struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
};

[[noreturn]] inline void fail(const std::string& line, const std::string& what) {
    throw Error("Cannot parse \"" + line + "\": " + what);
}

inline std::string strip_spaces(const std::string& line) {
    std::string out;
    for (char ch : line) {
        if (!std::isspace(static_cast<unsigned char>(ch))) out.push_back(ch);
    }
    return out;
}

// Digits at s[pos...]; advances pos.  Returns -1 when there is no digit, -2 when the number does not fit an int.
inline long long read_digits(const std::string& s, std::size_t& pos) {
    if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos]))) return -1;
    long long value = 0;
    while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) {
        value = 10 * value + (s[pos] - '0');
        if (value > std::numeric_limits<int>::max()) return -2;
        ++pos;
    }
    return value;
}

// 'x_' integer at s[pos...]; advances pos; returns the 0-based variable and records it in max_var.
inline int read_variable(const std::string& s, std::size_t& pos, const std::string& line, int& max_var) {
    if (s.compare(pos, 2, "x_") != 0) fail(line, "expected a variable x_<n> at position " + std::to_string(pos));
    pos += 2;
    const long long index = read_digits(s, pos);
    if (index == -1) fail(line, "expected a variable index after x_");
    if (index == -2) fail(line, "variable index too large");
    if (index == 0) fail(line, "x_0 is not an unknown (truth-table indices are 1-based; x_0 = f(0...0) is eliminated)");
    max_var = std::max(max_var, static_cast<int>(index) - 1);
    return static_cast<int>(index) - 1;
}

// A whole string that is a sum of terms (or the literal 0); returns the terms with merged coefficients, sorted by
// variable, zero coefficients dropped.
inline std::vector<Term> read_sum(const std::string& s, const std::string& line, int& max_var) {
    if (s == "0") return {};
    if (s.empty()) fail(line, "empty left-hand side");
    std::map<int, long long> coeff_of;
    std::size_t pos = 0;
    while (pos < s.size()) {
        int sign = +1;
        if (s[pos] == '-') {
            sign = -1;
            ++pos;
        } else if (s[pos] == '+') {
            if (pos == 0) fail(line, "a sum does not start with '+'");
            ++pos;
        } else if (pos != 0) {
            fail(line, "expected '+' or '-' at position " + std::to_string(pos));
        }
        long long coeff = 1;
        if (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) {
            coeff = read_digits(s, pos);
            if (coeff == -2) fail(line, "coefficient too large");
            if (pos >= s.size() || s[pos] != '*') fail(line, "expected '*' after the coefficient at position " + std::to_string(pos));
            ++pos;
        }
        const int var = read_variable(s, pos, line, max_var);
        coeff_of[var] += sign * coeff;
    }
    std::vector<Term> terms;
    for (const auto& [var, coeff] : coeff_of) {
        if (coeff == 0) continue;
        if (coeff > std::numeric_limits<int>::max() || coeff < std::numeric_limits<int>::min()) fail(line, "coefficient too large");
        terms.push_back(Term{var, static_cast<int>(coeff)});
    }
    return terms;
}

// A whole string that is an optionally negative integer.
inline int read_integer(const std::string& s, const std::string& line) {
    std::size_t pos = 0;
    int sign = +1;
    if (pos < s.size() && s[pos] == '-') {
        sign = -1;
        ++pos;
    }
    const long long value = read_digits(s, pos);
    if (value == -2) fail(line, "right-hand side too large");
    if (value < 0 || pos != s.size()) fail(line, "expected an integer right-hand side, got \"" + s + "\"");
    return static_cast<int>(sign * value);
}

}  // namespace parsing

// Parse one text line (see the grammar in the file comment).
inline ParsedLine parse_line(const std::string& line) {
    using namespace parsing;
    ParsedLine out;
    const std::string s = strip_spaces(line);
    if (s.empty()) return out;

    const std::size_t leq = s.find("<=");
    if (leq != std::string::npos) {
        std::size_t pos = 0;
        const int lhs = read_variable(s, pos, line, out.max_var);
        if (pos != leq) fail(line, "expected a single variable before <=");
        pos = leq + 2;
        const int rhs = read_variable(s, pos, line, out.max_var);
        if (pos != s.size()) fail(line, "unexpected characters after the implication");
        if (lhs == rhs) return out;   // x <= x: tautology
        out.implications.push_back(Implication{Literal{lhs, 1}, Literal{rhs, 1}});
        out.implications.push_back(Implication{Literal{rhs, 0}, Literal{lhs, 0}});
        return out;
    }

    const std::size_t eq = s.find('=');
    if (eq == std::string::npos) fail(line, "no relation operator (= or <=)");
    if (s.find('=', eq + 1) != std::string::npos) fail(line, "more than one '='");
    std::vector<Term> terms = read_sum(s.substr(0, eq), line, out.max_var);
    const int rhs = read_integer(s.substr(eq + 1), line);
    if (terms.empty() && rhs == 0) return out;   // 0 = 0: tautology
    out.rows.push_back(Row{std::move(terms), rhs});
    return out;
}

// Read a whole equation file into a Model.
inline Model load_model(const std::string& filename) {
    std::ifstream in(filename);
    if (!in) throw std::runtime_error("Cannot open file: " + filename);

    Model model;
    int max_var = -1;
    std::string line;
    int line_number = 0;
    while (std::getline(in, line)) {
        ++line_number;
        ParsedLine parsed;
        try {
            parsed = parse_line(line);
        } catch (const parsing::Error& error) {
            throw std::runtime_error(filename + ":" + std::to_string(line_number) + ": " + error.what());
        }
        max_var = std::max(max_var, parsed.max_var);
        for (Row& row : parsed.rows) model.rows.push_back(std::move(row));
        for (const Implication& implication : parsed.implications) model.implications.push_back(implication);
    }
    model.nvars = max_var + 1;
    return model;
}
