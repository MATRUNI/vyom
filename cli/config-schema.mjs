// Single source of truth for all 40 vyom.conf keys (matches src/engine/config.c)

export const CONFIG_SCHEMA = {
  // --- Application ---
  "app.name":            { section: "Application", type: "string", default: "Vyom",          core: true,  desc: "Display name of the application" },
  "app.id":              { section: "Application", type: "appId",  default: "com.vyom.app",  core: true,  desc: "Reverse-DNS identifier (e.g. com.company.app)" },
  "app.dist_dir":        { section: "Application", type: "string", default: "./dist",        core: true,  desc: "Built frontend directory" },
  "app.single_instance": { section: "Application", type: "bool",   default: "true",          core: true,  desc: "Prevent duplicate app windows (focus existing instead)" },
  "app.protocol":        { section: "Application", type: "string", default: "",              core: false, desc: "Custom deep-link URL scheme (e.g. myapp for myapp://)" },
  "app.plugins":         { section: "Application", type: "string", default: "",              core: false, desc: "Comma-separated native plugin names in plugins/" },

  // --- Window ---
  "window.title":         { section: "Window", type: "string", default: "Vyom",  core: true,  desc: "Window title bar text" },
  "window.width":         { section: "Window", type: "int",    default: "1200",  core: true,  desc: "Initial window width in pixels" },
  "window.height":        { section: "Window", type: "int",    default: "800",   core: true,  desc: "Initial window height in pixels" },
  "window.min_width":     { section: "Window", type: "int",    default: "600",   core: true,  desc: "Minimum window width (0 = none)" },
  "window.min_height":    { section: "Window", type: "int",    default: "400",   core: true,  desc: "Minimum window height (0 = none)" },
  "window.max_width":     { section: "Window", type: "int",    default: "0",     core: false, desc: "Maximum window width (0 = unlimited)" },
  "window.max_height":    { section: "Window", type: "int",    default: "0",     core: false, desc: "Maximum window height (0 = unlimited)" },
  "window.resizable":     { section: "Window", type: "bool",   default: "true",  core: true,  desc: "Allow user resizing" },
  "window.decorations":   { section: "Window", type: "bool",   default: "true",  core: true,  desc: "Show native OS titlebar and borders" },
  "window.maximized":     { section: "Window", type: "bool",   default: "false", core: false, desc: "Start maximized" },
  "window.fullscreen":    { section: "Window", type: "bool",   default: "false", core: false, desc: "Start in fullscreen mode" },
  "window.center_window": { section: "Window", type: "bool",   default: "true",  core: true,  desc: "Center window on screen at launch" },
  "window.icon_name":     { section: "Window", type: "string", default: "",      core: false, desc: "Linux XDG icon theme name" },

  // --- WebView ---
  "webview.url":                         { section: "WebView", type: "string", default: "app://localhost/", core: false, desc: "Override startup URL" },
  "webview.devtools":                    { section: "WebView", type: "bool",   default: "false",            core: true,  desc: "Enable WebView inspector / DevTools" },
  "webview.disable_web_security":        { section: "WebView", type: "bool",   default: "false",            core: true,  desc: "Disable CORS / same-origin checks (keep false)" },
  "webview.user_agent":                  { section: "WebView", type: "string", default: "",                 core: false, desc: "Custom User-Agent string" },
  "webview.custom_css":                  { section: "WebView", type: "string", default: "",                 core: false, desc: "CSS injected into every page" },
  "webview.startup_script":              { section: "WebView", type: "string", default: "",                 core: false, desc: "JS executed at document start" },
  "webview.javascript_enabled":          { section: "WebView", type: "bool",   default: "true",             core: false, desc: "Enable JavaScript execution" },
  "webview.auto_load_images":            { section: "WebView", type: "bool",   default: "true",             core: false, desc: "Automatically load images" },
  "webview.javascript_can_open_windows": { section: "WebView", type: "bool",   default: "false",            core: false, desc: "Allow window.open() popups" },
  "webview.enable_local_storage":        { section: "WebView", type: "bool",   default: "true",             core: false, desc: "Enable HTML5 localStorage & IndexedDB" },
  "webview.enable_context_menu":         { section: "WebView", type: "bool",   default: "false",            core: true,  desc: "Enable right-click browser context menu" },

  // --- Permissions (Vyom Scope) ---
  "permissions.fs.documents": { section: "Permissions", type: "scope",  default: "false", core: true,  desc: "Documents folder access: false | readonly | true" },
  "permissions.fs.downloads": { section: "Permissions", type: "scope",  default: "false", core: false, desc: "Downloads folder access: false | readonly | true" },
  "permissions.fs.desktop":   { section: "Permissions", type: "scope",  default: "false", core: false, desc: "Desktop folder access: false | readonly | true" },
  "permissions.fs.pictures":  { section: "Permissions", type: "scope",  default: "false", core: false, desc: "Pictures folder access: false | readonly | true" },
  "permissions.fs.videos":    { section: "Permissions", type: "scope",  default: "false", core: false, desc: "Videos folder access: false | readonly | true" },
  "permissions.fs.music":     { section: "Permissions", type: "scope",  default: "false", core: false, desc: "Music folder access: false | readonly | true" },
  "permissions.fs.temp":      { section: "Permissions", type: "scope",  default: "false", core: false, desc: "Temp folder access: false | readonly | true" },
  "permissions.fs.home":      { section: "Permissions", type: "scope",  default: "false", core: false, desc: "Home folder access (use with caution): false | readonly | true" },
  "permissions.fs.allow":     { section: "Permissions", type: "string", default: "",      core: false, desc: "Comma-separated custom allowed paths (or *)" },
  "permissions.process":      { section: "Permissions", type: "bool",   default: "false", core: true,  desc: "Allow spawning child processes" },
  "permissions.process.allow":{ section: "Permissions", type: "string", default: "",      core: false, desc: "Comma-separated allowed executables (e.g. git, ffmpeg)" },
};

export function validateConfigValue(key, val) 
{
  const meta = CONFIG_SCHEMA[key];
  if (!meta) return { ok: false, error: `Unknown config key: ${key}` };

  if (meta.type === "bool") 
  {
    if (val !== "true" && val !== "false")
      return { ok: false, error: `${key} must be "true" or "false"` };
  } 
  else if (meta.type === "int") 
  {
    if (!/^\d+$/.test(val))
      return { ok: false, error: `${key} must be a non-negative integer` };
  } 
  else if (meta.type === "scope") 
  {
    if (!["false", "true", "readonly", "ro", "rw", "readwrite"].includes(val))
      return { ok: false, error: `${key} must be "false", "readonly", or "true"` };
  } 
  else if (meta.type === "appId") 
  {
    if (!val || val.startsWith(".") || val.includes("..") || !/^[A-Za-z0-9._-]+$/.test(val))
      return { ok: false, error: `${key} must only contain [A-Za-z0-9._-], no ".." or leading "."` };
  }
  
  return { ok: true };
}

export function generateConfTemplate({ appName, appId, full = false }) {
  const lines = ["# ==============================================================================",
                 "# Vyom Runtime Configuration (vyom.conf)",
                 "# =============================================================================="];
  const sections = ["Application", "Window", "WebView", "Permissions"];

  for (const section of sections) {
    const entries = Object.entries(CONFIG_SCHEMA).filter(([, m]) => m.section === section);
    const visible = full ? entries : entries.filter(([, m]) => m.core);
    if (visible.length === 0 && !full) continue;

    lines.push("", `# --- ${section} ---`);
    for (const [key, meta] of entries) {
      if (!full && !meta.core) continue;
      let val = meta.default;
      if (key === "app.name" || key === "window.title") val = appName;
      if (key === "app.id") val = appId;

      if (meta.core) {
        lines.push(`${key} = ${val}`);
      } else {
        lines.push(`# ${key} = ${val}  # ${meta.desc}`);
      }
    }
  }
  lines.push("");
  return lines.join("\n");
}
