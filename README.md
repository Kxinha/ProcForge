<div align="center">

# ⚒️ ProcForge

**A [Process Hacker / System Informer](https://systeminformer.sourceforge.io/)-style tool for Linux: native, built on the system's own primitives.**

It is not a viewer. It is a tool for **actively manipulating and controlling** the system in real time: kill, suspend, freeze, rewrite memory, inject libraries, throttle CPU/RAM/disk, close other processes' descriptors, trace with eBPF and more, all on stable Linux APIs (`procfs`, `pidfd`, `ptrace`, `process_vm_*`, `cgroups v2`, `netlink`, `eBPF`), with a Qt6 / KDE Frameworks 6 GUI running on **pure Wayland**.

![Classic theme (Process Hacker)](docs/img/procforge-classic.png)

</div>

> ⚠️ **Warning.** ProcForge gives you real power over running processes: writing to another program's memory, injecting code, closing locks, limiting resources and killing whole process trees. Use it **on your own machine** and responsibly. Every privileged action (another uid / root) goes through a **polkit** dialog; the GUI **never** runs as root.

---

## Contents

- [Why it exists](#why-it-exists)
- [Screenshots](#screenshots)
- [Features](#features)
- [Installation](#installation)
  - [One-command install (curl)](#one-command-install-curl)
  - [RPM package (Fedora / Nobara / Bazzite)](#rpm-package-fedora--nobara--bazzite)
  - [.deb package (Debian / Ubuntu)](#deb-package-debian--ubuntu)
  - [Arch Linux package (PKGBUILD)](#arch-linux-package-pkgbuild)
  - [AppImage (any distro with KDE Plasma)](#appimage-any-distro-with-kde-plasma)
  - [From source](#from-source)
  - [Updates](#updates)
- [Requirements](#requirements)
- [Architecture and security](#architecture-and-security)
- [Usage](#usage)
- [Languages and themes](#languages-and-themes)
- [Project status](#project-status)
- [License and credits](#license-and-credits)

---

## Why it exists

On Windows, Process Hacker needs a **kernel-mode driver** because the OS denies users this level of control. On Linux, that power **already belongs to the user, in user space**; it is just scattered and raw across `kill`, `gdb`, `scanmem`, `renice`, `ss`, `nsenter` and `bpftrace`. ProcForge doesn't gain access: it gives that power **one coherent GUI and direct actions**, and in several places it **goes further** than Process Hacker ever could on Windows (cgroups as a resource scalpel, per-process eBPF, namespaces/containers, window control via KWin scripting).

## Screenshots

| Classic theme (Process Hacker look) | Dark theme (Breeze) |
|---|---|
| ![classic](docs/img/procforge-classic.png) | ![dark](docs/img/procforge-dark.png) |

| Properties inspector (7 tabs) | Services tab (systemd) |
|---|---|
| ![properties](docs/img/procforge-properties.png) | ![services](docs/img/procforge-services.png) |

## Features

**Applications tab (human-friendly view)**
- Automatic grouping of **open applications** (using systemd's `cgroups v2`, XDG/Flatpak/Snap `.desktop` files, AppImages and Wine/Proton) with a friendly name, the real icon, combined CPU/memory/disk usage and subtle usage bars.
- **Direct control bar** at the bottom: focus window (Wayland/KWin, multi-PID), pause/resume the whole app, cut/restore its network, limit resources, close, force quit, and quick access to properties/priority/scanner.
- Expand any application to see its subprocesses with readable roles (*Main process*, *Tab / Renderer*, *GPU process*, etc.), or switch between **Applications**, **Apps + Background** and **All**.

**Process list**
- One-click switch between a **flat list** (globally sortable by CPU/RAM) and a live **PID tree** with **near-instant** updates via `cn_proc` events, plus quick filters (**My processes**, **All**, **Services**, **System**, **Hide kernel threads**) and a collapsible details pane.
- Process Hacker columns (Name, PID, CPU, total I/O, Private bytes, User, Description) with **category colors** (green = service, pink = root, cyan = yours, gray = suspended, yellow = kernel, green flash = new) and a **per-process icon** (the app's real icon via `.desktop`, with a system fallback).
- **Optional columns** (parent PID, threads, state, nice, virtual memory, CPU time, start time, disk reads and writes): right-click the header to choose; order and widths are saved. Processes that just exited stay **red for 1.5 s**.
- **Search** by name, command line, user or PID, with `user:name` (one user) and `pid:N` (exact PID). **Save list** (Ctrl+S) as indented TXT or CSV.
- Search/filter, sorting and a **properties inspector** (double-click) with tabs **General, Statistics** (live), **Threads** (per-thread suspend), **Token** (uid/gid, decoded *capabilities*, seccomp, SELinux), **Environment**, **Handles** (fds) and **Memory** (maps).

**Process manipulation**
- Graded signals (TERM/KILL/STOP/CONT/…) via **pidfd** (immune to PID reuse).
- Suspend/resume, **kill the whole tree**, renice, CPU affinity.
- **Priority** submenu (High, Above normal, Normal, Below normal, Idle, Custom), **go to parent process**, **open file location** and **copy** PID/name/command line/path/whole row. Confirmation before terminating or killing (system processes always ask).
- **Scheduling policy** (SCHED_OTHER/BATCH/IDLE/FIFO/RR), **ionice** and live **prlimit**.
- **Suspend/resume a single thread** (ptrace by TID).
- **Run as…**: **starts a new process** as another user, with working directory, *nice* and affinity. ProcForge doesn't just manipulate what exists; it **creates and controls** processes.

**Memory (Cheat Engine / scanmem style)**
- Value scanner with exact search, **refinement** (changed/unchanged/increased/decreased/…), **value freezing** (looped rewrite) and a **hex editor**.
- Reads/writes via `process_vm_readv/writev`.
- **Page manipulation** (Process Hacker's "Protect…/Free"): **allocate** (`mmap`), **change R/W/X protection** (`mprotect`) and **free** (`munmap`) regions in the target, executed *inside* the process through a remote libc call via ptrace.

**Injection and descriptors**
- **Library injection** (forced `dlopen` via ptrace), Linux's "DLL injection".
- **Descriptors** tab: close another process's fd (injects `close()`), the *singleton* trick, and **save a copy of an open file** via `pidfd_getfd` (recovers even deleted files the process still holds).
- **Find handles or DLLs** (Hacker › Find handles or DLLs): searches for a string in the fds and memory maps of every process, in the background.

**cgroup scalpel (beyond Windows)**
- **Live** limits on a process's **CPU %, RAM, PIDs and disk I/O**, without restarting it. Restores the original scope when removed.
- **Cut/restore all network access for a process** (context menu): handy for checking whether an app behaves differently offline without disconnecting the whole machine. DROP via `iptables`/`ip6tables` matching the process's cgroup; it reuses the resource-limit cgroup when both are active.

**eBPF, namespaces and windows**
- **Per-process eBPF** (via bpftrace): syscall counts, opened files, TCP connections.
- **Namespaces/containers**: inspect `/proc/PID/ns` and **run a command inside** the target's namespaces (`setns`).
- **Windows** (Wayland): raise, minimize, restore and close via **KWin scripting**.

**System tabs**
- **Services** (systemd), **system or user**: start/stop/restart/reload, **enable/disable**, **mask/unmask**, status/journal, filter and "Active only" (failed in red).
- **Network** (`ss`), with filter and "Listening ports only": kill the connection's owner, **close the connection** (`ss -K`), go to the process. A **"Processes with network cut"** section lists every process whose internet is currently cut (icon/name/PID/path), with an option to restore; it disappears when there are none.
- **Disk**: throughput per device.
- **System information** (Ctrl+I): live charts for CPU (total and per core), RAM and swap, disk and network.

**Interface**
- Qt6 / KDE Frameworks 6, **pure Wayland**, **en_US and pt_BR**, **System / Light / Dark / Classic (Process Hacker)** themes, stable sortable tables (no "jumping" on refresh).
- **System tray icon**: reopen the window (closing only minimizes), **check for updates** and toggle **start with the system** (XDG autostart entry).
- **In-app updates**: see [Updates](#updates).
- **Refresh interval** with a **Pause (manual)** option that turns off polling and real-time event rescans and only refreshes on F5. With an interval set, real-time events (cn_proc) use it as a floor instead of triggering stray rescans all the time on a busy system.

## Installation

### One-command install (curl)

Paste into a Linux terminal (Fedora / Nobara, Arch and derivatives, Debian 13+ / Ubuntu 24.10+). The script installs missing dependencies, builds and installs the GUI and the updater (for your user) and the privileged helper (via `sudo` or `pkexec`):

```bash
curl -fsSL https://raw.githubusercontent.com/Kxinha/ProcForge/main/install.sh | bash
```

Alternative via GitLab:

```bash
curl -fsSL https://gitlab.com/kxinha/ProcForge/-/raw/main/install.sh | bash
```

Then open **ProcForge** from the menu, or run `procforge`.

### RPM package (Fedora / Nobara / Bazzite)

Download the `.rpm` from [Releases](https://github.com/Kxinha/ProcForge/releases) and:

```bash
# Fedora / Nobara (traditional)
sudo dnf install ./procforge-*.rpm

# Bazzite and other atomic variants (rpm-ostree), requires a reboot
rpm-ostree install ./procforge-*.rpm && systemctl reboot
```

The spec lives in [`packaging/procforge.spec`](packaging/procforge.spec); to build the `.rpm` yourself:

```bash
rpmbuild -ba packaging/procforge.spec   # with the procforge-<version>.tar.gz tarball in ~/rpmbuild/SOURCES
```

### .deb package (Debian / Ubuntu)

Download the `.deb` from [Releases](https://github.com/Kxinha/ProcForge/releases) and:

```bash
sudo apt install ./procforge_*_amd64.deb
```

Packaging lives in [`debian/`](debian/) (standard debhelper/dpkg-buildpackage). It needs a Debian/Ubuntu release with **KDE Frameworks 6** in its repositories (Debian 13 "trixie"+, Ubuntu 24.10+); on older releases (without KF6) use the AppImage. To build the `.deb` yourself:

```bash
sudo apt build-dep .   # or install the Build-Depends listed in debian/control
dpkg-buildpackage -b -uc -us
```

### Arch Linux package (PKGBUILD)

`PKGBUILD` in [`packaging/PKGBUILD`](packaging/PKGBUILD):

```bash
cd packaging
makepkg -si   # builds and installs; only asks for sudo for dependency packages
```

### AppImage (any distro with KDE Plasma)

Download the `.AppImage` from [Releases](https://github.com/Kxinha/ProcForge/releases):

```bash
chmod +x ProcForge-*.AppImage
./ProcForge-*.AppImage
```

Nothing to install; it runs on any Linux distro with KDE Plasma 6 / Wayland. **Important caveat:** the AppImage only bundles the GUI (`procforge`). The privileged helper (`procforged`), which handles signals/renice/affinity on other users' processes, memory reads/writes, injection, cgroups, namespaces and eBPF, needs files installed at fixed system paths (systemd unit, polkit policy, D-Bus config) and **can't fit in a portable AppImage**. Without the helper, the AppImage gives full access to **your own processes** (same uid); actions on other users'/root processes need `./install-helper.sh` (or one of the packages above).

### From source

```bash
git clone https://github.com/Kxinha/ProcForge.git
cd ProcForge
./install.sh            # installs deps, builds and installs everything
# or manually:
cmake -B build -G Ninja && cmake --build build
QT_QPA_PLATFORM=wayland ./build/procforge          # run without installing
pkexec ./install-helper.sh                          # install only the privileged helper
```

### Updates

**Help › Check for updates** shows the new version's release notes and installs it in one click. Under the hood, `procforge-update` (installed alongside) figures out how ProcForge was installed and updates it the right way: it swaps the AppImage, uses `pacman`/`dnf`/`apt` for packages, or rebuilds the release source in place. Every file is checked against the `SHA256SUMS` published with the release before anything is replaced; without it, nothing is installed. The automatic check (at startup and every 12 h) only notifies, and can be turned off in Hacker › Options.

From the terminal:

```bash
procforge-update --check           # shows the installed and latest versions
procforge-update                   # updates (asks first)
procforge-update --version 0.5.0   # installs a specific version
```

## Requirements

**To build** (`install.sh` installs everything via `dnf`, `pacman` or `apt`; Fedora package names below):

- `cmake` (≥ 3.20), `ninja-build`, `gcc-c++` (C++20), `extra-cmake-modules`, `gettext`
- Qt6: `qt6-qtbase-devel`
- KF6: `kf6-kcoreaddons-devel`, `kf6-ki18n-devel`, `kf6-kwidgetsaddons-devel`

**At runtime:**

- **KDE Plasma 6 on Wayland** (window control uses KWin scripting) and Qt6/KF6.
- `polkit` (authorizing privileged actions) and `systemd` (helper activation).
- For specific features: `bpftrace` (eBPF), `iproute` (`ss`, Network tab), `util-linux` (`nsenter`), `libcap` (`capsh`, Token tab).
- **Optional:** `rust` + `cargo`. If present at build time, the helper's memory read/write core is built in **Rust** (memory-safe). Without them, it uses the C++ path (functionally identical).

## Architecture and security

Two binaries, one bus, **policy per granted power**:

- **`procforge`**: the GUI, runs **as you, unprivileged**. It takes the fast path directly (same uid); on `EPERM` or an inherently privileged action, it calls the helper over D-Bus (**asynchronously**, so the window doesn't freeze on the password dialog).
- **`procforged`**: a system D-Bus helper, **activated on demand**, runs as root and **immediately drops to minimal capabilities + seccomp** (systemd unit sandbox). Exits when idle. **Each method is a separate polkit action** (kill-other, write-memory, close-fd, inject-lib… are separate authorizations). It validates the target's identity by `(pid, starttime)` (anti-reuse) and audits everything to journald.

The split solves memory safety cleanly: whatever writes into another process's memory is the **helper**, which has no Qt, so it can be (and, when the toolchain is present, is) **pure Rust**, exactly where that guarantee pays off.

## Usage

- **Right-click** a process: signals, suspend, kill tree, priority/affinity/scheduling, **Memory scanner**, **Inject library**, **Limit resources (cgroup)**, **eBPF**, **Namespaces**, **Window**, **Properties**.
- **Double-click** or **Enter**: opens the **Properties** inspector (7 tabs).
- **Shortcuts**: Del terminates, Shift+Del kills the tree, Ctrl+C copies the row, Ctrl+P goes to the parent, Ctrl+K or Ctrl+F jumps to search, Ctrl+I opens system information, Ctrl+S saves the list, F5 refreshes.
- **Tabs** at the top: Processes, Services, Network, Disk.
- Actions on **another user's/root** processes trigger the **polkit dialog**.
- **Closing the window** minimizes to the **tray** (ProcForge keeps running); **Quit** really exits, from the Hacker menu or the tray icon menu.

## Languages and themes

- **View › Language**: Automatic / Português (Brasil) / English (US); restart to apply.
- **View › Theme**: System (Breeze) / Light / Dark / **Classic (Process Hacker)**, applied live. The Classic theme reproduces Process Hacker's look on Windows.
- Also available in **Hacker › Options**.

## Project status

A personal project, working and evolving. Phases 0→4 are done (process list and manipulation, D-Bus helper + polkit, memory scanner, injection + cgroup + eBPF + namespaces + cn_proc + windows), plus a tray icon with update checks and autostart, and packaging for RPM/.deb/Arch/AppImage. Technical debt and ideas in [`docs/STATUS.md`](docs/STATUS.md). History in [`CHANGELOG.md`](CHANGELOG.md) and per-version notes in [`docs/releases/`](docs/releases/) (in Portuguese).

**Tests:** `ctest --test-dir build` runs unit tests, real actions against fake apps (`tests/fake/fakeapp.cpp`, never your own processes), the whole GUI in offscreen mode and the updater against a fake release server. CI runs everything on Arch, Fedora and Debian on every push. How to publish a release: [`docs/RELEASING.md`](docs/RELEASING.md).

## License and credits

- **License:** [GPL-3.0-or-later](LICENSE). Copyright (C) 2026 Kxinha. If you share it, changed or not, the source code has to stay open under the same license and the credit to Kxinha with the link to this repository has to stay (section 7(b) of the GPL, at the end of [LICENSE](LICENSE)). **Original** code, written for Linux.
- **Inspiration:** [Process Hacker / System Informer](https://systeminformer.sourceforge.io/) (Wen Jia Liu / winsiderss), GPL, an excellent project. ProcForge is **not** affiliated with it and contains none of its code; it is an independent reimplementation that translates the tool's philosophy to native Linux primitives.
- Built with **Qt6** and **KDE Frameworks 6**.
