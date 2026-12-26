# Vyom CLI & Packaging Guide

Build, configure, sign, and package cross-platform desktop & Android apps (**Linux, Windows, macOS, Android**) from any existing JS/TS frontend (React, Vite, Vue, Next.js, Svelte, or plain HTML) with **zero C, Rust, Xcode, or Android Studio compilers** required.

---

## 1. Quick Start

```bash
# 1. Install Vyom in your frontend project
npm install -D vyom

# 2. Initialize vyom.conf, TypeScript types, and package.json scripts
npx vyom init

# 3. Drop your app icon in the project root (512x512 or 1024x1024 icon.png recommended)

# 4. Run live dev mode (auto-starts dev server + native window with DevTools)
npm run vyom:dev

# 5. Build & package native apps
npm run vyom:build
# Or package for Linux, Windows, macOS, and Android at once:
npx vyom build --all
```

---

## 2. CLI Commands & Flags

| Command | Flags / Args | Description |
| :--- | :--- | :--- |
| `vyom init` | `--full`, `--force` | Creates `vyom.conf`, copies `vyom.d.ts` (into `src/` if present, else project root), and merges `vyom:dev`, `vyom:build`, `vyom:doctor` + `"vyom"` metadata into `package.json`. `--full` writes all **40** runtime options; `--force` overwrites an existing `vyom.conf`. |
| `vyom dev` | `--url <url>`, `--no-devtools` | Starts `pkg.vyom.devCmd` (unless `--url` is passed), polls until the dev URL responds, and launches the native Vyom runtime with `--devtools` enabled (unless `--no-devtools` is passed). Kills the dev server cleanly when the window closes. |
| `vyom build` | `--all`, `--target <os>`, `--out <dir>`, `--skip-build`, `--no-sign`, `--key <pem>`, `--cert <pem\|der>` | Runs your frontend build, resolves the target binary/APK, embeds `vyom.conf`, resizes/packs icons, and outputs ready-to-run packages in `out/` (or `--out <dir>`). `--target` accepts `linux`, `windows` (`win`, `win32`), `macos` (`mac`, `darwin`), or `android` (`apk`). |
| `vyom upgrade` | `--all`, `--target <os>` | Downloads & SHA-256 verifies the latest prebuilt runtime binaries from GitHub Releases into `cli/bin/` (by default upgrades your host OS + any cached targets; `--all` upgrades all 4 platforms). |
| `vyom config` | `list [--all]`, `get <key>`, `set <key> <val>` | Inspect or update `vyom.conf` with schema validation. `list` shows active keys (`--all` shows all 40 with defaults); `get` prints the current or default value; `set` validates and updates `vyom.conf` in place. |
| `vyom doctor` | — | Checks Node.js (`>= 18`), `vyom.conf` validity, frontend `dist/`, app icon presence, cached/local runtime binaries, and Linux system libraries (`webkitgtk-6.0`, `gtk4`, `libsecret-1`). |
| `vyom info` | — | Prints host platform/arch, `app.id`, `app.protocol`, `single_instance`, and exact OS paths for `vault.vyom` and isolated WebView storage. |

---

## 3. How `vyom dev` Works (Live Dev Flow)

1. Reads `vyom.conf` (`app.name`, `app.id`, etc.) and `package.json` (`pkg.vyom.devCmd`, `pkg.vyom.devUrl`).
2. Resolves the host runtime binary via `resolveTargetBin()`:
   - Local build (`build/app` or `build/app.exe`) → cached binary (`cli/bin/<asset>`) → SHA-256 verified download from GitHub Releases (`vyom-checksums.txt`).
3. If `--url <url>` is **not** passed and `pkg.vyom.devCmd` is configured, spawns your frontend dev server (`npm run dev -- --port 5173 --strictPort`, etc.).
4. Polls the target URL over HTTP/HTTPS every `150ms` until it responds.
5. Spawns the native Vyom window pointing at `--url <devUrl>` with `--devtools` (unless `--no-devtools` is passed).
6. When the native window exits, terminates the child dev server process cleanly.

---

## 4. How `vyom build` Works (End-to-End Flow)

```text
vyom build
  │
  ├─ 1. Read package.json + vyom.conf
  ├─ 2. Run frontend build (pkg.vyom.buildCmd or `npm run build`, unless --skip-build)
  ├─ 3. Verify frontend output directory exists (pkg.vyom.buildDir -> app.dist_dir -> ./dist)
  │
  └─ For each target (host default, --target <os>, or --all):
       │
       ├─ 4. Resolve runtime binary/APK (resolveTargetBin):
       │      a) Android only: src/platform/android/app/build/outputs/apk/release/app-release.apk
       │      b) Host desktop: build/app (or build/app.exe)
       │      c) Cached CLI binary: cli/bin/<asset>
       │      d) Remote release: download from GitHub Releases & verify SHA-256 (vyom-checksums.txt)
       │
       ├─ 5. Desktop (Linux / Windows / macOS):
       │      • Append [vyom.conf bytes] + [uint32le len]["VYOM"] trailer to native binary
       │      • Copy frontend dist/ into output bundle
       │      • Generate multi-size icons (.ico / .icns / hicolor PNGs) & metadata (.desktop / Info.plist)
       │
       └─ 6. Android (cli/apk-zip.mjs + cli/apk-sign.mjs):
              • Read template APK as ZIP
              • Strip old assets/dist/*, assets/vyom.conf, stale META-INF/* v1 signatures
              • Inject dist/ -> assets/dist/, vyom.conf -> assets/vyom.conf
              • Replace res/drawable/ic_launcher.png if a project icon is present
              • Write 4-byte aligned ZIP
              • Sign with APK Signature Scheme v2 (unless --no-sign) -> <name>.apk
```

### Target Binary Resolution Order
When `vyom build` looks for a target binary (`cli/vyom.mjs` → `resolveTargetBin`), it checks in this exact order:
1. **Local Android release APK** (for `android`): `src/platform/android/app/build/outputs/apk/release/app-release.apk`
2. **Local host build** (when target matches current OS/arch): `build/app` (or `build/app.exe` on Windows)
3. **Cached prebuilt binary**: `cli/bin/<asset>` (`vyom-linux-x64`, `vyom-win32-x64.exe`, `vyom-darwin-arm64`, `vyom-android.apk`)
4. **GitHub Release download (`cli/download.mjs`)**: downloads the release asset and verifies its SHA-256 digest against `vyom-checksums.txt` before caching it in `cli/bin/`.

---

## 5. `package.json` vs `vyom.conf`

Vyom keeps frontend build tooling separate from native runtime configuration:

### `package.json` (Frontend Build Pipeline Only)
`vyom init` preserves all your existing `dependencies`, `devDependencies`, and `scripts`, and only adds `vyom:*` scripts plus an optional `"vyom"` block:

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

Run `npx vyom init --full --force` or `npx vyom config list --all` to see all **40** options:
- **Application (5):** `app.name`, `app.id`, `app.dist_dir`, `app.single_instance`, `app.protocol`
- **Window (13):** `window.title`, `width`, `height`, `min_width`, `min_height`, `max_width`, `max_height`, `resizable`, `decorations`, `maximized`, `fullscreen`, `center_window`, `icon_name`
- **WebView (11):** `webview.url`, `devtools`, `disable_web_security`, `user_agent`, `custom_css`, `startup_script`, `javascript_enabled`, `auto_load_images`, `javascript_can_open_windows`, `enable_local_storage`, `enable_context_menu`
- **Permissions / Vyom Scope (11):** `permissions.fs.{documents,downloads,desktop,pictures,videos,music,temp,home}` (`false` | `readonly` | `true`), `permissions.fs.allow`, `permissions.process`, `permissions.process.allow`

---

## 6. App Icons & Output Layout (`cli/packager.mjs`)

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
- **Android (`out/android/`):** `<name>.apk` (or `<name>-unsigned.apk` with `--no-sign`) with `assets/dist/`, `assets/vyom.conf`, and `res/drawable/ic_launcher.png` injected and signed with **APK Signature Scheme v2** in pure Node.js (zero Android SDK or Java required; ready to install on Android 7.0–15+).

---

## 7. Android APK Signing & Verification (`cli/apk-sign.mjs`)

Vyom signs Android APKs in pure Node.js (`node:crypto`) using **APK Signature Scheme v2** (required by Android 11+ / API 30+, supported on Android 7.0+):

1. **Default Debug Signing (Automatic):**
   - Generates a persistent RSA-2048 key + self-signed X.509 certificate (`CN=Vyom Debug`, valid `2024`–`2050`) and caches it at `~/.vyom/android-debug-key.json` (`0o600` file permissions, `0o700` directory).
   - Reusing the same cached key means future builds can upgrade over the previous APK without uninstalling first.
2. **Custom Release Signing (`--key` & `--cert` or Env Vars):**
   - Pass `--key <private.pem> --cert <cert.pem|der>` (or set `VYOM_ANDROID_KEY` / `VYOM_ANDROID_CERT`) to sign directly with your own RSA private key and X.509 certificate without writing secrets into `vyom.conf`:
     ```bash
     npx vyom build --target android --key ./release-key.pem --cert ./release-cert.pem
     ```
3. **External Signing (`--no-sign`):**
   - Outputs `<name>-unsigned.apk` so you can sign with Google's `apksigner`, Android Studio, or a CI keystore workflow:
     ```bash
     npx vyom build --target android --no-sign
     apksigner sign --ks release.jks --out out/my-app.apk out/my-app-unsigned.apk
     ```

### Verifying & Installing Locally
If you have Android SDK Build-Tools installed, you can verify any Vyom-signed APK directly:
```bash
apksigner verify --verbose --print-certs out/my-app.apk
adb install -r out/my-app.apk
```

---

## 8. Security, Storage & Lifecycle Highlights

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
