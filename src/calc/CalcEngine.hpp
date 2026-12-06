// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <string>

namespace tinexus::calc {

struct EvalResult {
    bool ok{false};
    double value{0.0};
    std::string formatted;
    std::string error;
};

class CalcEngine {
public:
    static EvalResult evaluate(const std::string& expr, bool degrees_mode = true);
    static std::string format_number(double val);
};

} // namespace tinexus::calc
