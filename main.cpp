#include "ui.h"
#include "cpu_stat.h"
#include "mem_info.h"
#include "process_reader.h"

#include <algorithm>
#include <cstdlib>   // getenv
#include <string>

int main() {
    // Grab the current username for highlighting in the process table
    const char* user_env = std::getenv("USER");
    const std::string current_user = user_env ? user_env : "";

    CpuStat       cpu;
    MemInfo       mem;
    ProcessReader procs;

    // Establish baseline snapshots before entering the UI loop
    cpu.refresh();
    mem.refresh();
    procs.refresh(0, mem.memTotal);

    // Ui constructor calls initscr() — do this AFTER data baseline is ready
    Ui ui;

    int scroll_offset = 0;

    while (true) {
        // --- Refresh all data ---
        cpu.refresh();
        mem.refresh();
        procs.refresh(cpu.elapsedTotalTicks(), mem.memTotal);

        // --- Sort processes by CPU% descending (htop default) ---
        auto list = procs.processes();
        std::sort(list.begin(), list.end(),
            [](const ProcessInfo& a, const ProcessInfo& b) {
                return a.cpuPct > b.cpuPct;
            });

        // --- Clamp scroll offset to valid range ---
        const int max_scroll = std::max(0,
            static_cast<int>(list.size()) - ui.visibleProcessRows());
        scroll_offset = std::clamp(scroll_offset, 0, max_scroll);

        // --- Draw frame and handle input ---
        // draw() blocks up to 1 second waiting for a keypress (via timeout(1000))
        // so the ~1 second refresh interval is achieved "for free"
        if (!ui.draw(cpu, mem, list, scroll_offset, current_user))
            break;

        // --- Apply scroll delta from key handler ---
        scroll_offset += ui.scrollDelta();
        ui.clearScrollDelta();
    }

    // Ui destructor calls endwin() — terminal is restored automatically
    return 0;
}