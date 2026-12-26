#!/usr/bin/env node
import fs from "node:fs";
import path from "node:path";
import http from "node:http";
import https from "node:https";
import os from "node:os";
import { fileURLToPath } from "node:url";
import { spawn, execSync } from "node:child_process";
import { downloadAndVerify } from "./download.mjs";
import { CONFIG_SCHEMA, validateConfigValue, generateConfTemplate } from "./config-schema.mjs";
import { packageTarget } from "./packager.mjs";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const argv = process.argv.slice(2);
const cmd = argv[0]; // "init" | "dev" | "build" | "config" | "doctor" | "info"
const flags = new Set(argv.slice(1));
const root = process.cwd();
const confPath = path.join(root, "vyom.conf");
const pkgPath = path.join(root, "package.json");

function getFlagValue(name) 
{
  const idx = argv.indexOf(name);
  return idx !== -1 && idx + 1 < argv.length ? argv[idx + 1] : null;
}

function setConfValue(file, key, val) 
{
  const lines = fs.existsSync(file) ? fs.readFileSync(file, "utf8").split(/\r?\n/) : [];
  const re = new RegExp(`^\\s*#?\\s*${key.replace(/\./g, "\\.")}\\s*=`);
  let updated = false;
  const next = lines.map((line) => {
    if (!updated && re.test(line)) 
    {
      updated = true;
      return `${key} = ${val}`;
    }
    return line;
  });
  if (!updated) next.push(`${key} = ${val}`);
  fs.writeFileSync(file, next.join("\n").replace(/\n+$/, "\n"));
}

const TARGETS = [
  { key: "linux", asset: "vyom-linux-x64", ext: "", platform: "linux", arch: "x64" },
  { key: "windows", asset: "vyom-win32-x64.exe", ext: ".exe", platform: "win32", arch: "x64" },
  { key: "macos", asset: "vyom-darwin-arm64", ext: "", platform: "darwin", arch: "arm64" },
  { key: "android", asset: "vyom-android.apk", ext: ".apk", platform: "android", arch: "universal" },
];

async function resolveTargetBin(target) 
{
  if (target.key === "android") {
    const localApk = path.join(root, "src", "platform", "android", "app", "build", "outputs", "apk", "release", "app-release.apk");
    if (fs.existsSync(localApk)) return localApk;
  }
  const localBuild = path.join(root, "build", target.platform === "win32" ? "app.exe" : "app");
  if (target.platform === process.platform && target.arch === process.arch && fs.existsSync(localBuild)) 
  {
    return localBuild;
  }
  const pkgBin = path.join(__dirname, "bin", target.asset);
  if (fs.existsSync(pkgBin)) return pkgBin;

  if (await downloadAndVerify(target.asset, pkgBin)) return pkgBin;
  return null;
}

function readPkg() 
{
  if (!fs.existsSync(pkgPath)) return {};
  try 
  {
    return JSON.parse(fs.readFileSync(pkgPath, "utf8"));
  } 
  catch 
  {
    return {};
  }
}

function parseConf(file) 
{
  const cfg = {};
  if (!fs.existsSync(file)) return cfg;
  for (const raw of fs.readFileSync(file, "utf8").split(/\r?\n/)) 
  {
    const line = raw.split("#")[0].trim();
    const eq = line.indexOf("=");
    if (eq > 0) cfg[line.slice(0, eq).trim()] = line.slice(eq + 1).trim();
  }
  return cfg;
}

function getDirSize(dir) 
{
  let total = 0;
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) 
  {
    const full = path.join(dir, entry.name);
    total += entry.isDirectory() ? getDirSize(full) : fs.statSync(full).size;
  }
  return total;
}

function fmtBytes(bytes) 
{
  if (bytes >= 1024 * 1024 * 1024) return `${(bytes / (1024 * 1024 * 1024)).toFixed(2)} GB`;
  if (bytes >= 1024 * 1024) return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
  if (bytes >= 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${bytes} B`;
}

if (cmd === "init") 
  {
  const pkg = readPkg();
  const appName = pkg.name || path.basename(root) || "VyomApp";
  const appId = `com.vyom.${appName.toLowerCase().replace(/[^a-z0-9]/g, "") || "app"}`;
  const full = flags.has("--full");
  const force = flags.has("--force");

  if (!fs.existsSync(confPath) || force) 
  {
    fs.writeFileSync(confPath, generateConfTemplate({ appName, appId, full }));
    console.log(`${force ? "Regenerated" : "Created"} ${confPath}${full ? " (all 40 options)" : ""}`);
  } 
  else 
  {
    console.log("vyom.conf already exists (use --full --force to regenerate with all 40 options).");
  }

  const dtsSrc = path.join(__dirname, "vyom.d.ts");
  if (fs.existsSync(dtsSrc)) 
    {
    const dtsDst = fs.existsSync(path.join(root, "src"))
      ? path.join(root, "src", "vyom.d.ts")
      : path.join(root, "vyom.d.ts");

    fs.copyFileSync(dtsSrc, dtsDst);
    console.log(`Added TypeScript definitions at ${path.relative(root, dtsDst)}`);
  }

  if (fs.existsSync(pkgPath)) 
  {
    pkg.scripts = pkg.scripts || {};
    pkg.scripts["vyom:dev"] = pkg.scripts["vyom:dev"] || "vyom dev";
    pkg.scripts["vyom:build"] = pkg.scripts["vyom:build"] || "vyom build";
    pkg.scripts["vyom:doctor"] = pkg.scripts["vyom:doctor"] || "vyom doctor";
    pkg.vyom = pkg.vyom || {
      devCmd: "npm run dev -- --port 5173 --strictPort",
      devUrl: "http://localhost:5173",
      buildCmd: "npm run build",
      buildDir: "./dist",
    };
    fs.writeFileSync(pkgPath, JSON.stringify(pkg, null, 2) + "\n");
    console.log(`Updated ${pkgPath} with vyom scripts & config`);
  }
} 
else if (cmd === "config") 
{
  const sub = argv[1] || "list";
  const cfg = parseConf(confPath);

  if (sub === "list") 
  {
    const showAll = flags.has("--all");
    for (const [key, meta] of Object.entries(CONFIG_SCHEMA)) 
    {
      if (showAll || key in cfg) 
      {
        const val = key in cfg ? cfg[key] : `${meta.default} (default)`;
        console.log(`${key} = ${val}`);
      }
    }
  } 
  else if (sub === "get") 
  {
    const key = argv[2];
    if (!key || !CONFIG_SCHEMA[key]) 
    {
      console.error(`Unknown config key: ${key || "(missing)"}`);
      process.exit(1);
    }
    console.log(key in cfg ? cfg[key] : CONFIG_SCHEMA[key].default);
  } 
  else if (sub === "set") 
  {
    const key = argv[2];
    const val = argv.slice(3).join(" ");
    if (!key || argv.length < 4) 
    {
      console.error("Usage: vyom config set <key> <value>");
      process.exit(1);
    }
    const check = validateConfigValue(key, val);
    if (!check.ok) 
    {
      console.error(check.error);
      process.exit(1);
    }
    setConfValue(confPath, key, val);
    console.log(`Set ${key} = ${val}`);
  } 
  else 
  {
    console.error("Usage: vyom config <list [--all] | get <key> | set <key> <value>>");
    process.exit(1);
  }
} 
else if (cmd === "info") 
{
  const cfg = parseConf(confPath);
  const appId = cfg["app.id"] || "com.vyom.app";
  const home = os.homedir();
  const dataRoot =
    process.platform === "win32"
      ? path.join(process.env.LOCALAPPDATA || path.join(home, "AppData", "Local"), appId)
      : process.platform === "darwin"
        ? path.join(home, "Library", "Application Support", appId)
        : path.join(process.env.XDG_DATA_HOME || path.join(home, ".local", "share"), appId);

  console.log(`Vyom Runtime Info`);
  console.log(`  Platform:        ${process.platform}-${process.arch}`);
  console.log(`  Node.js:         ${process.version}`);
  console.log(`  app.name:        ${cfg["app.name"] || "Vyom"}`);
  console.log(`  app.id:          ${appId}`);
  console.log(`  app.protocol:    ${cfg["app.protocol"] || "(none)"}`);
  console.log(`  single_instance: ${cfg["app.single_instance"] || "false"}`);
  console.log(`  Vault file:      ${path.join(dataRoot, "vault.vyom")}`);
  console.log(`  WebView data:    ${path.join(dataRoot, "webview")}`);
} 
else if (cmd === "doctor") 
{
  let issues = 0;
  const ok = (msg) => console.log(`  [OK]   ${msg}`);
  const warn = (msg) => console.log(`  [WARN] ${msg}`);
  const fail = (msg) => { console.log(`  [FAIL] ${msg}`); issues++; };

  console.log("Vyom Doctor");
  const major = Number(process.version.slice(1).split(".")[0]);
  major >= 18 ? ok(`Node.js ${process.version}`) : fail(`Node.js ${process.version} (< 18)`);

  if (fs.existsSync(confPath)) 
  {
    ok("vyom.conf found");
    const cfg = parseConf(confPath);
    for (const [k, v] of Object.entries(cfg)) 
    {
      const res = validateConfigValue(k, v);
      if (!res.ok) fail(`vyom.conf: ${res.error}`);
    }
  } 
  else 
  {
    warn("vyom.conf not found (run `vyom init`)");
  }

  const pkg = readPkg();
  const buildDir = (pkg.vyom && pkg.vyom.buildDir) || parseConf(confPath)["app.dist_dir"] || "./dist";
  fs.existsSync(path.resolve(root, buildDir))
    ? ok(`Frontend dist found (${buildDir})`)
    : warn(`Frontend dist not found (${buildDir}) — run build first`);

  fs.existsSync(path.join(root, "icon.png")) || fs.existsSync(path.join(root, "assets", "icon.png"))
    ? ok("App icon found (icon.png)")
    : warn("No icon.png found (using default icon)");

  const hostTarget = TARGETS.find((t) => t.platform === process.platform && t.arch === process.arch);
  const localBin = path.join(root, "build", process.platform === "win32" ? "app.exe" : "app");
  if (fs.existsSync(localBin)) ok(`Local binary ready (${path.relative(root, localBin)})`);
  else if (hostTarget && fs.existsSync(path.join(__dirname, "bin", hostTarget.asset))) ok(`Cached binary ready (${hostTarget.asset})`);
  else warn("No local or cached binary yet (will download on dev/build)");

  if (process.platform === "linux") 
  {
    for (const lib of ["webkitgtk-6.0", "gtk4", "libsecret-1"]) 
    {
      try 
      {
        execSync(`pkg-config --exists ${lib}`, { stdio: "ignore" });
        ok(`Linux dep: ${lib}`);
      } 
      catch 
      {
        warn(`Linux dep missing from pkg-config: ${lib}`);
      }
    }
  }
  if (issues > 0) process.exit(1);
} 
else if (cmd === "dev") 
{
  const hostTarget = TARGETS.find((t) => t.platform === process.platform && t.arch === process.arch)
    || { platform: process.platform, arch: process.arch, asset: `vyom-${process.platform}-${process.arch}${process.platform === "win32" ? ".exe" : ""}` };
  const binPath = await resolveTargetBin(hostTarget);

  if (!binPath) process.exit(1);

  const vyomPkg = readPkg().vyom || {};
  const devCmd = vyomPkg.devCmd || "npm run dev -- --port 5173 --strictPort";
  const devUrl = getFlagValue("--url") || vyomPkg.devUrl || "http://localhost:5173";
  const noDevtools = flags.has("--no-devtools");
  const client = devUrl.startsWith("https") ? https : http;

  const isWin = process.platform === "win32";
  const devProc = spawn(devCmd, {
    stdio: ["ignore", "inherit", "inherit"],
    shell: true,
    detached: !isWin,
  });
  let launched = false;

  function killDevServer() 
  {
    try 
    {
      if (isWin) 
      {
        execSync(`taskkill /pid ${devProc.pid} /T /F`, { stdio: "ignore" });
      } 
      else
      {
        process.kill(-devProc.pid, "SIGTERM");
      }
    } 
    catch {}
  }

  process.on("SIGINT", () => { killDevServer(); process.exit(0); });
  process.on("SIGTERM", () => { killDevServer(); process.exit(0); });

  function poll() 
  {
    client.get(devUrl, (res) => {
      res.resume();
      if (launched) return;
      launched = true;
      const launchArgs = ["--url", devUrl];
      if (!noDevtools) launchArgs.push("--devtools");
      const child = spawn(binPath, launchArgs, { stdio: "inherit" });
      child.on("exit", () => {
        killDevServer();
        process.exit(0);
      });
    }).on("error", () => {
      setTimeout(poll, 150);
    });
  }

  poll();
} 
else if (cmd === "build") 
{
  const pkg = readPkg();
  const vyomPkg = pkg.vyom || {};
  const cfg = parseConf(confPath);

  const buildCmd = vyomPkg.buildCmd || (pkg.scripts && pkg.scripts.build ? "npm run build" : null);
  if (buildCmd && !flags.has("--skip-build")) execSync(buildCmd, { stdio: "inherit" });

  const buildDir = vyomPkg.buildDir || cfg["app.dist_dir"] || "./dist";
  const distDir = cfg["app.dist_dir"] || "./dist";
  const distSrc = path.resolve(root, buildDir);
  if (!fs.existsSync(distSrc)) 
  {
    console.error(`Frontend build folder not found: ${distSrc}`);
    process.exit(1);
  }

  const baseName = (cfg["app.name"] || pkg.name || "vyom").toLowerCase().replace(/[^a-z0-9._-]+/g, "-");
  const confBuf = fs.existsSync(confPath) ? fs.readFileSync(confPath) : Buffer.alloc(0);
  const footer = Buffer.alloc(8);
  footer.writeUInt32LE(confBuf.length, 0);
  footer.write("VYOM", 4, "ascii");

  const assetsSize = getDirSize(distSrc);
  const buildAll = flags.has("--all");
  const targetAliases = {
    linux: "linux",
    windows: "windows", win: "windows", win32: "windows",
    macos: "macos", mac: "macos", darwin: "macos",
    android: "android", apk: "android",
  };
  const rawTarget = getFlagValue("--target");
  const targetFlag = rawTarget ? targetAliases[rawTarget.toLowerCase()] : null;
  if (rawTarget && !targetFlag) 
  {
    console.error(`Unknown target: ${rawTarget} (expected: linux, windows, macos, android)`);
    process.exit(1);
  }
  const outFlag = getFlagValue("--out");
  const noSign = flags.has("--no-sign");
  const rawKey = getFlagValue("--key") || process.env.VYOM_ANDROID_KEY || null;
  const rawCert = getFlagValue("--cert") || process.env.VYOM_ANDROID_CERT || null;
  const keyPath = rawKey ? path.resolve(root, rawKey) : null;
  const certPath = rawCert ? path.resolve(root, rawCert) : null;
  const targets = buildAll
    ? TARGETS
    : targetFlag
      ? TARGETS.filter((t) => t.key === targetFlag)
      : [TARGETS.find((t) => t.platform === process.platform && t.arch === process.arch)
          || { key: process.platform, asset: `vyom-${process.platform}-${process.arch}`, ext: process.platform === "win32" ? ".exe" : "", platform: process.platform, arch: process.arch }];

  for (const target of targets) 
  {
    const binPath = await resolveTargetBin(target);
    if (!binPath) 
    {
      if (buildAll) 
      {
        console.warn(`[vyom] Skipping ${target.key} (binary unavailable)`);
        continue;
      }
      process.exit(1);
    }

    const baseOut = outFlag ? path.resolve(root, outFlag) : path.join(root, "out");
    const outDir = buildAll ? path.join(baseOut, target.key) : baseOut;
    const packedBinBuf = target.key === "android" ? null : Buffer.concat([fs.readFileSync(binPath), confBuf, footer]);
    const { outputPath, binSize } = packageTarget({
      target, root, binPath, outDir, baseName, distSrc, distDir, cfg, confBuf, packedBinBuf, version: pkg.version || "0.1.0", noSign, keyPath, certPath,
    });

    console.log(
      `Packed [${target.key}] ${outputPath} (${fmtBytes(binSize)} binary + ${fmtBytes(assetsSize)} assets = ${fmtBytes(binSize + assetsSize)} total)`
    );
  }
} 
else if (cmd === "upgrade" || cmd === "update") 
{
  const targetAliases = {
    linux: "linux",
    windows: "windows", win: "windows", win32: "windows",
    macos: "macos", mac: "macos", darwin: "macos",
    android: "android", apk: "android",
  };
  const upgradeAll = flags.has("--all");
  const rawTarget = getFlagValue("--target");
  const targetFlag = rawTarget ? targetAliases[rawTarget.toLowerCase()] : null;
  if (rawTarget && !targetFlag) 
  {
    console.error(`Unknown target: ${rawTarget} (expected: linux, windows, macos, android)`);
    process.exit(1);
  }

  let selected;
  if (upgradeAll) 
  {
    selected = TARGETS;
  } 
  else if (targetFlag) 
  {
    selected = TARGETS.filter((t) => t.key === targetFlag);
  } 
  else 
  {
    selected = TARGETS.filter((t) => {
      const isHost = t.platform === process.platform && t.arch === process.arch;
      const isCached = fs.existsSync(path.join(__dirname, "bin", t.asset));
      return isHost || isCached;
    });
    if (selected.length === 0) selected = TARGETS.slice(0, 1);
  }

  let failed = 0;
  for (const t of selected) 
  {
    const dest = path.join(__dirname, "bin", t.asset);
    const tmpDest = `${dest}.tmp`;
    console.log(`[vyom] Upgrading ${t.key} (${t.asset})...`);
    const ok = await downloadAndVerify(t.asset, tmpDest);
    if (ok) 
    {
      fs.renameSync(tmpDest, dest);
      fs.chmodSync(dest, 0o755);
    } 
    else 
    {
      if (fs.existsSync(tmpDest)) fs.rmSync(tmpDest, { force: true });
      failed++;
    }
  }
  if (failed > 0) process.exit(1);
  console.log("[vyom] All requested runtime binaries are up to date.");
}
else 
{
  console.log(`Vyom CLI

Usage:
  vyom init [--full] [--force]         Create vyom.conf (--full = all 40 options) + vyom.d.ts
  vyom dev [--url <url>] [--no-devtools]
  vyom build [--all] [--target <linux|windows|macos|android>] [--out <dir>] [--no-sign] [--key <pem> --cert <pem|der>]
  vyom upgrade [--all] [--target <os>] Download & verify latest runtime binaries
  vyom config <list [--all] | get <key> | set <key> <value>>
  vyom doctor                          Check environment, vyom.conf, icon, and binaries
  vyom info                            Show runtime, app.id, and storage paths`);
  process.exit(cmd === "help" || flags.has("--help") || flags.has("-h") ? 0 : 1);
}
