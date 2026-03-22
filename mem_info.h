#pragma once

#include <string>
#include <fstream>
#include <sstream>
#include <stdexcept>

// ---------------------------------------------------------------------------
// MemInfo
//   Reads and parses /proc/meminfo. All values are stored in kibibytes (KiB)
//   exactly as the kernel reports them. Helper methods expose common derived
//   quantities.
//
//   Unlike CPU%, memory is instantaneous — no delta is needed. Each refresh()
//   gives you the current state of memory.
//
//   Key distinction (important!):
//     MemFree      — RAM the kernel is not using AT ALL
//     MemAvailable — RAM available to applications without swapping
//                    (includes reclaimable buffers/cache)
//
//   htop uses MemAvailable to compute "used" memory, which matches the
//   intuitive definition most users expect. We do the same.
// ---------------------------------------------------------------------------
class MemInfo {
public:
    // Raw fields from /proc/meminfo (all in KiB)
    long long memTotal     = 0;
    long long memFree      = 0;
    long long memAvailable = 0;
    long long buffers      = 0;
    long long cached       = 0;  // "Cached:" line (excludes SwapCached)
    long long swapCached   = 0;
    long long swapTotal    = 0;
    long long swapFree     = 0;
    long long shmem        = 0;
    long long sReclaimable = 0;  // Reclaimable part of Slab

    explicit MemInfo(std::string path = "/proc/meminfo")
        : path_(std::move(path)) {}

    // Parses /proc/meminfo and populates all fields.
    void refresh() {
        std::ifstream file(path_);
        if (!file.is_open()) {
            throw std::runtime_error("Cannot open " + path_);
        }

        std::string line;
        while (std::getline(file, line)) {
            // Each line: "FieldName:    value kB"
            std::istringstream ss(line);
            std::string key;
            long long   value;
            std::string unit;  // "kB" — discard, it's always kB

            ss >> key >> value >> unit;

            // Match on key (note the trailing colon from the file format)
            if      (key == "MemTotal:")     memTotal     = value;
            else if (key == "MemFree:")      memFree      = value;
            else if (key == "MemAvailable:") memAvailable = value;
            else if (key == "Buffers:")      buffers      = value;
            else if (key == "Cached:")       cached       = value;
            else if (key == "SwapCached:")   swapCached   = value;
            else if (key == "SwapTotal:")    swapTotal    = value;
            else if (key == "SwapFree:")     swapFree     = value;
            else if (key == "Shmem:")        shmem        = value;
            else if (key == "SReclaimable:") sReclaimable = value;
        }
    }

    // -----------------------------------------------------------------------
    // Derived quantities — all in KiB unless noted
    // -----------------------------------------------------------------------

    // Memory currently in use by processes and the kernel (htop-style).
    // Formula: Total - Available
    // This is what users intuitively think of as "used RAM".
    [[nodiscard]] long long memUsed() const {
        return memTotal - memAvailable;
    }

    // Memory used by buffers + page cache (reclaimable by the kernel).
    // This is the green segment in htop's memory bar.
    [[nodiscard]] long long memCached() const {
        return cached + sReclaimable - shmem;
    }

    // Swap in use.
    [[nodiscard]] long long swapUsed() const {
        return swapTotal - swapFree;
    }

    // -----------------------------------------------------------------------
    // Percentage helpers [0.0, 100.0]
    // -----------------------------------------------------------------------

    [[nodiscard]] double memUsedPercent() const {
        if (memTotal == 0) return 0.0;
        return (static_cast<double>(memUsed()) /
                static_cast<double>(memTotal)) * 100.0;
    }

    [[nodiscard]] double swapUsedPercent() const {
        if (swapTotal == 0) return 0.0;
        return (static_cast<double>(swapUsed()) /
                static_cast<double>(swapTotal)) * 100.0;
    }

    // Convenience: format a KiB value to a human-readable string.
    // e.g. 16777216 KiB -> "16.0 GiB"
    static std::string formatKiB(long long kib) {
        const double gib = kib / 1048576.0;
        const double mib = kib / 1024.0;

        char buf[32];
        if (gib >= 1.0)
            std::snprintf(buf, sizeof(buf), "%.1f GiB", gib);
        else if (mib >= 1.0)
            std::snprintf(buf, sizeof(buf), "%.1f MiB", mib);
        else
            std::snprintf(buf, sizeof(buf), "%lld KiB", kib);

        return buf;
    }

private:
    std::string path_;
};