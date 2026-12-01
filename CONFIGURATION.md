# Vyom Developer Configuration & Customization Guide

> A complete audit of every setting a developer can configure today — and every hardcoded value across the C/Obj-C backends that **should** be made configurable (e.g. via a central `vyom.config.json` or generated `include/config.h`).

---

## 1. Entry Point Configuration (`src/main.c` & `include/app.h`)

Currently, the primary developer-facing configuration lives in [`src/main.c`](src/main.c#L19-L40), backed by the structs in [`include/app.h`](include/app.h#L8-L49).

### Window Settings (`window_config_t`)

| Field | Current Value / Type | File & Line | What It Controls |
|---|---|---|---|
| `.title` | `"Vyom"` (`const char *`) | [`src/main.c#L20`](src/main.c#L20), [`include/app.h#L9`](include/app.h#L9) | Initial OS window titlebar text |
| `.width` / `.height` | `1200` / `800` (`int`) | [`src/main.c#L21-L22`](src/main.c#L21-L22), [`include/app.h#L10-L11`](include/app.h#L10-L11) | Initial window dimensions in pixels |
| `.min_width` / `.min_height` | `600` / `400` (`int`) | [`src/main.c#L23-L24`](src/main.c#L23-L24), [`include/app.h#L13-L14`](include/app.h#L13-L14) | Minimum resize bounds (`0` = unconstrained) |
| `.max_width` / `.max_height` | unset (`0`) (`int`) | [`include/app.h#L16-L17`](include/app.h#L16-L17) | Maximum resize bounds (currently enforced on Windows via `WM_GETMINMAXINFO`) |
| `.resizable` | `true` (`bool`) | [`src/main.c#L25`](src/main.c#L25), [`include/app.h#L19`](include/app.h#L19) | Allow user resizing & maximize button |
| `.decorations` | `false` (`bool`) | [`src/main.c#L26`](src/main.c#L26), [`include/app.h#L20`](include/app.h#L20) | Frameless / custom titlebar mode (`false` hides native chrome) |
| `.maximized` | unset (`false`) (`bool`) | [`include/app.h#L21`](include/app.h#L21) | Launch window maximized |
| `.fullscreen` | unset (`false`) (`bool`) | [`include/app.h#L22`](include/app.h#L22) | Launch window fullscreen (Linux GTK4 wired at [`src/platform/linux/app.c#L147`](src/platform/linux/app.c#L147)) |
| `.center_window` | unset (`false`) (`bool`) | [`include/app.h#L23`](include/app.h#L23) | Center window on screen at startup |
| `.icon_name` | unset (`NULL`) (`const char *`) | [`include/app.h#L25`](include/app.h#L25) | GTK themed icon name on Linux ([`src/platform/linux/app.c#L148`](src/platform/linux/app.c#L148)) |

### WebView Settings (`webview_config_t`)

| Field | Current Value / Type | File & Line | What It Controls |
|---|---|---|---|
| `.url` | `"app://localhost/index.html"` | [`src/main.c#L30`](src/main.c#L30), [`include/app.h#L30`](include/app.h#L30) | Entry URL (`app://` custom scheme or `http://localhost:5173` for dev HMR) |
| `.developer_extras` | `true` (`bool`) | [`src/main.c#L31`](src/main.c#L31), [`include/app.h#L36`](include/app.h#L36) | Enables Web Inspector / DevTools (turn `false` for production!) |
| `.disable_web_security` | `true` (`bool`) | [`src/main.c#L32`](src/main.c#L32), [`include/app.h#L37`](include/app.h#L37) | Relaxes CORS / mixed-content checks in WebKitGTK |
| `.javascript_enabled` | `true` (`bool`) | [`src/main.c#L33`](src/main.c#L33), [`include/app.h#L35`](include/app.h#L35) | Enables JS execution |
| `.auto_load_images` | `true` (`bool`) | [`src/main.c#L34`](src/main.c#L34), [`include/app.h#L39`](include/app.h#L39) | Automatically load images |
| `.user_agent` | unset (`NULL`) | [`include/app.h#L31`](include/app.h#L31) | Custom HTTP `User-Agent` string (wired on Linux at [`src/platform/linux/app.c#L150-L151`](src/platform/linux/app.c#L150-L151)) |
| `.custom_css` | unset (`NULL`) | [`include/app.h#L32`](include/app.h#L32) | User stylesheet injected at startup (wired on Linux at [`src/platform/linux/app.c#L181-L191`](src/platform/linux/app.c#L181-L191)) |
| `.startup_script` | unset (`NULL`) | [`include/app.h#L33`](include/app.h#L33) | JS injected at document start before page scripts (wired on Linux at [`src/platform/linux/app.c#L169-L179`](src/platform/linux/app.c#L169-L179)) |

---

## 2. App Icons & Visual Branding

| Asset / Hook | File & Line | Purpose |
|---|---|---|
| `assets/icon.png` | [`assets/icon.png`](assets/icon.png) | `512x512` transparent-corner RGBA icon loaded at runtime on macOS |
| `assets/icon.ico` | [`assets/icon.ico`](assets/icon.ico) | Multi-resolution Windows icon (`256/128/64/32/16px`) |
| Windows Resource Script | [`assets/app.rc#L1`](assets/app.rc#L1) | Embeds `assets/icon.ico` as resource ID `1` into the `.exe` |
| Windows Window Icon | [`src/platform/windows/app.c#L280-L281`](src/platform/windows/app.c#L280-L281) | Loads `MAKEINTRESOURCEW(1)` for `hIcon` & `hIconSm` (taskbar + Alt-Tab) |
| Windows Tray Icon | [`src/platform/windows/tray.c#L22-L23`](src/platform/windows/tray.c#L22-L23) | Loads `MAKEINTRESOURCEW(1)` for system tray & toast notifications |
| macOS Dock Icon | [`src/platform/macos/app.m#L86-L87`](src/platform/macos/app.m#L86-L87) | Loads `assets/icon.png` via `[NSApp setApplicationIconImage:]` |
| macOS Tray Label | [`src/platform/macos/tray.m#L49`](src/platform/macos/tray.m#L49) | Hardcoded status bar text `@"V"` (should support an image or configurable title) |
| Linux Tray Icon | [`src/platform/linux/tray.c#L38`](src/platform/linux/tray.c#L38) | Hardcoded fallback theme icon `"applications-system"` |

---

## 3. Hardcoded Platform Identifiers (Candidates to Centralize)

These strings are currently hardcoded per-OS and **should** be driven from a single `app_id` / `app_name` / `dist_dir` config so a developer can white-label their app in one place:

### App ID, Window Class & Branding Strings

| Platform | Hardcoded Value | File & Line | What It Affects |
|---|---|---|---|
| **Linux** | `"com.vyom.app"` | [`src/platform/linux/app.c#L199`](src/platform/linux/app.c#L199) | GTK4 `GtkApplication` D-Bus / Wayland `app_id` (dock grouping & single-instance) |
| **Linux** | `"vyom-app"` | [`src/platform/linux/tray.c#L107`](src/platform/linux/tray.c#L107) | StatusNotifierItem D-Bus `Id` property |
| **Linux** | `"Vyom"` | [`src/platform/linux/tray.c#L21`](src/platform/linux/tray.c#L21), [`L24`](src/platform/linux/tray.c#L24), [`L37`](src/platform/linux/tray.c#L37) | Notification app name/fallback title & default tray tooltip |
| **Windows** | `L"Vyom.Desktop.App"` | [`src/platform/windows/app.c#L267`](src/platform/windows/app.c#L267) | `SetCurrentProcessExplicitAppUserModelID` (taskbar grouping & notifications) |
| **Windows** | `L"VyomWindow"` | [`src/platform/windows/app.c#L278`](src/platform/windows/app.c#L278), [`L292`](src/platform/windows/app.c#L292) | Win32 `WNDCLASSEXW` class name |
| **Windows** | `L"DesktopApp"` | [`src/platform/windows/app.c#L274`](src/platform/windows/app.c#L274) | Fallback window title when `config->window->title` is `NULL` |
| **Windows** | `L"Vyom"` / `"Vyom"` | [`src/platform/windows/tray.c#L24`](src/platform/windows/tray.c#L24), [`L37`](src/platform/windows/tray.c#L37), [`L44`](src/platform/windows/tray.c#L44) | Default tray tooltip & balloon notification title |
| **macOS** | `"Vyom"` | [`src/platform/macos/app.m#L125`](src/platform/macos/app.m#L125), [`src/platform/macos/tray.m#L27`](src/platform/macos/tray.m#L27), [`L44`](src/platform/macos/tray.m#L44) | Fallback window title, notification title, and tray tooltip |

### Frontend Asset Root & Custom URI Scheme

| Platform | Hardcoded Value | File & Line | What It Controls |
|---|---|---|---|
| **Linux** | `"./dist"` & `"app"` scheme | [`src/platform/linux/app.c#L118-L121`](src/platform/linux/app.c#L118-L121) | Folder served for `app://localhost/...` |
| **macOS** | `@"./dist"` & `@"app"` scheme | [`src/platform/macos/app.m#L139-L140`](src/platform/macos/app.m#L139-L140) | Folder served for `app://localhost/...` |
| **Windows** | `L"dist"` & `L"https://app.localhost/"` | [`src/platform/windows/app.c#L85`](src/platform/windows/app.c#L85), [`L174`](src/platform/windows/app.c#L174), [`L180`](src/platform/windows/app.c#L180), [`L186`](src/platform/windows/app.c#L186) | WebView2 virtual host mapping & initial navigation URL |

---

## 4. Build & Packaging (`Makefile`)

| Variable / Rule | Current Value | File & Line | What It Controls |
|---|---|---|---|
| `TARGET` | `$(BUILD_DIR)/app$(EXE)` | [`Makefile#L42`](Makefile#L42) | Output executable name (`build/app` or `build/app.exe`) |
| `CFLAGS` | `-Wall -Wextra -O2 -std=c11` | [`Makefile#L2`](Makefile#L2) | Default optimization & C standard flags |
| `WINDRES` | `windres` | [`Makefile#L12`](Makefile#L12) | Windows resource compiler (override for MinGW cross-compile) |
| `$(BUILD_DIR)/app_res.o` | `assets/app.rc assets/icon.ico` | [`Makefile#L68`](Makefile#L68) | Links icon resource into Windows binary |

---

## 5. Recommended Next Step for Developer Ergonomics

When you finish your review and want to make this cleanly configurable without editing platform `.c`/`.m` files:
1. **Add `app_id`, `app_name`, `dist_dir`, and `icon_path` to `app_config_t`** in [`include/app.h`](include/app.h#L46-L49), and pass them into `linux/app.c`, `windows/app.c`, `macos/app.m`, and `tray.*`.
2. **Optional `vyom.config.json` -> `build/config.h` generator** (using `tools/embed.c` or a small build step) so developers edit one JSON file (`name`, `appId`, `version`, `window`, `icon`, `distDir`, `devUrl`) and `Makefile` updates `TARGET`, `assets/app.rc`, and `include/config.h` automatically.
