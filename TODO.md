# Vyom (व्योम) — Master Engineering Roadmap & TODO

> **Vyom (व्योम)** is an ultra-featherlight (< 100 KB core), zero-dependency, cross-platform native desktop & mobile application runtime written in pure **C11**, designed as an ultra-minimalist alternative to Electron and Tauri.

This document tracks all completed milestones and outlines the comprehensive roadmap of every native function, subsystem, and architecture milestone needed for a complete, production-grade framework.

---

## 🌟 Milestone Progress Matrix

```text
[ Core IPC & O(1) Wyhash Switchboard  ]   100% [====================] (Complete)
[ Window Geometry & Controls         ]   100% [====================] (Size, Pos, Center, Topmost, Resizable, Title, Min/Max)
[ 64-Bit Chunked Filesystem Engine   ]   100% [====================] (Info, Chunk, Write, ReadDir, Touch, Rm, Rename, Move)
[ Native Dialogs                     ]   100% [====================] (OpenFile, SaveFile, OpenDirectory, Message, Confirm)
[ Native Clipboard Engine            ]   100% [====================] (writeText, readText, clear, hasText)
[ macOS (Cocoa + WKWebView)          ]   100% [====================] (Complete & CI Verified)
[ Native Notifications (Tray/Banners)]   100% [====================] (Complete & CI Verified)
[ Process & Shell Execution          ]   100% [====================] (Complete & CI Verified)
[ System Tray & Context Menus        ]   100% [====================] (Complete & CI Verified)
```

---

## Phase 1: Core Foundation & Shipped Capabilities (Complete ✅)

- [x] **Zero-Dependency C11 Runtime Core**: Standalone core binary compiles to `< 100 KB` (~99 KB Linux, 63 KB Android `libvyom.so`) without bundled Node.js or Chromium.
- [x] **O(1) Compile-Time Wyhash32 Hash Router**: 32-bit register command routing in 1 CPU cycle with zero hot-path `strcmp` and robust avalanche properties.
- [x] **Zero-Allocation JSON Parser**: Lightweight `json_get_string`, `json_get_uint64`, `json_get_bool` (`json_util.c`).
- [x] **Linux Native Backend**: GTK4 + WebKitGTK 6.0 with `jsc_value_new_string` script replies and `app://localhost/` custom URI scheme.
- [x] **Windows Native Backend**: Win32 + Microsoft WebView2 COM integration with custom virtual host mapping (`https://app.localhost`).
- [x] **Frameless Draggable Windowing**: Native OS compositor dragging (`platform_window_start_drag` using Win32 `WM_SYSCOMMAND` + `SC_MOVE` and GTK4 `gtk_window_interactive_drag_begin`).
- [x] **Native File Dialogs**:
  - `vyom:dialog:open_file` (Win32 `GetOpenFileNameW` / GTK4 `GtkFileDialog`).
  - `vyom:dialog:save_file` (Win32 `GetSaveFileNameW` / GTK4 `GtkFileDialog`).
- [x] **Native 64-Bit Chunked Filesystem Engine**:
  - `vyom:fs:file_info`: Metadata extraction (size, existence, directory check).
  - `vyom:fs:read_chunk`: Hybrid Header + Raw Data 64-bit seek streaming (`offset`, `length`, `total`, `eof`).
  - `vyom:fs:write_text`: Text file atomic creation and appending.
  - `vyom:fs:read_dir`: 64 KB zero-allocation paginated directory enumerator (`opendir` / `dirent.h`).
  - `vyom:fs:create_file`: Native touch / empty file creator.
  - `vyom:fs:create_dir`: Cross-platform directory creation (`_mkdir` on Windows, `mkdir 0755` on Linux).
  - `vyom:fs:remove`: File and directory deletion (`remove`).
  - `vyom:fs:rename` / `vyom:fs:move`: Cross-platform atomic file and directory rename & move (Win32 `MoveFileExA` / POSIX `rename`).
- [x] **Production React 19 Frontend**:
  - Modular SPA architecture bundled via Vite (`Titlebar`, `TelemetryHero`, `FsExplorer`, `DocsViewer`).
  - Dual routing support: SPA HTML5 history rewrite fallback (`__route`) + hash router.
  - CommonMark compliant Markdown renderer with CRLF (`\r\n`) normalization.

---

## Phase 2: Essential Desktop Capabilities (High Priority 🚀)

### 2.1 Native Clipboard Engine (`window.vyom.clipboard`)
- [x] **`clipboard.writeText(text)`**: Copy UTF-8 string to clipboard without browser permission prompts.
  - **Win32**: `OpenClipboard`, `EmptyClipboard`, `SetClipboardData(CF_UNICODETEXT, ...)`.
  - **Linux**: `gdk_clipboard_set_text` via GDK4.
- [x] **`clipboard.readText()`**: Read plain text from system clipboard.
  - **Win32**: `GetClipboardData(CF_UNICODETEXT)` with `WideCharToMultiByte`.
  - **Linux**: `gdk_clipboard_read_text_async`.
- [x] **`clipboard.clear()`**: Wipe system clipboard contents.
- [x] **`clipboard.hasText()`**: Fast boolean check without retrieving full payload.

### 2.2 Native Message & Confirmation Dialogs (`window.vyom.dialog`)
- [x] **`dialog.openDirectory({ title })`**: Pick a directory folder.
  - **Win32**: `IFileDialog` with `FOS_PICKFOLDERS` or `SHBrowseForFolder`.
  - **Linux**: `gtk_file_dialog_select_folder`.
  - **macOS**: `NSOpenPanel` with `canChooseDirectories = YES`.
- [x] **`dialog.message({ title, message, type })`**: Native alert popups (`info`, `warning`, `error`).
  - **Win32**: `MessageBoxW`.
  - **Linux**: `GtkAlertDialog`.
  - **macOS**: `NSAlert`.
- [x] **`dialog.confirm({ title, message, buttons })`**: Native prompt returning selected button (OK/Cancel, Yes/No).
  - **Win32**: `MessageBoxW` with `MB_OKCANCEL`.
  - **Linux**: `GtkAlertDialog` choose.
  - **macOS**: `NSAlert` with OK/Cancel.

### 2.3 Window Customization & Geometry (`window.vyom.window`)
- [x] **`window.setSize(width, height)` / `window.getSize()`**: Dynamic runtime resize across Win32, GTK4 & Cocoa.
- [x] **`window.setPosition(x, y)` / `window.getPosition()`**: Window positioning.
- [x] **`window.center()`**: Center window on active monitor.
- [x] **`window.setAlwaysOnTop(bool)`**: Pin window on top of all other windows (Win32 HWND_TOPMOST).
- [x] **`window.setResizable(bool)`**: Toggle dynamic window resizing borders and controls.
- [x] **`window.setMinSize(w, h)` / `window.setMaxSize(w, h)`**: Dynamic min/max bounds tracking.
- [x] **`window.setTitle(title)`**: Dynamic runtime titlebar updates.
- [x] **`window.isMaximized()` / `window.isMinimized()`**: Query live window state.
- [x] **`window.setFullscreen(bool)` / `window.isFullscreen()`**: Fullscreen / kiosk mode.
- [x] **`window.setFocus()` / `window.requestUserAttention()`**: Flash taskbar/dock icon on background event.
- [x] **`window.getMonitors()`**: Retrieve monitor bounds, resolution, refresh rate, and DPI scaling.

---

## Phase 3: System & Shell Integration (Medium Priority ⚡)

### 3.1 Subprocess & Shell Execution (`window.vyom.process`)
- [x] **`process.exec(command, args)`**: Execute command asynchronously with timeout, returning `{ stdout, stderr, exitCode, timedOut }`.
  - **Win32**: `CreateProcessW` with anonymous pipes, Job Object, and timeout.
  - **Linux**: `GSubprocess` async pump with `PR_SET_PDEATHSIG` + process groups.
  - **macOS**: `NSTask` + `NSPipe` + `dispatch_semaphore`.
- [x] **`process.spawn(command, args)`**: Long-running background process streaming `stdout`, `stderr`, and `exit` events via `vyom.on()`.
- [x] **`process.kill(pid)`**: O(1) `hash_u32` owned-PID verification + process group termination.

### 3.2 Standard Paths & Environment (`window.vyom.path` / `os`)
- [x] **`path.getSpecial(name)`**: Resolve OS-standard directories across Windows, Linux, and macOS:
  - `home` (`%USERPROFILE%` / `$HOME`)
  - `appData` (`%APPDATA%` / `~/.config`)
  - `desktop`
  - `documents`
  - `downloads`
  - `temp` (`GetTempPathW` / `/tmp`)
- [x] **`os.getMemory()`**: Total system RAM vs resident set size (RSS) of Vyom process.
- [x] **`os.uptime()`**: System uptime in seconds.

### 3.3 Enhanced Filesystem Operations (`window.vyom.fs`)
- [x] **`fs.copy(src, dst)`**: Fast OS-level file copy (`CopyFileW` / buffered copy).
- [x] **`fs.rename(src, dst)`**: Atomic rename / move across filesystem boundaries.
- [x] **`fs.watch(path, callback)`**: Live directory / file change watcher (`ReadDirectoryChangesW` / `inotify` / `FSEvents`).

---

## Phase 4: Native Shell Presence (System Tray & Menus 🔔)

### 4.1 System Tray & Notifications Area (`window.vyom.tray`)
- [x] **`tray.create({ icon, tooltip })`**: Spawn system tray icon.
  - **Win32**: `Shell_NotifyIconW` with `NIM_ADD`.
  - **Linux**: `StatusNotifierItem` over `GDBusConnection`.
  - **macOS**: `NSStatusBar` + `NSStatusItem`.
- [x] **`tray.setMenu(menuItems)`**: Right-click tray context menu (*Open*, *Hide*, *Separator*, *Quit*).
- [x] **`tray.destroy()`**: Clean removal on shutdown.

### 4.2 Native Desktop Notifications (`window.vyom.notification`)
- [x] **`notification.send({ title, body, icon })`**: Native banner / toast alert.
  - **Win32**: `Shell_NotifyIconW` with `NIF_INFO`.
  - **Linux**: `org.freedesktop.Notifications.Notify` over `GDBus`.
  - **macOS**: `osascript` native notification.

### 4.3 Native Window Menu Bar (`window.vyom.menu`)
- [ ] **`menu.setWindowMenu(menuTree)`**: Top application menu bar (*File*, *Edit*, *View*, *Window*, *Help*).

---

## Phase 5: App Lifecycle & Enterprise Hardening 🛡️

### 5.1 Single-Instance Mutex Lock
- [x] **`app.singleInstanceLock(appId)`**: Prevent opening duplicate instances (`app.single_instance` via `GtkApplication` / Win32 Mutex / Cocoa / Android `singleTask`).
  - **Win32**: Named Mutex (`CreateMutexW`).
  - **Linux**: File lock (`flock`) on a lockfile in runtime directory.
  - **Focus Forwarding**: Focus the existing window when a second instance tries to launch.

### 5.2 Deep Linking & Custom URL Schemes
- [x] **`protocol.register(scheme)`**: Register custom schemes (`app.protocol` via `.desktop`+`xdg-mime` / `HKCU\Software\Classes` / `openURLs` / `onNewIntent` -> `app:deep-link`).
  - **Win32**: Registry key under `HKEY_CURRENT_USER\Software\Classes\<scheme>`.
  - **Linux**: `.desktop` file MIME association.

### 5.3 Global Keyboard Shortcuts
- [ ] **`shortcuts.register(accelerator, callback)`**: System-wide global hotkeys (e.g. `Ctrl+Alt+Space`) active even when window is minimized or unfocused.
  - **Win32**: `RegisterHotKey`.
  - **Linux**: X11 `XGrabKey` or Wayland Global Shortcuts Portal.

### 5.4 Window State Persistence
- [ ] Auto-remember and restore window width, height, position, and maximized state across app reboots.

### 5.5 Windows Executable Branding (`.rc` + `windres`)
- [x] Embed custom `.ico` app icon into `build/app.exe` (`assets/app.rc` + `assets/icon.ico`).
- [ ] Embed Windows Version Manifest (`ProductName`, `CompanyName`, `LegalCopyright`, `FileVersion`).

---

## Phase 6: Cross-Platform Expansion (macOS 🍏 & Android 🤖)

- [x] Implement `src/platform/macos/app.m` using Cocoa (`NSApplication`, `NSWindow`) + `WKWebView`.
- [x] Implement `src/platform/macos/ipc.m` via `WKScriptMessageHandlerWithReply`.
- [x] Wire macOS target flags and framework links in `Makefile` (`-framework Cocoa -framework WebKit`).
- [x] Apple Silicon (ARM64) CI verification on GitHub Actions (`macos-latest`).
- [x] Implement `src/platform/android/` NDK JNI bridge (`libvyom.so`), WebView AssetLoader, `fs`/`fs_watch`/`window`/`clipboard`/`notification`/`dialog`, and compact R8 release APK (`~188 KB`).
- [ ] Implement Android file picker (`dialog.openFile` / `saveFile` via `ACTION_OPEN_DOCUMENT`).
- [ ] Implement iOS backend (`src/platform/ios/` CocoaTouch + `WKWebView`).

---

## Phase 7: Runtime Config & Zero-Compiler JS CLI 📦

- [x] `vyom.conf` zero-allocation `wyhash32` runtime config parser (`src/engine/config.c`) wired across Linux, Windows, macOS, and Android.
- [x] Executable trailer config embedding (`vyom_config_load_embedded`) + `--url` CLI override.
- [x] Framework-agnostic Node CLI (`cli/vyom.mjs` `init`, `dev`, `build [--all]`) + `package.json` `"vyom"` config.
- [x] **Zero-Compiler Android & Icon Packaging (`cli/vyom.mjs`)**:
  - [x] `--android` APK asset repacker + pure-Node APK v2 signer (`node:crypto`).
  - [x] Custom Windows `.exe` icon swap (`cli/pe-icon.mjs`) & runtime `window.icon` (`LoadImageW`).
  - [ ] macOS `strip -x` + `-Oz` in `Makefile` `release` (shrink `145 KB` -> `~85 KB`).
- [x] **Per-App WebView Storage Isolation (`app.id`)**: Isolate `localStorage` & `IndexedDB` per `app.id` (`WebKitNetworkSession` on Linux, `userDataFolder` on Windows, `WKWebsiteDataStore` on macOS).
- [x] **External Links (`shell.openExternal` & `target="_blank"`)**: Open external URLs in the OS default browser (`g_app_info_launch_default_for_uri` / `ShellExecuteW` / `NSWorkspace` / `Intent.ACTION_VIEW`).
- [x] **Linux SPA Reload Fallback**: Ensure `linux/app.c` falls back to `index.html` on unknown `app://localhost/<route>` paths (matching Windows/macOS/Android).
- [x] **Vyom Kavach / Vault (`window.vyom.vault`)**: OS-backed encrypted secrets (`CredWriteW`/`CredReadW` Win32, `libsecret` Linux, `Keychain` macOS, `AndroidKeyStore` Android).
- [x] **Vyom Scope (`permissions.*` in `vyom.conf`)**: Command & path sandbox (`permissions.fs.*`, `permissions.process`, Dialog Auto-Grant) enforced at C dispatch.
- [ ] **Auto-Updater (`vyom.updater`)**: Manifest/GitHub Release update check & OTA bundle support (desktop + mobile).
- [ ] Publish prebuilt binaries + npm `vyom` package (`postinstall` / `v0.1.0` GitHub Release) once all OSes are battle-tested.

---

## ⚡ Performance & Optimization Backlog

- [ ] **`json_util.c` (`json_extract` 1-Pass Scanner)**: Single-pass `json_field_t[]` descriptor extractor (eliminates repeated `strstr` scans, handles spaces before `:`, ignores keys inside string values), plus `memcpy` fast-path.
- [ ] **Raw Binary IPC (`ArrayBuffer` / `Uint8Array`)**: Bypass UTF-8 string conversion (`jsc_value_new_typed_array` / binary response) to push file/data transfers toward 2,000+ MB/s.
- [ ] **Shared `JSON_ESC_LUT` Helper**: Reuse the 256-byte LUT + span `memcpy` across `clipboard.c` and `linux/process.c` (`emit_pipe_chunk`).
- [ ] **O(1) Hashed PID→Pipe Table in Platform Process Backends**: Replace the 16-slot linear scan in `platform_process_write` / `close_stdin` (`linux/process.c`, `windows/process.c`, `macos/process.m`) with open-addressed hashing (`hash_u32`) or a shared `vyom_pid_slot` helper once bidirectional streaming is complete.

---

## 📐 Architecture Rules & Coding Standards

1. **Zero Unnecessary Mallocs on Hot Paths**: Hot switchboards and IPC replies must use stack buffers or `.bss` static buffers wherever sizes are bounded.
2. **Compile-Time Wyhash32 Hashing**: Every new command must define an integer Wyhash32 hash constant in `registry.c` for 1-cycle CPU dispatch.
3. **No External Shared Libraries**: Keep Windows builds linking strictly against core system DLLs (`user32`, `gdi32`, `ole32`, `comdlg32`, `shlwapi`).
4. **UTF-8 Everywhere Internal**: Convert to/from UTF-16 (`wchar_t`) strictly at Win32 API boundaries; keep all C engine logic pure UTF-8.
5. **No Node.js / Python Dependency in Production**: Pre-compile all web bundles into `dist/` so end-users and C build tools only require `make` and `gcc`.

---

## 🌱 To-Might-Do / Future Ideas

- [ ] **Microkernel Core (<100 KB) via First-Party Plugins**:
  - Keep a tiny core runtime (`window`, `ipc`, `config`, `scope`, `worker`, `plugin`, `native_path`, `clipboard`, `dialog`) for thin web-wrapper apps (~70–90 KB), and split heavy non-UI modules (`crypto` + `vault`, `http`, `fs` + `process`) into optional first-party plugins (`app.plugins`) alongside `sqlite` / `sankram`.
  - Also add `-flto -fdata-sections -fno-unwind-tables` + `strip -s -R .comment -R .note*` and `bridge.js` minification in `Makefile` `release` to shave ~68+ KB off Linux binaries.

