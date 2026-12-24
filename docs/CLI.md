# Vyom CLI & Packaging Guide

Build, configure, and package cross-platform desktop & Android apps (Linux, Windows, macOS, Android) from any existing JS/TS frontend (React, Vite, Vue, Next.js, Svelte, or plain HTML) with **zero C, Rust, Xcode, or Android Studio compilers** installed.

---

## 1. Quick Start

```bash
# 1. Install Vyom in your frontend project
npm install -D vyom

# 2. Initialize vyom.conf, TypeScript types, and package.json scripts
npx vyom init

# 3. Drop your app icon in the project root
#    (512x512 or 1024x1024 icon.png recommended)

# 4. Run live dev mode (with DevTools auto-enabled)
npm run vyom:dev

# 5. Build & package native apps
npm run vyom:build
# Or package for Linux, Windows, and macOS at once:
npx vyom build --all
```

---

## 2. CLI Commands

| Command | Description |
| :--- | :--- |
| `vyom init [--full] [--force]` | Creates `vyom.conf`, adds TypeScript definitions (`vyom.d.ts`), and merges `vyom:dev`, `vyom:build`, `vyom:doctor` into `package.json`. Use `--full` to write all **40** runtime options; use `--force` to regenerate an existing `vyom.conf`. |
| `vyom dev [--url <url>] [--no-devtools]` | Starts your frontend dev server (`pkg.vyom.devCmd`), waits for `devUrl`, and launches the native Vyom window with `--devtools` enabled (unless `--no-devtools` is passed). Kills the dev server cleanly on exit. |
| `vyom build [--all] [--target <os>] [--out <dir>] [--skip-build]` | Runs your frontend build, embeds `vyom.conf` into the prebuilt runtime binary (or APK), copies `dist/`, and packages icons/bundles into `out/` (or `--out <dir>`). `--target` accepts `linux`, `windows` (`win`/`win32`), `macos` (`mac`/`darwin`), or `android` (`apk`). |
| `vyom config <list \| get \| set>` | `list [--all]` shows active (or all 40) keys; `get <key>` prints a key's value or default; `set <key> <val>` validates and updates `vyom.conf` in place. |
| `vyom doctor` | Verifies Node.js (>= 18), `vyom.conf` key/value validity, frontend `dist/`, `icon.png`, cached/local runtime binaries, and Linux system dependencies (`webkitgtk-6.0`, `gtk4`, `libsecret-1`). |
| `vyom info` | Prints host platform/arch, `app.id`, `app.protocol`, `single_instance`, and exact OS paths for `vault.vyom` and isolated WebView storage. |

---

## 3. `package.json` vs `vyom.conf`

Vyom keeps frontend build tooling separate from native runtime configuration:

### `package.json` (Frontend Build Pipeline Only)
`vyom init` preserves all your existing `dependencies`, `devDependencies`, and `scripts`, and only adds an optional `"vyom"` block:

```json
{
  "scripts": {
    "vyom:dev": "vyom dev",
    "vyom:build": "vyom build",
    "vyom:doctor": "vyom doctor"
  },
  "vyom": {
    "devCmd": "npm run dev -- --port 5173 --strictPort",
    "devUrl": "http://localhost:5173",
    "buildCmd": "npm run build",
    "buildDir": "./dist"
  }
}
```
- If `vyom.buildCmd` is omitted and `scripts.build` exists, `vyom build` automatically runs `npm run build` (pass `--skip-build` to skip).

### `vyom.conf` (All 40 Native Runtime Options)
`vyom init` generates a hardened starter `vyom.conf` out of the box:

```ini
# --- Application ---
app.name = MyApp
app.id = com.vyom.myapp
app.dist_dir = ./dist
app.single_instance = true

# --- Window ---
window.title = MyApp
window.width = 1200
window.height = 800
window.min_width = 600
window.min_height = 400
window.resizable = true
window.decorations = true
window.center_window = true

# --- WebView ---
webview.devtools = false
webview.disable_web_security = false
webview.enable_context_menu = false

# --- Permissions ---
permissions.fs.documents = false
permissions.process = false
```

Run `npx vyom init --full --force` or `npx vyom config list --all` to see all 40 options:
- **Application (5):** `app.name`, `app.id`, `app.dist_dir`, `app.single_instance`, `app.protocol`
- **Window (13):** `window.title`, `width`, `height`, `min_width`, `min_height`, `max_width`, `max_height`, `resizable`, `decorations`, `maximized`, `fullscreen`, `center_window`, `icon_name`
- **WebView (11):** `webview.url`, `devtools`, `disable_web_security`, `user_agent`, `custom_css`, `startup_script`, `javascript_enabled`, `auto_load_images`, `javascript_can_open_windows`, `enable_local_storage`, `enable_context_menu`
- **Permissions / Vyom Scope (11):** `permissions.fs.{documents,downloads,desktop,pictures,videos,music,temp,home}` (`false` | `readonly` | `true`), `permissions.fs.allow`, `permissions.process`, `permissions.process.allow`

---

## 4. App Icons & Packaging (`cli/packager.mjs`)

Drop any of the following in your project root (or `assets/`):

1. **Single `icon.png`** (`512x512` or `1024x1024` recommended):
   - Pure-JS PNG decoder/resizer (`cli/png-resize.mjs`, using Node's built-in `node:zlib`) automatically generates multi-resolution icons (`16`, `32`, `48`, `64`, `128`, `256`, `512`, `1024`) with linear-light premultiplied alpha and aspect-ratio-preserving transparent padding (`fit: "contain"`).
2. **Pre-sized PNGs in `icons/` (or `assets/icons/`):**
   - Any `.png` files inside `icons/` are matched by their PNG header dimensions and packed directly without re-resizing.
3. **Other formats / OS overrides:**
   - `icon.ico` (Windows) and `icon.icns` (macOS) are used directly if present.
   - `icon.svg`, `icon.webp`, `icon.jpg`/`jpeg` are automatically converted if `sips` (macOS), `magick`/`convert`, `rsvg-convert`, or `ffmpeg` is available on `PATH`.

### Output Layout (`vyom build --all`)
- **macOS (`out/macos/<AppName>.app/`):** Complete `.app` bundle with `Contents/MacOS/<name>`, `<dist_dir>/`, `Contents/Resources/AppIcon.icns`, and `Contents/Info.plist` (including `CFBundleURLTypes` if `app.protocol` is set).
- **Windows (`out/windows/`):** `<name>.exe`, `<dist_dir>/`, and multi-size `<name>.ico`.
- **Linux (`out/linux/`):** `<name>`, `<dist_dir>/`, `icon.png`, `icons/hicolor/<size>x<size>/apps/<app.id>.png`, and `<app.id>.desktop` (with `StartupWMClass` and `MimeType=x-scheme-handler/<protocol>;`).
- **Android (`out/android/`):** `<name>.apk` (or `<name>-unsigned.apk` if `apksigner` isn't installed) with `assets/dist/`, `assets/vyom.conf`, and `res/drawable/ic_launcher.png` injected in pure Node.js.

---

## 5. Security, Storage & Lifecycle Highlights

- **Vyom Scope (`permissions.*`):**
  - Apps can only read/write `$LOCALAPPDATA/<app.id>` by default.
  - Files/folders chosen by the user via `window.vyom.dialog.openFile()` / `openDirectory()` / `saveFile()` are **automatically granted in RAM** for that session (`openFile` & `openDirectory` are read-only; `saveFile` is read-write).
  - `vault.vyom` and `vyom.conf` are always hard-blocked from `vyom.fs.*`.
  - `permissions.process` is `false` by default; when `true`, restrict executables with `permissions.process.allow = git, ffmpeg`.
- **Vyom Vault (`window.vyom.vault`):**
  - `XChaCha20-Poly1305` encrypted `vault.vyom` store with the 32-byte master key protected by the OS keyring (`libsecret` on Linux, Windows Credential Manager, macOS Keychain, `AndroidKeyStore` on Android).
- **Isolated WebView Storage:**
  - `localStorage`, `IndexedDB`, and WebView caches are isolated per `app.id`.
- **Single Instance & OAuth Deep Links:**
  - Set `app.single_instance = true` and `app.protocol = myapp` in `vyom.conf` to focus the existing window on duplicate launches and receive `myapp://...` OAuth callbacks via `window.vyom.on("app:deep-link", ({ url }) => ...)`.
- **SHA-256 Verified Binary Downloads (`cli/download.mjs`):**
  - Prebuilt binaries downloaded from GitHub Releases are verified against `vyom-checksums.txt` before execution.
