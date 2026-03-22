# cpptop

A terminal-based system monitor written in modern C++17, inspired by `htop`.
Reads live data directly from the Linux `/proc` virtual filesystem and renders
a color TUI using ncurses.

![cpptop screenshot](screenshot.png)

## Features

- **CPU meters** — overall usage bar + per-core bars, color-coded by load
- **Memory & Swap bars** — htop-style accounting using `MemAvailable`
- **Process table** — PID, USER, PRI, NI, VIRT, RES, SHR, State, CPU%, MEM%, TIME+, Command
- **Color coding** — your processes in cyan, root in red, running state in green
- **Keyboard navigation** — arrow keys, Page Up/Down, Home/End to scroll
- **Non-blocking refresh loop** — 1-second refresh via `ncurses timeout()`

## Dependencies

- C++17 compiler (GCC 9+ or Clang 10+)
- CMake 3.16+
- ncurses development headers
- Linux (reads from `/proc`)

## Build

```bash
# Install dependencies (Debian/Ubuntu)
sudo apt install build-essential cmake libncurses-dev

# Clone and build
git clone https://github.com/YOUR_USERNAME/cpptop.git
cd cpptop
mkdir build && cd build
cmake ..
make
./cpptop
```

## Controls

| Key | Action |
|-----|--------|
| `q` / `F10` | Quit |
| `↑` / `k` | Scroll up |
| `↓` / `j` | Scroll down |
| `Page Up` | Scroll one page up |
| `Page Down` | Scroll one page down |
| `Home` | Jump to top |
| `End` | Jump to bottom |

## Architecture

The project is split into three distinct layers:

```
[ /proc filesystem ]
        ↓
[ Data Layer ]
  cpu_stat.h       — reads /proc/stat, computes CPU% via two-snapshot delta
  mem_info.h       — reads /proc/meminfo, exposes used/available/swap
  process_reader.h — iterates /proc/[pid]/stat per process, computes per-process CPU%
        ↓
[ UI Layer ]
  ui.h             — ncurses rendering, color pairs, keyboard input
        ↓
[ Entry Point ]
  main.cpp         — main loop: refresh → sort → draw → handle input
```

### Key design decisions

- **Two-snapshot CPU delta**: a single `/proc/stat` read gives cumulative ticks
  since boot — meaningless on its own. CPU% is always `active_delta / total_delta`
  between two reads separated by ~1 second.

- **`MemAvailable` not `MemFree`**: Linux uses free RAM for disk cache.
  `MemFree` understates available memory; `MemAvailable` is what the kernel
  actually reports as usable without swapping.

- **Process vanishing**: `/proc/[pid]` directories appear and disappear as
  processes start and die. Every file open is guarded — a missing PID is
  silently skipped, not a crash.

- **`timeout(1000)` non-blocking loop**: instead of `sleep(1)` + poll,
  `ncurses timeout()` makes `getch()` itself act as the 1-second timer.
  Keypresses are handled immediately; the screen refreshes every second.

- **Colored background bars**: WSL/Windows Terminal doesn't render colored
  foreground characters reliably inside ncurses. Bars use space characters
  on a colored background instead — a solid color block in every terminal.

## License

MIT