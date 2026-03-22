#pragma once

#include "cpu_stat.h"
#include "mem_info.h"
#include "process_reader.h"

#include <ncurses.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdio>

// ---------------------------------------------------------------------------
// Color pair IDs — defined once, used everywhere
// ---------------------------------------------------------------------------
enum ColorPair {
    CP_DEFAULT    = 1,  // white on black
    CP_HEADER_BAR = 2,  // black on green  (column header row)
    CP_SELECTED   = 3,  // black on cyan   (highlighted process row)
    CP_BAR_LOW    = 4,  // green  (bar fill 0–60%)
    CP_BAR_MED    = 5,  // yellow (bar fill 60–80%)
    CP_BAR_HIGH   = 6,  // red    (bar fill 80–100%)
    CP_LABEL      = 7,  // cyan   (left-side labels like "CPU", "Mem")
    CP_MEM_BAR    = 8,  // green  (memory bar fill)
    CP_SWAP_BAR   = 9,  // red    (swap bar fill)
    CP_TITLE      = 10, // bold white on blue (top title bar)
    CP_KEY_LABEL  = 11, // black on cyan (bottom function-key bar)
    CP_STATE_RUN  = 12, // bold green (R state)
    CP_STATE_SLEP = 13, // default (S state)
    CP_STATE_STOP = 14, // bold red (T/Z state)
    CP_USER_OWN   = 15, // cyan (current user's processes)
    CP_USER_ROOT  = 16, // bold red (root processes)
};

// ---------------------------------------------------------------------------
// Ui
//   Owns the ncurses window and all drawing logic.
//   The main loop calls draw() each refresh cycle.
// ---------------------------------------------------------------------------
class Ui {
public:
    Ui() { initNcurses_(); }
    ~Ui() { endwin(); }

    // Non-copyable
    Ui(const Ui&) = delete;
    Ui& operator=(const Ui&) = delete;

    // Draw a full frame. Call after all data sources have been refresh()ed.
    // Returns false if the user pressed 'q' or 'Q'.
    bool draw(const CpuStat&       cpu,
              const MemInfo&       mem,
              const std::vector<ProcessInfo>& procs,
              int                  scroll_offset,
              const std::string&   current_user)
    {
        getmaxyx(stdscr, rows_, cols_);
        erase();

        drawTitleBar_();
        int y = 1;
        y = drawCpuSection_(cpu, y);
        y = drawMemSection_(mem, y);
        y++;  // blank separator line
        drawProcessTable_(procs, y, scroll_offset, current_user);
        drawBottomBar_();

        refresh();

        // Non-blocking wait: up to 1000 ms for a keypress
        int ch = getch();
        return handleKey_(ch);
    }

    // How many process rows fit on screen given current terminal height
    [[nodiscard]] int visibleProcessRows() const {
        // rows - title(1) - cpu section - mem(2) - blank(1) - header(1) - bottom(1)
        return std::max(1, rows_ - 1 - cpu_section_rows_ - 2 - 1 - 1 - 1);
    }

    [[nodiscard]] bool wantsQuit()   const { return wants_quit_; }
    [[nodiscard]] bool wantsScroll() const { return scroll_delta_ != 0; }
    [[nodiscard]] int  scrollDelta() const { int d = scroll_delta_; return d; }
    void clearScrollDelta() { scroll_delta_ = 0; }

private:
    int  rows_ = 24, cols_ = 80;
    int  cpu_section_rows_ = 0;
    bool wants_quit_   = false;
    int  scroll_delta_ = 0;

    // -----------------------------------------------------------------------
    void initNcurses_() {
        initscr();
        cbreak();
        noecho();
        keypad(stdscr, TRUE);
        curs_set(0);          // hide cursor
        timeout(1000);        // getch() blocks for at most 1 second

        start_color();
        use_default_colors();

        init_pair(CP_DEFAULT,    COLOR_WHITE,   COLOR_BLACK);
        init_pair(CP_HEADER_BAR, COLOR_BLACK,   COLOR_GREEN);
        init_pair(CP_SELECTED,   COLOR_BLACK,   COLOR_CYAN);
        init_pair(CP_BAR_LOW,    COLOR_GREEN,   COLOR_BLACK);
        init_pair(CP_BAR_MED,    COLOR_YELLOW,  COLOR_BLACK);
        init_pair(CP_BAR_HIGH,   COLOR_RED,     COLOR_BLACK);
        init_pair(CP_LABEL,      COLOR_CYAN,    COLOR_BLACK);
        init_pair(CP_MEM_BAR,    COLOR_GREEN,   COLOR_BLACK);
        init_pair(CP_SWAP_BAR,   COLOR_RED,     COLOR_BLACK);
        init_pair(CP_TITLE,      COLOR_WHITE,   COLOR_BLUE);
        init_pair(CP_KEY_LABEL,  COLOR_BLACK,   COLOR_CYAN);
        init_pair(CP_STATE_RUN,  COLOR_GREEN,   COLOR_BLACK);
        init_pair(CP_STATE_STOP, COLOR_RED,     COLOR_BLACK);
        init_pair(CP_STATE_SLEP, COLOR_WHITE,   COLOR_BLACK);
        init_pair(CP_USER_OWN,   COLOR_CYAN,    COLOR_BLACK);
        init_pair(CP_USER_ROOT,  COLOR_RED,     COLOR_BLACK);
    }

    // -----------------------------------------------------------------------
    // Top blue title bar
    // -----------------------------------------------------------------------
    void drawTitleBar_() {
        attron(COLOR_PAIR(CP_TITLE) | A_BOLD);
        mvhline(0, 0, ' ', cols_);
        const std::string title = "  cpptop  —  system monitor";
        mvprintw(0, (cols_ - static_cast<int>(title.size())) / 2,
                 "%s", title.c_str());
        attroff(COLOR_PAIR(CP_TITLE) | A_BOLD);
    }

    // -----------------------------------------------------------------------
    // CPU section: one bar per core, two columns, plus an overall bar
    // Returns the next available y row.
    // -----------------------------------------------------------------------
    int drawCpuSection_(const CpuStat& cpu, int start_y) {
        const auto cores = cpu.perCoreUsage();
        const size_t n   = cores.size();

        // Overall CPU bar (full width)
        int y = start_y;
        drawLabel_(y, 0, "CPU");
        drawBar_(y, 4, cols_ - 12, cpu.overallUsage(), CP_BAR_LOW, CP_BAR_MED, CP_BAR_HIGH);
        drawPct_(y, cols_ - 7, cpu.overallUsage());
        y++;

        // Per-core bars: two columns side by side
        // Left column: cores 0,2,4,...   Right column: cores 1,3,5,...
        const int half  = cols_ / 2;
        const int bar_w = half - 14;  // room for "N  [bar] 100.0%"
        for (int i = 0; i < static_cast<int>(n); ++i) {
            int col = (i % 2 == 0) ? 0 : half;
            int row = y + (i / 2);

            char label[32];
            std::snprintf(label, sizeof(label), "%d", i);
            drawLabel_(row, col, label);
            drawBar_(row, col + 4, bar_w, cores[i], CP_BAR_LOW, CP_BAR_MED, CP_BAR_HIGH);
            drawPct_(row, col + 4 + bar_w + 1, cores[i]);
        }

        int core_rows = static_cast<int>((n + 1) / 2);
        cpu_section_rows_ = 1 + core_rows;
        return y + core_rows;
    }

    // -----------------------------------------------------------------------
    // Memory and Swap bars
    // Returns the next available y row.
    // -----------------------------------------------------------------------
    int drawMemSection_(const MemInfo& mem, int start_y) {
        int y = start_y;

        // Mem bar
        drawLabel_(y, 0, "Mem");
        int bar_w = cols_ - 12;
        drawBar_(y, 4, bar_w, mem.memUsedPercent(), CP_MEM_BAR, CP_MEM_BAR, CP_MEM_BAR);
        // Right side: "used / total"
        std::string memstr = MemInfo::formatKiB(mem.memUsed()) + "/" +
                             MemInfo::formatKiB(mem.memTotal);
        mvprintw(y, cols_ - static_cast<int>(memstr.size()) - 1,
                 "%s", memstr.c_str());
        y++;

        // Swap bar
        drawLabel_(y, 0, "Swp");
        drawBar_(y, 4, bar_w, mem.swapUsedPercent(), CP_SWAP_BAR, CP_SWAP_BAR, CP_SWAP_BAR);
        std::string swpstr = MemInfo::formatKiB(mem.swapUsed()) + "/" +
                             MemInfo::formatKiB(mem.swapTotal);
        mvprintw(y, cols_ - static_cast<int>(swpstr.size()) - 1,
                 "%s", swpstr.c_str());
        y++;

        return y;
    }

    // -----------------------------------------------------------------------
    // Process table: header row + scrollable process rows
    // -----------------------------------------------------------------------
    void drawProcessTable_(const std::vector<ProcessInfo>& procs,
                           int start_y,
                           int scroll_offset,
                           const std::string& current_user)
    {
        // Column header
        attron(COLOR_PAIR(CP_HEADER_BAR) | A_BOLD);
        mvhline(start_y, 0, ' ', cols_);
        mvprintw(start_y, 0,
            " %-7s %-10s %4s %4s %7s %7s %7s %1s %6s %6s %10s %s",
            "PID", "USER", "PRI", "NI",
            "VIRT", "RES", "SHR", "S",
            "CPU%", "MEM%", "TIME+", "Command");
        attroff(COLOR_PAIR(CP_HEADER_BAR) | A_BOLD);

        int y = start_y + 1;
        const int max_rows = visibleProcessRows();
        const int total    = static_cast<int>(procs.size());

        for (int i = 0; i < max_rows; ++i) {
            int idx = scroll_offset + i;
            if (idx >= total) break;
            const auto& p = procs[idx];

            // Row color: highlight root in red, current user in cyan
            int row_color = CP_DEFAULT;
            if (p.user == "root")         row_color = CP_USER_ROOT;
            else if (p.user == current_user) row_color = CP_USER_OWN;

            attron(COLOR_PAIR(row_color));

            // Print fixed columns
            mvprintw(y, 0, " %-7d %-10s %4d %4d %7s %7s %7s ",
                p.pid,
                p.user.substr(0, 10).c_str(),
                p.priority, p.nice,
                compactKiB_(p.virt).c_str(),
                compactKiB_(p.res).c_str(),
                compactKiB_(p.shr).c_str());

            attroff(COLOR_PAIR(row_color));

            // State character with its own color
            int state_color = CP_STATE_SLEP;
            if (p.state == 'R') state_color = CP_STATE_RUN;
            else if (p.state == 'T' || p.state == 'Z') state_color = CP_STATE_STOP;
            attron(COLOR_PAIR(state_color) | (p.state == 'R' ? A_BOLD : 0));
            printw("%c ", p.state);
            attroff(COLOR_PAIR(state_color) | A_BOLD);

            // CPU% — color by intensity
            int cpu_color = CP_BAR_LOW;
            if (p.cpuPct >= 80.0) cpu_color = CP_BAR_HIGH;
            else if (p.cpuPct >= 40.0) cpu_color = CP_BAR_MED;
            attron(COLOR_PAIR(cpu_color));
            printw("%6.1f ", p.cpuPct);
            attroff(COLOR_PAIR(cpu_color));

            // Rest of row in default color
            attron(COLOR_PAIR(row_color));
            printw("%6.1f %10s %s",
                p.memPct,
                p.timeStr.c_str(),
                p.command.substr(0, cols_ - 65).c_str());
            attroff(COLOR_PAIR(row_color));

            // Clear rest of line to avoid artifacts
            clrtoeol();
            y++;
        }

        // Process count info at bottom of table area
        mvprintw(y, 0, " %d processes  |  scroll: %d/%d",
                 total, scroll_offset, std::max(0, total - max_rows));
    }

    // -----------------------------------------------------------------------
    // Bottom function-key bar (htop-style)
    // -----------------------------------------------------------------------
    void drawBottomBar_() {
        const int y = rows_ - 1;
        attron(COLOR_PAIR(CP_KEY_LABEL) | A_BOLD);
        mvhline(y, 0, ' ', cols_);
        mvprintw(y, 0, " F1");
        attroff(COLOR_PAIR(CP_KEY_LABEL) | A_BOLD);
        printw("Help");

        attron(COLOR_PAIR(CP_KEY_LABEL) | A_BOLD);
        printw("  F10");
        attroff(COLOR_PAIR(CP_KEY_LABEL) | A_BOLD);
        printw("/q Quit");

        attron(COLOR_PAIR(CP_KEY_LABEL) | A_BOLD);
        printw("  Up/Dn");
        attroff(COLOR_PAIR(CP_KEY_LABEL) | A_BOLD);
        printw(" Scroll");
    }

    // -----------------------------------------------------------------------
    // Primitive drawing helpers
    // -----------------------------------------------------------------------

    void drawLabel_(int y, int x, const char* text) {
        attron(COLOR_PAIR(CP_LABEL) | A_BOLD);
        mvprintw(y, x, "%-3s", text);
        attroff(COLOR_PAIR(CP_LABEL) | A_BOLD);
    }

    // Draw a colored progress bar: [####      ]
    // Color switches based on percentage thresholds.
    void drawBar_(int y, int x, int width,
                  double pct,
                  int col_low, int col_med, int col_high)
    {
        if (width < 3) return;
        int inner = width - 2;  // space inside the brackets
        int filled = static_cast<int>(std::round(pct / 100.0 * inner));
        filled = std::clamp(filled, 0, inner);

        mvaddch(y, x, '[');
        int cp = (pct >= 80.0) ? col_high : (pct >= 60.0) ? col_med : col_low;
        attron(COLOR_PAIR(cp));
        for (int i = 0; i < filled; ++i)
            mvaddch(y, x + 1 + i, '|' | A_BOLD);
        attroff(COLOR_PAIR(cp));
        // Unfilled section — use the color's dim shade via reverse video trick
        for (int i = filled; i < inner; ++i)
            mvaddch(y, x + 1 + i, ' ');
        mvaddch(y, x + inner + 1, ']');
    }

    void drawPct_(int y, int x, double pct) {
        mvprintw(y, x, "%5.1f%%", pct);
    }

    static std::string compactKiB_(long long kib) {
        char buf[32];
        if      (kib >= 1024LL * 1024) std::snprintf(buf, sizeof(buf), "%lldG", kib / (1024*1024));
        else if (kib >= 1024)          std::snprintf(buf, sizeof(buf), "%lldM", kib / 1024);
        else                           std::snprintf(buf, sizeof(buf), "%lldK", kib);
        return buf;
    }

    // -----------------------------------------------------------------------
    // Key handling — returns false to signal quit
    // -----------------------------------------------------------------------
    bool handleKey_(int ch) {
        switch (ch) {
            case 'q': case 'Q': case KEY_F(10):
                wants_quit_ = true;
                return false;
            case KEY_UP:   case 'k':
                scroll_delta_ = -1; break;
            case KEY_DOWN: case 'j':
                scroll_delta_ = +1; break;
            case KEY_PPAGE:  // Page Up
                scroll_delta_ = -visibleProcessRows(); break;
            case KEY_NPAGE:  // Page Down
                scroll_delta_ = +visibleProcessRows(); break;
            case KEY_HOME:
                scroll_delta_ = -99999; break;
            case KEY_END:
                scroll_delta_ = +99999; break;
            default: break;
        }
        return true;
    }
};