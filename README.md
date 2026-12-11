# KTerm

KTerm is a lightweight KDE Plasma dropdown terminal. Its terminal emulator is embedded directly in the Qt window through QTermWidget; it does not launch or embed another terminal application. The shell and terminal session remain alive while the window is hidden.

KTerm was built to fill a gap in KDE Plasma which is the lack of a dropdown terminal that reliably supports multi-monitor setups and respects each screen's scaling. It aims to make the terminal appear on the right screen at the right size, including on mixed-scaling displays.

## Build and install

Dependencies: CMake 3.20+, a C++20 compiler, Qt 6 (Widgets, Network, DBus), QTermWidget6, and KDE Frameworks 6 WindowSystem.

```sh
cmake -S . -B build
cmake --build build
cmake --install build
```

By default, the install prefix is `~/.local`. Add `~/.local/bin` to `PATH` if needed. The desktop entry is installed under `~/.local/share/applications`.

The KWin positioning script is installed under `~/.local/share/kwin/scripts`. Enable **KTerm Window Placement** in System Settings → Window Management → KWin Scripts, then apply the change.

## Usage

Run `kterm` once to start the background instance and show the terminal. Later invocations toggle it. The tray icon also toggles visibility; its menu has Show/Hide, Auto-hide on focus loss, and Quit actions.

```sh
kterm --show
kterm --hide
kterm --quit
kterm --width 80 --height 50
kterm -- --login
```

Arguments after `--` are passed to the configured shell when the initial terminal session starts. Bind `kterm --toggle` to `Meta + ~` in KDE System Settings → Shortcuts → Custom Shortcuts.

## Configuration

Create `~/.config/kterm/config.ini`:

```ini
[General]
width_percent=85
height_percent=45
auto_hide=true
shell_program=
shell_args=
color_scheme=system
background_color=system
background_opacity=1.0
blur=false
```

Window percentages accept values from 10 to 100. The auto-hide setting can also be changed from the tray menu. When `shell_program` is empty, KTerm uses `$SHELL`, falling back to `/bin/sh`; `shell_args` is a space-separated argument string. `color_scheme=system` follows the Qt/Plasma palette, choosing Nord for dark and SolarizedLight for light; you can also set any installed QTermWidget scheme name directly.

`background_color` accepts `system`, an RGB triplet such as `46,52,64`, or a hex color such as `#2e3440`. `background_opacity` accepts values from `0.1` (more transparent) to `1.0` (opaque). Set both an opacity below `1.0` and `blur=true` to request KWin's blur-behind effect.

Because the terminal is a normal Qt widget in KTerm's own window, it works with native Wayland and X11. On Wayland, the included KWin script sizes and positions it on the screen under the cursor, respecting Plasma panels and display scaling. The script obtains the configured percentages from KTerm over the session D-Bus. After updating KTerm, reinstall and reload the KWin script and restart KTerm so both use the same interface.

## Gallery

![alt text](assets/output.gif)