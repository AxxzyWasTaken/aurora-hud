# aurora-hud

A zero-overhead 1 Hz native Apple Silicon terminal HUD written in [Blood](https://blood-lang.org).

Displays live battery status, rolling power sparkline, auto-discovered Apple SMC power rails, per-policy CPU frequencies, GPU IRQ rate, SoC die temperature, and live `aurora-focus` status across Apple Silicon Macs running Linux (M1 through M4+ families, e.g. J316c through J616C).

## Features

- **Zero idle wakeups between ticks:** Sleeps in kernel `poll(2)` via a minimal POSIX `termios` + `ioctl(TIOCGWINSZ)` + `poll(2)` C shim (`c_src/tty_shim.c`), cleanly restoring terminal state on `q`, `Ctrl-C`, or `SIGTERM`.
- **Zero-allocation hot render loop:** Reuses a single pre-allocated `std.bytes.Bytes` frame buffer (`buf.clear()` each tick) inside `render_frame_into`, verified with Blood's `@budget(max_heap_allocs: 0)` budget check and `std.perf.heap_allocs()` delta assertions.
- **Auto-discovered Apple Silicon telemetry:**
  - **Header:** Hostname, device-tree SoC / board identity, `platform_profile`, active `mem_sleep`, backlight %, battery % & status, and estimated remaining hours (`energy_now / power_now`).
  - **Power Sparkline:** Live wattage (`PSTR`, battery `power_now`, or rail sum), session `min / avg / max`, and a 60-sample Unicode block sparkline (`▁▂▃▄▅▆▇█`).
  - **SMC Power Rails:** Auto-discovered `macsmc_hwmon` power rails (with optional `/sys/kernel/debug/macsmc-hwmon/keys` fallback), sorted descending by wattage with proportional bars and percentage of total.
  - **CPU, GPU & Thermal:** Per-policy `cpufreq` current/max MHz & governor, GPU IRQ/s delta from `/proc/interrupts` (`aurora` / `asahi`), and SoC die temperature (`macsmc_soc_die` thermal zone or `macsmc_hwmon` fallback, color-coded cool / warm / hot).
  - **`aurora-focus`:** Live status from `/run/user/<uid>/aurora-focus/state.json` (backend, profile, cap, focused vs capped `app.slice` units).
- **Adaptive UTF-8 layout:** Auto-adapts to terminal width (handling `SIGWINCH`), with truecolor ANSI styling and `--no-color` / `NO_COLOR` plain fallback.

## Usage

```sh
aurora-hud [OPTIONS]
```

Options:
- `--once` — Render a single frame to stdout and exit `0` (script/SSH friendly)
- `--interval-ms N` — Refresh interval in milliseconds (default `1000`, range `100..60000`)
- `--sysfs DIR` — Override sysfs/procfs root directory (for deterministic testing)
- `--no-color` — Disable ANSI color output
- `-h`, `--help` — Print usage and exit

Interactive keys:
- `q` / `Ctrl-C` — Quit and restore terminal
- `p` — Pause / resume sampling
- `r` — Reset session min/avg/max power statistics

## Build & Test

Requires Blood `0.0.24` and Clang 16+.

```sh
blood check
blood test
blood lint
blood build --release -o aurora-hud
```

## Author

AxxzyWasTaken <axxzytte@gmail.com>
