#pragma once

#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <unordered_map>
#include <stdexcept>
#include <unistd.h>    // sysconf, _SC_CLK_TCK, _SC_PAGESIZE
#include <sys/types.h> // uid_t
#include <pwd.h>       // getpwuid
#include <cstring>
#include <cerrno>

namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// ProcessInfo
//   Holds data for a single process, mirroring htop's column set.
//   All fields come from /proc/[pid]/stat and /proc/[pid]/status.
// ---------------------------------------------------------------------------
struct ProcessInfo {
    int         pid       = 0;
    std::string user;           // resolved from uid via getpwuid()
    int         priority  = 0;  // "PRI" in htop — from stat field 18
    int         nice      = 0;  // "NI"  — from stat field 19
    long long   virt      = 0;  // Virtual memory in KiB (stat field 23 * page_size / 1024)
    long long   res       = 0;  // Resident set size in KiB (stat field 24 * page_size / 1024)
    long long   shr       = 0;  // Shared memory in KiB (from /proc/[pid]/statm field 3)
    char        state     = '?';// Process state: R, S, D, Z, T, etc.
    double      cpuPct    = 0.0;// CPU % — computed across two snapshots
    double      memPct    = 0.0;// MEM % — res / memTotal * 100
    std::string timeStr;        // CPU time formatted as MM:SS.hh (htop's TIME+)
    std::string command;        // Short command name (comm field from stat)

    // Raw CPU time ticks — needed to compute cpuPct across two reads.
    // Not displayed directly.
    long long   cpuTimeTicks = 0;  // utime + stime from /proc/[pid]/stat
};

// ---------------------------------------------------------------------------
// ProcessReader
//   Iterates /proc looking for numeric directories (each is a PID).
//   For each PID, parses /proc/[pid]/stat and /proc/[pid]/status.
//
//   CPU% calculation for processes works the same as for overall CPU:
//     1. Read cpuTimeTicks for all PIDs (snapshot A)
//     2. Wait N seconds
//     3. Read cpuTimeTicks again (snapshot B)
//     4. cpuPct = (ticksDelta / elapsedTicks) * 100
//
//   The elapsed system ticks come from the CpuStat overall delta.
// ---------------------------------------------------------------------------
class ProcessReader {
public:
    explicit ProcessReader(std::string proc_path = "/proc")
        : proc_path_(std::move(proc_path))
        , clock_ticks_(sysconf(_SC_CLK_TCK))   // usually 100 on Linux
        , page_size_kib_(sysconf(_SC_PAGESIZE) / 1024)
    {}

    // Refresh the process list.
    // elapsed_total_ticks: the sum of all CPU ticks elapsed across all cores
    //   since the last call. Pass CpuStat's overall total delta here.
    //   Used to convert per-process tick deltas into a percentage.
    // mem_total_kib: from MemInfo::memTotal, used to compute MEM%.
    void refresh(long long elapsed_total_ticks, long long mem_total_kib) {
        // Save previous tick counts so we can compute deltas
        std::unordered_map<int, long long> prev_ticks;
        for (const auto& p : processes_) {
            prev_ticks[p.pid] = p.cpuTimeTicks;
        }

        processes_.clear();

        for (const auto& entry : fs::directory_iterator(proc_path_)) {
            if (!entry.is_directory()) continue;

            // Only process numeric directory names (they are PIDs)
            const std::string name = entry.path().filename().string();
            if (name.empty() || !std::isdigit(name[0])) continue;

            int pid = 0;
            try { pid = std::stoi(name); } catch (...) { continue; }

            ProcessInfo info;
            info.pid = pid;

            // A process can vanish between our directory scan and file open.
            // That's normal — just skip it silently.
            if (!parseStat_(pid, info))   continue;
            if (!parseStatm_(pid, info))  continue;
            parseUser_(pid, info);

            // --- CPU% ---
            long long prev = 0;
            auto it = prev_ticks.find(pid);
            if (it != prev_ticks.end()) {
                prev = it->second;
            }
            long long tick_delta = info.cpuTimeTicks - prev;
            if (elapsed_total_ticks > 0 && tick_delta > 0) {
                // Multiply by num_cpus if you want per-CPU-logical-core %
                // (htop does NOT multiply — it shows % of one core's capacity)
                info.cpuPct = (static_cast<double>(tick_delta) /
                               static_cast<double>(elapsed_total_ticks)) * 100.0;
            }

            // --- MEM% ---
            if (mem_total_kib > 0) {
                info.memPct = (static_cast<double>(info.res) /
                               static_cast<double>(mem_total_kib)) * 100.0;
            }

            // --- TIME+ ---
            info.timeStr = formatTime_(info.cpuTimeTicks);

            processes_.push_back(std::move(info));
        }
    }

    [[nodiscard]] const std::vector<ProcessInfo>& processes() const {
        return processes_;
    }

private:
    std::string          proc_path_;
    long                 clock_ticks_;    // sysconf(_SC_CLK_TCK), typically 100
    long                 page_size_kib_;  // page size in KiB, typically 4
    std::vector<ProcessInfo> processes_;

    // -----------------------------------------------------------------------
    // Parse /proc/[pid]/stat
    //
    // The tricky part: field 2 is the command name in parentheses — and it
    // can contain spaces and even parentheses itself. We find the LAST ')'
    // to correctly locate all subsequent fields.
    //
    // Field indices (1-based as in the man page, 0-based in our code):
    //   1  pid, 2 comm, 3 state, 4 ppid, ... 14 utime, 15 stime,
    //   18 priority, 19 nice, 23 vsize (bytes), 24 rss (pages)
    // -----------------------------------------------------------------------
    bool parseStat_(int pid, ProcessInfo& info) {
        const std::string path = proc_path_ + "/" + std::to_string(pid) + "/stat";
        std::ifstream file(path);
        if (!file.is_open()) return false;

        std::string line;
        if (!std::getline(file, line)) return false;

        // Find the command name between the first '(' and last ')'
        const size_t comm_start = line.find('(');
        const size_t comm_end   = line.rfind(')');
        if (comm_start == std::string::npos || comm_end == std::string::npos)
            return false;

        info.command = line.substr(comm_start + 1, comm_end - comm_start - 1);

        // Everything after the last ')' is space-separated fields starting at field 3
        std::istringstream ss(line.substr(comm_end + 2));
        std::string state;
        long long ppid, pgrp, session, tty, tpgid, flags;
        long long minflt, cminflt, majflt, cmajflt;
        long long utime, stime, cutime, cstime;
        long long priority, nice, num_threads, itrealvalue, starttime;
        long long vsize;
        long long rss;

        ss >> state >> ppid >> pgrp >> session >> tty >> tpgid >> flags
           >> minflt >> cminflt >> majflt >> cmajflt
           >> utime >> stime >> cutime >> cstime
           >> priority >> nice >> num_threads >> itrealvalue >> starttime
           >> vsize >> rss;

        info.state    = state.empty() ? '?' : state[0];
        info.priority = static_cast<int>(priority);
        info.nice     = static_cast<int>(nice);
        info.virt     = vsize / 1024;                   // bytes -> KiB
        info.res      = rss * page_size_kib_;           // pages -> KiB
        info.cpuTimeTicks = utime + stime;              // user + kernel time

        return true;
    }

    // -----------------------------------------------------------------------
    // Parse /proc/[pid]/statm for shared memory (field 3, in pages)
    // Fields: size resident shared text lib data dt
    // -----------------------------------------------------------------------
    bool parseStatm_(int pid, ProcessInfo& info) {
        const std::string path = proc_path_ + "/" + std::to_string(pid) + "/statm";
        std::ifstream file(path);
        if (!file.is_open()) return false;

        long long size, resident, shared;
        file >> size >> resident >> shared;
        info.shr = shared * page_size_kib_;  // pages -> KiB
        return true;
    }

    // -----------------------------------------------------------------------
    // Resolve UID -> username via /proc/[pid]/status
    // Falls back to the UID string if getpwuid fails.
    // -----------------------------------------------------------------------
    void parseUser_(int pid, ProcessInfo& info) {
        const std::string path = proc_path_ + "/" + std::to_string(pid) + "/status";
        std::ifstream file(path);
        if (!file.is_open()) { info.user = "?"; return; }

        std::string line;
        while (std::getline(file, line)) {
            if (line.rfind("Uid:", 0) == 0) {
                std::istringstream ss(line.substr(4));
                uid_t uid;
                ss >> uid;
                struct passwd* pw = getpwuid(uid);
                info.user = pw ? pw->pw_name : std::to_string(uid);
                return;
            }
        }
        info.user = "?";
    }

    // -----------------------------------------------------------------------
    // Format total CPU ticks as "MM:SS.hh" (htop's TIME+ format)
    // -----------------------------------------------------------------------
    std::string formatTime_(long long ticks) const {
        long long total_secs  = ticks / clock_ticks_;
        long long centisecs   = (ticks % clock_ticks_) * 100 / clock_ticks_;
        long long minutes     = total_secs / 60;
        long long secs        = total_secs % 60;

        char buf[32];
        std::snprintf(buf, sizeof(buf), "%lld:%02lld.%02lld",
                      minutes, secs, centisecs);
        return buf;
    }
};