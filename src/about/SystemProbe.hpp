// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>
#include <string>
#include <sys/statvfs.h>
#include <thread>
#include <vector>

namespace tinexus::about::probe {

inline std::string trim_copy(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

inline std::string to_lower_copy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

inline std::string strip_quotes(const std::string& raw) {
    std::string s = trim_copy(raw);
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

inline std::string read_text_file(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in.is_open()) return {};
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

inline std::string format_fixed(double val, int decimals) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(decimals) << val;
    return oss.str();
}

struct ReleaseInfo {
    std::string version;
    std::string codename;
    std::string channel;

    std::string formatted_summary() const {
        if (version.empty() && codename.empty() && channel.empty()) return "Unknown";
        std::string out = version.empty() ? "Unknown" : version;
        if (!codename.empty()) out += " (" + codename + ")";
        if (!channel.empty()) out += " • " + channel;
        return out;
    }
};

inline std::string read_apt_suite_from_text(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        const std::string t = trim_copy(line);
        if (t.empty() || t.front() == '#') continue;
        const std::string low = to_lower_copy(t);
        if (low.rfind("suites:", 0) == 0) {
            std::istringstream vs(trim_copy(t.substr(7)));
            std::string suite;
            if (vs >> suite) return suite;
        }
    }
    return {};
}

inline ReleaseInfo parse_release_text(const std::string& release_text,
                                      const std::string& sources_text,
                                      const std::string& fallback_version = {}) {
    ReleaseInfo info;
    std::istringstream in(release_text);
    std::string line;
    while (std::getline(in, line)) {
        const std::string t = trim_copy(line);
        if (t.empty() || t.front() == '#') continue;
        if (t.rfind("VERSION=", 0) == 0) info.version = strip_quotes(t.substr(8));
        else if (t.rfind("CODENAME=", 0) == 0) info.codename = strip_quotes(t.substr(9));
        else if (t.rfind("CHANNEL=", 0) == 0) info.channel = strip_quotes(t.substr(8));
    }
    if (info.version.empty() && !fallback_version.empty()) {
        info.version = fallback_version;
    }
    const std::string live_suite = read_apt_suite_from_text(sources_text);
    if (!live_suite.empty()) {
        info.channel = live_suite;
    }
    if (!info.channel.empty()) {
        info.channel[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(info.channel[0])));
    }
    return info;
}

inline std::string parse_lsb_release_description(const std::string& lsb_text) {
    std::string desc;
    std::string dist_id;
    std::string dist_rel;
    std::istringstream in(lsb_text);
    std::string line;
    while (std::getline(in, line)) {
        const std::string t = trim_copy(line);
        if (t.empty() || t.front() == '#') continue;
        if (t.rfind("DISTRIB_DESCRIPTION=", 0) == 0) {
            desc = strip_quotes(t.substr(20));
        } else if (t.rfind("DISTRIB_ID=", 0) == 0) {
            dist_id = strip_quotes(t.substr(11));
        } else if (t.rfind("DISTRIB_RELEASE=", 0) == 0) {
            dist_rel = strip_quotes(t.substr(16));
        }
    }
    if (!desc.empty()) return desc;
    if (!dist_id.empty() && !dist_rel.empty()) return dist_id + " " + dist_rel;
    if (!dist_id.empty()) return dist_id;
    return {};
}

inline std::string clean_hardware_model(const std::string& vendor_raw, const std::string& product_raw) {
    const auto is_placeholder = [](const std::string& s) {
        const std::string low = to_lower_copy(trim_copy(s));
        return low.empty() ||
               low == "to be filled by o.e.m." ||
               low == "system product name" ||
               low == "system manufacturer" ||
               low == "default string" ||
               low == "none";
    };
    const std::string vendor = is_placeholder(vendor_raw) ? "" : trim_copy(vendor_raw);
    std::string prod = is_placeholder(product_raw) ? "" : trim_copy(product_raw);

    const size_t under = prod.find('_');
    if (under != std::string::npos && under > 0) {
        const std::string left = trim_copy(prod.substr(0, under));
        const std::string right = trim_copy(prod.substr(under + 1));
        if (!right.empty() && to_lower_copy(left).find(to_lower_copy(right)) != std::string::npos) {
            prod = left;
        }
    }

    if (!vendor.empty() && !prod.empty()) {
        const std::string vlow = to_lower_copy(vendor);
        const std::string plow = to_lower_copy(prod);
        if (plow.rfind(vlow, 0) == 0) return prod;
        const size_t sp = vendor.find(' ');
        const std::string first_tok = to_lower_copy((sp == std::string::npos) ? vendor : vendor.substr(0, sp));
        if (first_tok.size() >= 3 && plow.rfind(first_tok.substr(0, std::min<size_t>(4, first_tok.size())), 0) == 0) {
            return prod;
        }
        return vendor + " " + prod;
    }
    if (!prod.empty()) return prod;
    if (!vendor.empty()) return vendor;
    return "Unknown";
}

inline std::string detect_os_type(const std::string& machine) {
    if (machine.empty()) return "Unknown";
    if (machine == "x86_64" || machine == "aarch64" || machine == "amd64" ||
        machine == "arm64" || machine == "ppc64le" || machine == "riscv64" ||
        machine == "s390x" || (machine.size() >= 2 && machine.compare(machine.size() - 2, 2, "64") == 0)) {
        return "64-bit";
    }
    return "32-bit";
}

inline std::string format_scale_percent(double scale) {
    if (!(scale >= 0.5 && scale <= 4.0)) return {};
    const int pct = static_cast<int>(std::llround(scale * 100.0));
    return std::to_string(pct) + "%";
}

// Reads the display scale for `connector` from displays.toml (`[[profile.output]]` blocks).
// Prefers an enabled output matching `connector`, picking the last matching profile block (most recent).
inline std::string parse_displays_toml_scale(const std::string& toml_text, const std::string& connector) {
    if (toml_text.empty() || connector.empty() || connector == "unknown") return "Unknown";

    bool in_output = false;
    std::string cur_conn;
    bool cur_enabled = false;
    double cur_scale = 0.0;
    double matched_enabled_scale = 0.0;
    double matched_any_scale = 0.0;

    auto flush = [&]() {
        if (!in_output || cur_conn != connector || !(cur_scale >= 0.5 && cur_scale <= 4.0)) return;
        matched_any_scale = cur_scale;
        if (cur_enabled) matched_enabled_scale = cur_scale;
    };

    std::istringstream in(toml_text);
    std::string line;
    while (std::getline(in, line)) {
        const size_t hash = line.find('#');
        std::string t = trim_copy((hash == std::string::npos) ? line : line.substr(0, hash));
        if (t.empty()) continue;
        if (t.front() == '[') {
            flush();
            in_output = (t == "[[profile.output]]");
            cur_conn.clear();
            cur_enabled = false;
            cur_scale = 0.0;
            continue;
        }
        if (!in_output) continue;
        const size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim_copy(t.substr(0, eq));
        const std::string v = strip_quotes(t.substr(eq + 1));
        if (k == "connector") cur_conn = v;
        else if (k == "enabled") cur_enabled = (to_lower_copy(v) == "true");
        else if (k == "scale") {
            try { cur_scale = std::stod(v); } catch (...) { cur_scale = 0.0; }
        }
    }
    flush();

    const double chosen = (matched_enabled_scale > 0.0) ? matched_enabled_scale : matched_any_scale;
    const std::string fmt = format_scale_percent(chosen);
    return fmt.empty() ? "Unknown" : fmt;
}

inline std::string format_khz_as_ghz(const std::string& raw_khz) {
    const std::string t = trim_copy(raw_khz);
    if (t.empty()) return {};
    try {
        const long long khz = std::stoll(t);
        if (khz <= 0) return {};
        return format_fixed(static_cast<double>(khz) / 1000000.0, 2) + " GHz";
    } catch (...) {
        return {};
    }
}

inline std::string format_cache_size(const std::string& raw) {
    std::string s = trim_copy(raw);
    if (s.empty()) return {};
    const std::string low = to_lower_copy(s);
    if (low.ends_with("kb") || low.ends_with('k')) {
        std::string num = s;
        while (!num.empty() && !std::isdigit(static_cast<unsigned char>(num.back()))) num.pop_back();
        try {
            const double kb = std::stod(trim_copy(num));
            if (kb >= 1024.0) {
                const double mib = kb / 1024.0;
                const int dec = (std::fabs(mib - std::round(mib)) < 0.05) ? 0 : 1;
                return format_fixed(mib, dec) + " MiB";
            }
            if (kb > 0.0) {
                return format_fixed(kb, 0) + " KiB";
            }
        } catch (...) {
            return {};
        }
    }
    return s;
}

inline std::string clean_cpu_display_name(const std::string& raw) {
    std::string s = trim_copy(raw);
    if (s.empty()) return "Unknown";
    auto replace_all = [](std::string& str, const std::string& from, const std::string& to) {
        size_t pos = 0;
        while ((pos = str.find(from, pos)) != std::string::npos) {
            str.replace(pos, from.size(), to);
            pos += to.size();
        }
    };
    replace_all(s, "(R)", "\xC2\xAE");
    replace_all(s, "(r)", "\xC2\xAE");
    replace_all(s, "(TM)", "\xE2\x84\xA2");
    replace_all(s, "(tm)", "\xE2\x84\xA2");
    const size_t cpu_at = s.find(" CPU @ ");
    if (cpu_at != std::string::npos && cpu_at > 0) {
        s = trim_copy(s.substr(0, cpu_at));
    }
    while (s.find("  ") != std::string::npos) {
        replace_all(s, "  ", " ");
    }
    return s.empty() ? "Unknown" : s;
}

struct CpuDetails {
    std::string model{"Unknown"};
    std::string display_name{"Unknown"};
    int threads{0};
    int physical_cores{0};
    std::string topology{"Unknown"};
    std::string frequency{"Unknown"};
    std::string cache{"Unknown"};
    std::string stepping{"Unknown"};
    std::string microcode{"Unknown"};
};

inline CpuDetails parse_cpuinfo_details(const std::string& cpuinfo_text,
                                        const std::string& base_khz = {},
                                        const std::string& max_khz = {},
                                        const std::string& sysfs_l2 = {},
                                        const std::string& sysfs_l3 = {}) {
    CpuDetails d;
    std::string raw_model, family, model_num, stepping, microcode, proc_cache, proc_mhz;
    std::set<std::string> unique_cores;
    std::string cur_phys = "0";
    std::string cur_core;

    std::istringstream in(cpuinfo_text);
    std::string line;
    auto val_after_colon = [](const std::string& l) {
        const size_t colon = l.find(':');
        return (colon == std::string::npos) ? std::string() : trim_copy(l.substr(colon + 1));
    };

    while (std::getline(in, line)) {
        if (line.rfind("processor", 0) == 0) {
            ++d.threads;
            cur_phys = "0";
            cur_core.clear();
        } else if (raw_model.empty() && (line.rfind("model name", 0) == 0 || line.rfind("Hardware", 0) == 0)) {
            raw_model = val_after_colon(line);
        } else if (family.empty() && line.rfind("cpu family", 0) == 0) {
            family = val_after_colon(line);
        } else if (model_num.empty() && line.rfind("model\t", 0) == 0) {
            model_num = val_after_colon(line);
        } else if (stepping.empty() && line.rfind("stepping", 0) == 0) {
            stepping = val_after_colon(line);
        } else if (microcode.empty() && line.rfind("microcode", 0) == 0) {
            microcode = val_after_colon(line);
        } else if (proc_cache.empty() && line.rfind("cache size", 0) == 0) {
            proc_cache = val_after_colon(line);
        } else if (proc_mhz.empty() && line.rfind("cpu MHz", 0) == 0) {
            proc_mhz = val_after_colon(line);
        } else if (line.rfind("physical id", 0) == 0) {
            cur_phys = val_after_colon(line);
        } else if (line.rfind("core id", 0) == 0) {
            cur_core = val_after_colon(line);
            if (!cur_core.empty()) unique_cores.insert(cur_phys + ":" + cur_core);
        }
    }

    if (d.threads <= 0) {
        d.threads = static_cast<int>(std::thread::hardware_concurrency());
    }
    d.physical_cores = static_cast<int>(unique_cores.size());
    if (d.physical_cores > 0 && d.threads > 0) {
        d.topology = std::to_string(d.physical_cores) + (d.physical_cores == 1 ? " Core · " : " Cores · ") +
                     std::to_string(d.threads) + (d.threads == 1 ? " Thread" : " Threads");
    } else if (d.threads > 0) {
        d.topology = std::to_string(d.threads) + (d.threads == 1 ? " Thread" : " Threads");
    }

    if (!raw_model.empty()) {
        d.model = raw_model;
        d.display_name = clean_cpu_display_name(raw_model);
    }

    const std::string base_ghz = format_khz_as_ghz(base_khz);
    const std::string max_ghz = format_khz_as_ghz(max_khz);
    if (!base_ghz.empty() && !max_ghz.empty()) {
        d.frequency = (base_ghz == max_ghz) ? base_ghz : (base_ghz + " Base · " + max_ghz + " Max");
    } else if (!max_ghz.empty()) {
        d.frequency = max_ghz + " Max";
    } else if (!base_ghz.empty()) {
        d.frequency = base_ghz;
    } else if (!proc_mhz.empty()) {
        try {
            const double mhz = std::stod(proc_mhz);
            if (mhz > 0.0) d.frequency = format_fixed(mhz / 1000.0, 2) + " GHz";
        } catch (...) {}
    }

    const std::string l2 = format_cache_size(sysfs_l2);
    const std::string l3 = format_cache_size(sysfs_l3);
    if (!l2.empty() && !l3.empty()) d.cache = l2 + " L2 · " + l3 + " L3";
    else if (!l3.empty()) d.cache = l3 + " L3";
    else if (!l2.empty()) d.cache = l2 + " L2";
    else {
        const std::string fc = format_cache_size(proc_cache);
        if (!fc.empty()) d.cache = fc;
    }

    std::string id;
    if (!family.empty()) id += "Family " + family;
    if (!model_num.empty()) id += (id.empty() ? "" : " · ") + std::string("Model ") + model_num;
    if (!stepping.empty()) id += (id.empty() ? "" : " · ") + std::string("Stepping ") + stepping;
    if (!id.empty()) d.stepping = id;

    if (!microcode.empty()) d.microcode = microcode;
    return d;
}

struct StorageStats {
    bool valid{false};
    bool is_live_overlay{false};
    std::string mount_point{"/"};
    std::string device{"Unknown"};
    std::string fs_type{"Unknown"};
    std::string total_text{"Unknown"};
    std::string used_text{"Unknown"};
    std::string free_text{"Unknown"};
    std::string summary{"Unknown"};
    double used_ratio{0.0};
    int used_percent{0};
};

inline StorageStats compute_storage_stats_from_values(unsigned long long total_bytes,
                                                      unsigned long long free_bytes,
                                                      unsigned long long avail_bytes,
                                                      const std::string& device,
                                                      const std::string& fs_type) {
    StorageStats st;
    st.device = device.empty() ? "Unknown" : device;
    st.fs_type = fs_type.empty() ? "Unknown" : fs_type;
    st.is_live_overlay = (fs_type == "overlay" || fs_type == "tmpfs");

    if (total_bytes == 0 || free_bytes > total_bytes) {
        return st;
    }
    const double gib = 1024.0 * 1024.0 * 1024.0;
    const double mib = 1024.0 * 1024.0;
    const unsigned long long used_bytes = total_bytes - free_bytes;
    const double total_gib = static_cast<double>(total_bytes) / gib;
    const double used_gib = static_cast<double>(used_bytes) / gib;
    const double avail_gib = static_cast<double>(avail_bytes) / gib;

    st.valid = true;
    st.used_ratio = std::clamp(static_cast<double>(used_bytes) / static_cast<double>(total_bytes), 0.0, 1.0);
    st.used_percent = std::clamp(static_cast<int>(std::llround(st.used_ratio * 100.0)), 0, 100);
    st.total_text = format_fixed(total_gib, 1) + " GiB" + (st.is_live_overlay ? " (Live)" : "");
    st.free_text = format_fixed(avail_gib, 1) + " GiB";

    if (st.is_live_overlay && used_gib < 1.0) {
        st.used_text = format_fixed(static_cast<double>(used_bytes) / mib, 0) + " MiB";
    } else {
        st.used_text = format_fixed(used_gib, 1) + " GiB";
    }
    st.summary = st.used_text + " used of " + st.total_text + " (" + std::to_string(st.used_percent) + "%)";
    return st;
}

inline StorageStats read_root_storage(const std::string& root_path = "/",
                                      const std::string& mounts_path = "/proc/mounts") {
    std::string device, fs_type;
    std::ifstream mounts(mounts_path);
    std::string dev, mnt, fst;
    while (mounts >> dev >> mnt >> fst) {
        std::string rest;
        std::getline(mounts, rest);
        if (mnt == "/") {
            device = dev;
            fs_type = fst;
            break;
        }
    }

    struct statvfs sv{};
    if (::statvfs(root_path.c_str(), &sv) != 0) {
        StorageStats st;
        st.device = device.empty() ? "Unknown" : device;
        st.fs_type = fs_type.empty() ? "Unknown" : fs_type;
        return st;
    }
    const unsigned long long total_bytes = static_cast<unsigned long long>(sv.f_blocks) * static_cast<unsigned long long>(sv.f_frsize);
    const unsigned long long free_bytes = static_cast<unsigned long long>(sv.f_bfree) * static_cast<unsigned long long>(sv.f_frsize);
    const unsigned long long avail_bytes = static_cast<unsigned long long>(sv.f_bavail) * static_cast<unsigned long long>(sv.f_frsize);
    return compute_storage_stats_from_values(total_bytes, free_bytes, avail_bytes, device, fs_type);
}

} // namespace tinexus::about::probe
