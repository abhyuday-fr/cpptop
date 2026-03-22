#pragma once

#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <stdexcept>

struct CpuTimes {
    long long user    = 0;
    long long nice    = 0;
    long long system  = 0;
    long long idle    = 0;
    long long iowait  = 0;
    long long irq     = 0;
    long long softirq = 0;
    long long steal   = 0;

    [[nodiscard]] long long totalIdle() const   { return idle + iowait; }
    [[nodiscard]] long long totalActive() const {
        return user + nice + system + irq + softirq + steal;
    }
    [[nodiscard]] long long total() const { return totalActive() + totalIdle(); }
};

class CpuStat {
public:
    explicit CpuStat(std::string path = "/proc/stat")
        : path_(std::move(path)) {}

    void refresh() {
        previous_overall_  = current_overall_;
        previous_per_core_ = current_per_core_;

        std::ifstream file(path_);
        if (!file.is_open()) throw std::runtime_error("Cannot open " + path_);

        current_per_core_.clear();
        std::string line;
        while (std::getline(file, line)) {
            if (line.rfind("cpu", 0) != 0) break;
            CpuTimes t = parseLine_(line);
            if (line.rfind("cpu ", 0) == 0)
                current_overall_ = t;
            else
                current_per_core_.push_back(t);
        }
    }

    [[nodiscard]] double overallUsage() const {
        return computeUsage_(previous_overall_, current_overall_);
    }

    [[nodiscard]] std::vector<double> perCoreUsage() const {
        std::vector<double> result;
        const size_t n = std::min(previous_per_core_.size(), current_per_core_.size());
        result.reserve(n);
        for (size_t i = 0; i < n; ++i)
            result.push_back(computeUsage_(previous_per_core_[i], current_per_core_[i]));
        return result;
    }

    // NEW: the raw total-tick delta across the aggregate cpu line.
    // ProcessReader divides per-process tick deltas by this value to get CPU%.
    [[nodiscard]] long long elapsedTotalTicks() const {
        return current_overall_.total() - previous_overall_.total();
    }

    [[nodiscard]] size_t coreCount() const { return current_per_core_.size(); }

private:
    std::string path_;
    CpuTimes current_overall_, previous_overall_;
    std::vector<CpuTimes> current_per_core_, previous_per_core_;

    static CpuTimes parseLine_(const std::string& line) {
        std::istringstream ss(line);
        std::string label;
        ss >> label;
        CpuTimes t;
        ss >> t.user >> t.nice >> t.system >> t.idle
           >> t.iowait >> t.irq >> t.softirq >> t.steal;
        return t;
    }

    static double computeUsage_(const CpuTimes& prev, const CpuTimes& curr) {
        const long long total_delta  = curr.total()       - prev.total();
        const long long active_delta = curr.totalActive() - prev.totalActive();
        if (total_delta <= 0) return 0.0;
        return (static_cast<double>(active_delta) /
                static_cast<double>(total_delta)) * 100.0;
    }
};