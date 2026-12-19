#!/usr/bin/env node
import fs from "node:fs";
import path from "node:path";
import http from "node:http";
import https from "node:https";
import { fileURLToPath } from "node:url";
import { spawn, execSync } from "node:child_process";
import { downloadAsset } from "./download.mjs";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const cmd = process.argv[2]; // "init" | "dev" | "build"
const flags = new Set(process.argv.slice(3));
const root = process.cwd();
const confPath = path.join(root, "vyom.conf");
const pkgPath = path.join(root, "package.json");

const TARGETS = [
  { key: "linux", asset: "vyom-linux-x64", ext: "", platform: "linux", arch: "x64" },
  { key: "windows", asset: "vyom-win32-x64.exe", ext: ".exe", platform: "win32", arch: "x64" },
  { key: "macos", asset: "vyom-darwin-arm64", ext: "", platform: "darwin", arch: "arm64" },
];

async function resolveTargetBin(target) {
  const localBuild = path.join(root, "build", target.platform === "win32" ? "app.exe" : "app");
  if (target.platform === process.platform && target.arch === process.arch && fs.existsSync(localBuild)) {
    return localBuild;
  }
  const pkgBin = path.join(__dirname, "bin", target.asset);
  if (fs.existsSync(pkgBin)) return pkgBin;

  if (await downloadAsset(target.asset, pkgBin)) return pkgBin;
  return null;
}

function readPkg() {
  if (!fs.existsSync(pkgPath)) return {};
  try {
    return JSON.parse(fs.readFileSync(pkgPath, "utf8"));
  } catch {
    return {};
  }
}

function parseConf(file) {
  const cfg = {};
  if (!fs.existsSync(file)) return cfg;
  for (const raw of fs.readFileSync(file, "utf8").split(/\r?\n/)) {
    const line = raw.split("#")[0].trim();
    const eq = line.indexOf("=");
    if (eq > 0) cfg[line.slice(0, eq).trim()] = line.slice(eq + 1).trim();
  }
  return cfg;
}

function getDirSize(dir) {
  let total = 0;
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const full = path.join(dir, entry.name);
    total += entry.isDirectory() ? getDirSize(full) : fs.statSync(full).size;
  }
  return total;
}

function fmtBytes(bytes) {
  if (bytes >= 1024 * 1024 * 1024) return `${(bytes / (1024 * 1024 * 1024)).toFixed(2)} GB`;
  if (bytes >= 1024 * 1024) return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
  if (bytes >= 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${bytes} B`;
}

if (cmd === "init") {
  const pkg = readPkg();
  const appName = pkg.name || path.basename(root) || "VyomApp";

  if (!fs.existsSync(confPath)) {
    const starter = `# Vyom Runtime Configuration
app.name = ${appName}
app.id = com.vyom.${appName.toLowerCase().replace(/[^a-z0-9]/g, "") || "app"}
app.dist_dir = ./dist

window.title = ${appName}
window.width = 1200
window.height = 800
window.min_width = 600
window.min_height = 400
window.resizable = true
window.decorations = true
window.center_window = true

webview.devtools = false
webview.disable_web_security = true
`;
    fs.writeFileSync(confPath, starter);
    console.log(`Created ${confPath}`);
  } else {
    console.log("vyom.conf already exists.");
  }

  if (fs.existsSync(pkgPath)) {
    pkg.scripts = pkg.scripts || {};
    pkg.scripts["vyom:dev"] = pkg.scripts["vyom:dev"] || "vyom dev";
    pkg.scripts["vyom:build"] = pkg.scripts["vyom:build"] || "vyom build";
    pkg.vyom = pkg.vyom || {
      devCmd: "npm run dev -- --port 5173 --strictPort",
      devUrl: "http://localhost:5173",
      buildCmd: "npm run build",
      buildDir: "./dist",
    };
    fs.writeFileSync(pkgPath, JSON.stringify(pkg, null, 2) + "\n");
    console.log(`Updated ${pkgPath} with vyom scripts & config`);
  }
} else if (cmd === "dev") {
  const hostTarget = TARGETS.find((t) => t.platform === process.platform && t.arch === process.arch)
    || { platform: process.platform, arch: process.arch, asset: `vyom-${process.platform}-${process.arch}${process.platform === "win32" ? ".exe" : ""}` };
  const binPath = await resolveTargetBin(hostTarget);
  if (!binPath) process.exit(1);

  const vyomPkg = readPkg().vyom || {};
  const devCmd = vyomPkg.devCmd || "npm run dev -- --port 5173 --strictPort";
  const devUrl = vyomPkg.devUrl || "http://localhost:5173";
  const client = devUrl.startsWith("https") ? https : http;

  const isWin = process.platform === "win32";
  const devProc = spawn(devCmd, {
    stdio: ["ignore", "inherit", "inherit"],
    shell: true,
    detached: !isWin,
  });
  let launched = false;

  function killDevServer() {
    try {
      if (isWin) {
        execSync(`taskkill /pid ${devProc.pid} /T /F`, { stdio: "ignore" });
      } else {
        process.kill(-devProc.pid, "SIGTERM");
      }
    } catch {}
  }

  process.on("SIGINT", () => { killDevServer(); process.exit(0); });
  process.on("SIGTERM", () => { killDevServer(); process.exit(0); });

  function poll() {
    client.get(devUrl, (res) => {
      res.resume();
      if (launched) return;
      launched = true;
      const child = spawn(binPath, ["--url", devUrl], { stdio: "inherit" });
      child.on("exit", () => {
        killDevServer();
        process.exit(0);
      });
    }).on("error", () => {
      setTimeout(poll, 150);
    });
  }

  poll();
} else if (cmd === "build") {
  const pkg = readPkg();
  const vyomPkg = pkg.vyom || {};
  const cfg = parseConf(confPath);

  if (vyomPkg.buildCmd) execSync(vyomPkg.buildCmd, { stdio: "inherit" });

  const buildDir = vyomPkg.buildDir || cfg["app.dist_dir"] || "./dist";
  const distDir = cfg["app.dist_dir"] || "./dist";
  const distSrc = path.resolve(root, buildDir);
  if (!fs.existsSync(distSrc)) {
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
  const targets = buildAll
    ? TARGETS
    : [TARGETS.find((t) => t.platform === process.platform && t.arch === process.arch)
        || { key: process.platform, asset: `vyom-${process.platform}-${process.arch}`, ext: process.platform === "win32" ? ".exe" : "", platform: process.platform, arch: process.arch }];

  for (const target of targets) {
    const binPath = await resolveTargetBin(target);
    if (!binPath) {
      if (buildAll) {
        console.warn(`[vyom] Skipping ${target.key} (binary unavailable)`);
        continue;
      }
      process.exit(1);
    }

    const outDir = buildAll ? path.join(root, "out", target.key) : path.join(root, "out");
    const output = path.join(outDir, baseName + target.ext);
    fs.mkdirSync(outDir, { recursive: true });

    const binBuf = fs.readFileSync(binPath);
    fs.writeFileSync(output, Buffer.concat([binBuf, confBuf, footer]));
    fs.chmodSync(output, 0o755);
    fs.cpSync(distSrc, path.join(outDir, distDir), { recursive: true });

    const binSize = fs.statSync(output).size;
    console.log(
      `Packed [${target.key}] ${output} (${fmtBytes(binSize)} binary + ${fmtBytes(assetsSize)} assets = ${fmtBytes(binSize + assetsSize)} total)`
    );
  }
} else {
  console.log("Usage: vyom <init|dev|build [--all]>");
  process.exit(1);
}
