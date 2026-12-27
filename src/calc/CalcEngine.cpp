// SPDX-License-Identifier: GPL-2.0-or-later
#include "CalcEngine.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace tinexus::calc {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kEuler = 2.71828182845904523536;

enum class TokType {
    Number,
    Ident,
    Op,
    LParen,
    RParen,
    Comma,
    Percent,
    Factorial
};

struct Token {
    TokType type{TokType::Number};
    double num{0.0};
    std::string text;
};

std::string normalize_utf8_ops(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        // UTF-8 '×' (C3 97)
        if (c == 0xC3 && i + 1 < raw.size() && static_cast<unsigned char>(raw[i + 1]) == 0x97) {
            out.push_back('*');
            ++i;
            continue;
        }
        // UTF-8 '÷' (C3 B7)
        if (c == 0xC3 && i + 1 < raw.size() && static_cast<unsigned char>(raw[i + 1]) == 0xB7) {
            out.push_back('/');
            ++i;
            continue;
        }
        // UTF-8 '−' (E2 88 92)
        if (c == 0xE2 && i + 2 < raw.size() &&
            static_cast<unsigned char>(raw[i + 1]) == 0x88 &&
            static_cast<unsigned char>(raw[i + 2]) == 0x92) {
            out.push_back('-');
            i += 2;
            continue;
        }
        // UTF-8 '√' (E2 88 9A)
        if (c == 0xE2 && i + 2 < raw.size() &&
            static_cast<unsigned char>(raw[i + 1]) == 0x88 &&
            static_cast<unsigned char>(raw[i + 2]) == 0x9A) {
            out.append("sqrt");
            i += 2;
            continue;
        }
        // UTF-8 'π' (CF 80)
        if (c == 0xCF && i + 1 < raw.size() && static_cast<unsigned char>(raw[i + 1]) == 0x80) {
            out.append("pi");
            ++i;
            continue;
        }
        out.push_back(static_cast<char>(c));
    }
    return out;
}

bool tokenize(const std::string& input, std::vector<Token>& tokens, std::string& err) {
    const std::string s = normalize_utf8_ops(input);
    size_t i = 0;
    const size_t n = s.size();

    auto need_implicit_mul = [&](const std::vector<Token>& t) -> bool {
        if (t.empty()) return false;
        const TokType prev = t.back().type;
        return prev == TokType::Number || prev == TokType::RParen ||
               prev == TokType::Percent || prev == TokType::Factorial;
    };

    while (i < n) {
        const char ch = s[i];
        if (std::isspace(static_cast<unsigned char>(ch))) {
            ++i;
            continue;
        }

        if (std::isdigit(static_cast<unsigned char>(ch)) || ch == '.') {
            if (!tokens.empty() && tokens.back().type == TokType::Percent) {
                err = "Unexpected number after %";
                return false;
            }
            if (need_implicit_mul(tokens)) {
                tokens.push_back({TokType::Op, 0.0, "*"});
            }
            size_t start = i;
            bool seen_dot = false;
            bool seen_exp = false;
            while (i < n) {
                const char c = s[i];
                if (std::isdigit(static_cast<unsigned char>(c))) {
                    ++i;
                } else if (c == '.') {
                    if (seen_dot || seen_exp) {
                        err = "Invalid number";
                        return false;
                    }
                    seen_dot = true;
                    ++i;
                } else if ((c == 'e' || c == 'E') && !seen_exp && i > start) {
                    // Only treat as scientific notation if followed by optional +/- and digit
                    size_t look = i + 1;
                    if (look < n && (s[look] == '+' || s[look] == '-')) ++look;
                    if (look < n && std::isdigit(static_cast<unsigned char>(s[look]))) {
                        seen_exp = true;
                        i = look + 1;
                    } else {
                        break;
                    }
                } else {
                    break;
                }
            }
            const std::string num_str = s.substr(start, i - start);
            if (num_str == ".") {
                err = "Invalid decimal point";
                return false;
            }
            double val = 0.0;
            const char* begin = num_str.data();
            const char* end = begin + num_str.size();
            const auto fc = std::from_chars(begin, end, val);
            if (fc.ec == std::errc::result_out_of_range) {
                // Distinguish underflow (tiny literal -> 0) from overflow
                const bool looks_negative_exp =
                    (num_str.find("e-") != std::string::npos ||
                     num_str.find("E-") != std::string::npos ||
                     (num_str.size() >= 2 && num_str[0] == '0' && num_str[1] == '.'));
                if (looks_negative_exp) {
                    val = 0.0;
                } else {
                    err = "Overflow";
                    return false;
                }
            } else if (fc.ec != std::errc() || fc.ptr != end || !std::isfinite(val)) {
                err = "Invalid number";
                return false;
            }
            tokens.push_back({TokType::Number, val, num_str});
            continue;
        }

        if (std::isalpha(static_cast<unsigned char>(ch))) {
            size_t start = i;
            while (i < n && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '_')) {
                ++i;
            }
            std::string ident = s.substr(start, i - start);
            std::transform(ident.begin(), ident.end(), ident.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ident == "mod") {
                size_t look = i;
                while (look < n && std::isspace(static_cast<unsigned char>(s[look]))) ++look;
                if (look < n && s[look] == '(') {
                    if (need_implicit_mul(tokens)) {
                        tokens.push_back({TokType::Op, 0.0, "*"});
                    }
                    tokens.push_back({TokType::Ident, 0.0, "mod"});
                } else {
                    tokens.push_back({TokType::Op, 0.0, "mod"});
                }
                continue;
            }
            if (need_implicit_mul(tokens)) {
                tokens.push_back({TokType::Op, 0.0, "*"});
            }
            if (ident == "pi") {
                tokens.push_back({TokType::Number, kPi, ident});
            } else if (ident == "e") {
                tokens.push_back({TokType::Number, kEuler, ident});
            } else {
                tokens.push_back({TokType::Ident, 0.0, ident});
            }
            continue;
        }

        if (ch == '(') {
            if (need_implicit_mul(tokens)) {
                tokens.push_back({TokType::Op, 0.0, "*"});
            }
            tokens.push_back({TokType::LParen, 0.0, "("});
            ++i;
            continue;
        }
        if (ch == ')') {
            tokens.push_back({TokType::RParen, 0.0, ")"});
            ++i;
            continue;
        }
        if (ch == ',') {
            tokens.push_back({TokType::Comma, 0.0, ","});
            ++i;
            continue;
        }
        if (ch == '%') {
            tokens.push_back({TokType::Percent, 0.0, "%"});
            ++i;
            continue;
        }
        if (ch == '!') {
            tokens.push_back({TokType::Factorial, 0.0, "!"});
            ++i;
            continue;
        }
        if (ch == '+' || ch == '-' || ch == '*' || ch == '/' || ch == '^') {
            tokens.push_back({TokType::Op, 0.0, std::string(1, ch)});
            ++i;
            continue;
        }

        // Advance full UTF-8 codepoint for clear error reporting
        const unsigned char lead = static_cast<unsigned char>(ch);
        size_t cp_len = 1;
        if ((lead & 0xE0) == 0xC0) cp_len = 2;
        else if ((lead & 0xF0) == 0xE0) cp_len = 3;
        else if ((lead & 0xF8) == 0xF0) cp_len = 4;
        cp_len = std::min(cp_len, n - i);
        err = "Unexpected character: " + s.substr(i, cp_len);
        return false;
    }

    int open_parens = 0;
    for (const auto& t : tokens) {
        if (t.type == TokType::LParen) ++open_parens;
        else if (t.type == TokType::RParen) {
            --open_parens;
            if (open_parens < 0) {
                err = "Mismatched parentheses";
                return false;
            }
        }
    }
    if (open_parens != 0) {
        err = "Mismatched parentheses";
        return false;
    }
    return true;
}

class Parser {
public:
    Parser(std::vector<Token> tokens, bool degrees)
        : m_tokens(std::move(tokens)), m_degrees(degrees) {}

    double parse() {
        if (m_tokens.empty()) {
            throw std::runtime_error("Empty expression");
        }
        double val = parse_add_sub();
        if (m_pos != m_tokens.size()) {
            throw std::runtime_error("Unexpected trailing token");
        }
        if (!std::isfinite(val)) {
            throw std::runtime_error(std::isinf(val) ? "Overflow" : "Math domain error");
        }
        return val;
    }

private:
    const Token* peek() const {
        return (m_pos < m_tokens.size()) ? &m_tokens[m_pos] : nullptr;
    }

    Token consume() {
        return m_tokens[m_pos++];
    }

    double to_rad(double x) const {
        return m_degrees ? (x * kPi / 180.0) : x;
    }

    double from_rad(double x) const {
        return m_degrees ? (x * 180.0 / kPi) : x;
    }

    double apply_function(const std::string& fn, const std::vector<double>& args) const {
        if (args.size() == 2 && (fn == "pow" || fn == "mod")) {
            if (fn == "pow") return std::pow(args[0], args[1]);
            if (args[1] == 0.0) throw std::runtime_error("Division by zero");
            return std::fmod(args[0], args[1]);
        }
        if (args.size() != 1) {
            throw std::runtime_error("Invalid arguments for " + fn);
        }
        const double x = args[0];
        if (fn == "sin") {
            if (m_degrees && std::abs(std::fmod(x, 180.0)) < 1e-12) return 0.0;
            return std::sin(to_rad(x));
        }
        if (fn == "cos") {
            if (m_degrees && std::abs(std::fmod(std::abs(x), 180.0) - 90.0) < 1e-12) return 0.0;
            return std::cos(to_rad(x));
        }
        if (fn == "tan") {
            const double rad = to_rad(x);
            if ((m_degrees && std::abs(std::fmod(std::abs(x), 180.0) - 90.0) < 1e-12) ||
                std::abs(std::cos(rad)) < 1e-12) {
                throw std::runtime_error("Undefined tangent");
            }
            if (m_degrees && std::abs(std::fmod(x, 180.0)) < 1e-12) return 0.0;
            return std::tan(rad);
        }
        if (fn == "asin") {
            if (x < -1.0 || x > 1.0) throw std::runtime_error("Domain error");
            return from_rad(std::asin(x));
        }
        if (fn == "acos") {
            if (x < -1.0 || x > 1.0) throw std::runtime_error("Domain error");
            return from_rad(std::acos(x));
        }
        if (fn == "atan") return from_rad(std::atan(x));
        if (fn == "sinh") return std::sinh(x);
        if (fn == "cosh") return std::cosh(x);
        if (fn == "tanh") return std::tanh(x);
        if (fn == "sqrt") {
            if (x < 0.0) throw std::runtime_error("Negative square root");
            return std::sqrt(x);
        }
        if (fn == "cbrt") return std::cbrt(x);
        if (fn == "ln") {
            if (x <= 0.0) throw std::runtime_error("Logarithm domain error");
            return std::log(x);
        }
        if (fn == "log" || fn == "log10") {
            if (x <= 0.0) throw std::runtime_error("Logarithm domain error");
            return std::log10(x);
        }
        if (fn == "exp") return std::exp(x);
        if (fn == "abs") return std::abs(x);
        if (fn == "floor") return std::floor(x);
        if (fn == "ceil") return std::ceil(x);
        if (fn == "inv") {
            if (x == 0.0) throw std::runtime_error("Division by zero");
            return 1.0 / x;
        }
        if (fn == "sq") return x * x;
        throw std::runtime_error("Unknown function: " + fn);
    }

    double parse_add_sub() {
        double lhs = parse_mul_div();
        while (const Token* t = peek()) {
            if (t->type == TokType::Op && (t->text == "+" || t->text == "-")) {
                const std::string op = consume().text;
                // Detect standalone relative percentage RHS: e.g. 100+10% -> 110, 100-10% -> 90
                bool rhs_is_percent = false;
                size_t save_pos = m_pos;
                if (const Token* next = peek()) {
                    if (next->type == TokType::Number && m_pos + 1 < m_tokens.size() &&
                        m_tokens[m_pos + 1].type == TokType::Percent) {
                        const bool end_of_term =
                            (m_pos + 2 >= m_tokens.size()) ||
                            (m_tokens[m_pos + 2].type == TokType::Op &&
                             (m_tokens[m_pos + 2].text == "+" || m_tokens[m_pos + 2].text == "-")) ||
                            m_tokens[m_pos + 2].type == TokType::RParen ||
                            m_tokens[m_pos + 2].type == TokType::Comma;
                        if (end_of_term) {
                            rhs_is_percent = true;
                        }
                    }
                }
                (void)save_pos;
                double rhs = parse_mul_div();
                if (rhs_is_percent) {
                    rhs = lhs * rhs;
                }
                lhs = (op == "+") ? (lhs + rhs) : (lhs - rhs);
            } else {
                break;
            }
        }
        return lhs;
    }

    double parse_mul_div() {
        double lhs = parse_unary();
        while (const Token* t = peek()) {
            if (t->type == TokType::Op && (t->text == "*" || t->text == "/" || t->text == "mod")) {
                const std::string op = consume().text;
                double rhs = parse_unary();
                if (op == "*") {
                    lhs *= rhs;
                } else if (op == "/") {
                    if (rhs == 0.0) throw std::runtime_error("Division by zero");
                    lhs /= rhs;
                } else {
                    if (rhs == 0.0) throw std::runtime_error("Division by zero");
                    lhs = std::fmod(lhs, rhs);
                }
            } else {
                break;
            }
        }
        return lhs;
    }

    double parse_unary() {
        if (const Token* t = peek()) {
            if (t->type == TokType::Op && t->text == "-") {
                consume();
                return -parse_unary();
            }
            if (t->type == TokType::Op && t->text == "+") {
                consume();
                return parse_unary();
            }
        }
        return parse_power();
    }

    double parse_power() {
        double base = parse_postfix();
        if (const Token* t = peek()) {
            if (t->type == TokType::Op && t->text == "^") {
                consume();
                double exp = parse_unary();
                return std::pow(base, exp);
            }
        }
        return base;
    }

    double parse_postfix() {
        double val = parse_primary();
        while (const Token* t = peek()) {
            if (t->type == TokType::Percent) {
                consume();
                val /= 100.0;
            } else if (t->type == TokType::Factorial) {
                consume();
                if (val < 0.0 || val > 170.0 || std::floor(val) != val) {
                    throw std::runtime_error("Factorial domain error");
                }
                double acc = 1.0;
                for (int k = 2; k <= static_cast<int>(val); ++k) {
                    acc *= static_cast<double>(k);
                }
                val = acc;
            } else {
                break;
            }
        }
        return val;
    }

    double parse_primary() {
        const Token* t = peek();
        if (!t) {
            throw std::runtime_error("Unexpected end of expression");
        }
        if (t->type == TokType::Number) {
            return consume().num;
        }
        if (t->type == TokType::LParen) {
            consume();
            double val = parse_add_sub();
            if (!peek() || peek()->type != TokType::RParen) {
                throw std::runtime_error("Mismatched parentheses");
            }
            consume();
            return val;
        }
        if (t->type == TokType::Ident) {
            const std::string fn = consume().text;
            std::vector<double> args;
            if (peek() && peek()->type == TokType::LParen) {
                consume();
                if (!peek() || peek()->type != TokType::RParen) {
                    args.push_back(parse_add_sub());
                    while (peek() && peek()->type == TokType::Comma) {
                        consume();
                        args.push_back(parse_add_sub());
                    }
                }
                if (!peek() || peek()->type != TokType::RParen) {
                    throw std::runtime_error("Mismatched parentheses");
                }
                consume();
            } else {
                // Allow prefix call without parens, e.g. "sqrt 9" or "sin 30"
                args.push_back(parse_unary());
            }
            return apply_function(fn, args);
        }
        throw std::runtime_error("Invalid syntax");
    }

    std::vector<Token> m_tokens;
    bool m_degrees{true};
    size_t m_pos{0};
};

} // namespace

std::string CalcEngine::format_number(double val) {
    if (!std::isfinite(val)) {
        return std::isinf(val) ? "Overflow" : "Error";
    }
    if (val == 0.0) {
        return "0";
    }
    const double abs_v = std::abs(val);
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    if (abs_v >= 1e15 || abs_v < 1e-8) {
        oss << std::setprecision(10) << std::scientific << val;
        std::string s = oss.str();
        const auto e_pos = s.find('e');
        if (e_pos != std::string::npos) {
            std::string mantissa = s.substr(0, e_pos);
            std::string exp_part = s.substr(e_pos);
            if (mantissa.find('.') != std::string::npos) {
                while (!mantissa.empty() && mantissa.back() == '0') mantissa.pop_back();
                if (!mantissa.empty() && mantissa.back() == '.') mantissa.pop_back();
            }
            return mantissa + exp_part;
        }
        return s;
    }

    oss << std::setprecision(10) << std::fixed << val;
    std::string s = oss.str();
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') {
            s.pop_back();
        }
        if (!s.empty() && s.back() == '.') {
            s.pop_back();
        }
    }
    if (s == "-0") s = "0";
    return s;
}

EvalResult CalcEngine::evaluate(const std::string& expr, bool degrees_mode) {
    EvalResult res;
    std::vector<Token> tokens;
    std::string tok_err;
    if (!tokenize(expr, tokens, tok_err)) {
        res.error = tok_err;
        return res;
    }
    if (tokens.empty()) {
        res.error = "Empty expression";
        return res;
    }
    try {
        Parser p(std::move(tokens), degrees_mode);
        double v = p.parse();
        res.ok = true;
        res.value = v;
        res.formatted = format_number(v);
    } catch (const std::exception& ex) {
        res.ok = false;
        res.error = ex.what();
    }
    return res;
}

} // namespace tinexus::calc
