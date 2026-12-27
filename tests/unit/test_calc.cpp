// SPDX-License-Identifier: GPL-2.0-or-later
#include "CalcEngine.hpp"

#include <cmath>
#include <iostream>

#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) {                                                          \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": "       \
                      << #cond << "\n";                                         \
            return 1;                                                           \
        }                                                                       \
    } while (false)

int main() {
    using tinexus::calc::CalcEngine;

    // 1. Operator precedence & parentheses
    {
        auto r = CalcEngine::evaluate("2 + 3 * 4 - (10 / 2)");
        CHECK(r.ok && std::abs(r.value - 9.0) < 1e-12 && r.formatted == "9");
    }

    // 2. UTF-8 display operators & implicit multiplication
    {
        auto r = CalcEngine::evaluate("2(3 + 4) × 2 ÷ 7 − 1");
        CHECK(r.ok && std::abs(r.value - 3.0) < 1e-12 && r.formatted == "3");
    }

    // 3. Percentages, power (right-associative), factorial
    {
        auto p = CalcEngine::evaluate("200 * 15%");
        CHECK(p.ok && std::abs(p.value - 30.0) < 1e-12);

        auto pw = CalcEngine::evaluate("2^3^2");
        CHECK(pw.ok && std::abs(pw.value - 512.0) < 1e-12);

        auto fac = CalcEngine::evaluate("5!");
        CHECK(fac.ok && std::abs(fac.value - 120.0) < 1e-12);
    }

    // 4. Scientific functions & DEG/RAD toggle
    {
        auto s_deg = CalcEngine::evaluate("sin(30)", true);
        CHECK(s_deg.ok && std::abs(s_deg.value - 0.5) < 1e-12 && s_deg.formatted == "0.5");

        auto c_deg = CalcEngine::evaluate("cos(60)", true);
        CHECK(c_deg.ok && std::abs(c_deg.value - 0.5) < 1e-12);

        auto s_rad = CalcEngine::evaluate("sin(pi / 2)", false);
        CHECK(s_rad.ok && std::abs(s_rad.value - 1.0) < 1e-12 && s_rad.formatted == "1");

        auto lg = CalcEngine::evaluate("log(1000) + ln(e^2) + sqrt(16)", true);
        CHECK(lg.ok && std::abs(lg.value - 9.0) < 1e-12);
    }

    // 5. Unclosed parentheses rejected (changed in 7dc6890) & error paths
    {
        auto unclosed = CalcEngine::evaluate("(4 + 5) * (2 + 1");
        CHECK(!unclosed.ok && !unclosed.error.empty());

        auto div0 = CalcEngine::evaluate("10 / 0");
        CHECK(!div0.ok && !div0.error.empty());

        auto neg_sqrt = CalcEngine::evaluate("sqrt(-9)");
        CHECK(!neg_sqrt.ok);

        auto neg_fac = CalcEngine::evaluate("(-3)!");
        CHECK(!neg_fac.ok);
    }

    std::cout << "[PASS] unit_test_calc: all assertions passed\n";
    return 0;
}
