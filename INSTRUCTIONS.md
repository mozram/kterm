Build `alacridrop`, a lightweight, 100% native Linux dropdown terminal wrapper for KDE Plasma 6 (Wayland & X11) written in C++20 with Qt6 (`Qt6::Widgets`, `Qt6::Network`, `Qt6::DBus`) and built with CMake, embedding or managing Alacritty as the terminal backend—zero Python, zero KWin scripts, and zero shell wrappers.

### Core Requirements

1. **Single-Instance & Background Persistence (`QLocalServer` + `QLocalSocket`):**
   - When `alacridrop` is launched for the first time, start a local IPC socket server (`alacridrop-instance`) and keep the process alive in memory even when the terminal window is closed or hidden.
   - When the user runs the `alacridrop` executable again (e.g., via a KDE global shortcut like `Meta + ~`), connect to the existing local socket, send a `TOGGLE` message to the running instance, and exit the second process immediately.
   - Support CLI flags: `--toggle` (default when invoked again), `--show`, `--hide`, `--quit`, and `--` to pass extra CLI flags directly to Alacritty (e.g., `alacridrop -- --config-file ~/.config/alacritty/dropdown.toml`).

2. **System Tray Icon (`QSystemTrayIcon`):**
   - Display a persistent system tray icon in the KDE Plasma panel using the system theme icon (`utilities-terminal`).
   - Left-clicking the tray icon toggles visibility of the dropdown terminal window.
   - Right-clicking opens a clean native context menu with:
     - **Show / Hide Terminal**
     - **Quit** (terminates the Alacritty child process and exits `alacridrop` cleanly).

3. **Window Behavior, Sizing & Native Plasma Borders:**
   - Use standard server-side window decorations (`xdg-decoration` / normal `QWidget` window flags without `Qt::FramelessWindowHint`) so KDE Plasma / KWin draws its exact native Breeze/theme window border, outline color, and drop shadow automatically.
   - On Wayland, set `app.setDesktopFileName("alacridrop")` and install `alacridrop.desktop` so KWin recognizes the window class properly.
   - **Mixed-DPI Multi-Monitor Sizing (4K + 1440p safe):**
     - Before showing the window (`toggle()` / `showDropdown()`), detect the active screen (`QScreen *screen = QGuiApplication::screenAt(QCursor::pos());` falling back to `QGuiApplication::primaryScreen()`).
     - Query `QRect avail = screen->availableGeometry();` (which returns logical pixels already adjusted for fractional scaling and Plasma panels).
     - Resize the window dynamically to `width = avail.width() * 0.85` and `height = avail.height() * 0.45` (configurable via `~/.config/alacridrop/config.ini` or CLI `--width` / `--height` percentages) so it never overflows or clips when switching between high-DPI and standard-DPI monitors.
     - On X11 (or compositors allowing positioning), center horizontally at the top edge (`x = avail.x() + (avail.width() - width) / 2`, `y = avail.y()`). On Wayland, rely on KWin's active-screen placement when re-mapping a hidden window (`hide()` -> resize -> `show()` -> `raise()` -> `activateWindow()`).
   - Auto-hide when losing focus (`QEvent::WindowDeactivate`), configurable via `auto_hide=true` in `config.ini` and toggleable in the tray menu.

4. **Alacritty Backend Integration:**
   - Spawn `alacritty` as a managed `QProcess` (passing `--class alacridrop` and any user-configured flags).
   - Embed Alacritty into the Qt container window on X11 via `QWindow::fromWinId` / `QWidget::createWindowContainer`, or on Wayland launch Alacritty with a dedicated `--class alacridrop` / `--title alacridrop` and control its show/hide/minimize state cleanly, automatically respawning Alacritty if the user types `exit` or `Ctrl+D` inside the shell.

5. **Build & Installation (`CMakeLists.txt`):**
   - Standard `CMakeLists.txt` (minimum CMake 3.20) finding `Qt6 REQUIRED COMPONENTS Widgets Network DBus` with `-O2 -Wall -Wextra`.
   - Configure `cmake --install` (defaulting `CMAKE_INSTALL_PREFIX` to `$ENV{HOME}/.local`) to install:
     - Binary to `${CMAKE_INSTALL_PREFIX}/bin/alacridrop`
     - Desktop entry to `${CMAKE_INSTALL_PREFIX}/share/applications/alacridrop.desktop`
   - Include a concise `README.md` with build/install commands, config options (`width_percent`, `height_percent`, `auto_hide`, `alacritty_args`), and instructions to bind `alacridrop` to `Meta + ~` in KDE System Settings.
