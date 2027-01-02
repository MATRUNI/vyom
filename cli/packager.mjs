import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { execFileSync } from "node:child_process";
import { decodePng, resizeRgba, encodePng } from "./png-resize.mjs";
import { packageAndroidApk } from "./apk-zip.mjs";
import { embedExeIcon } from "./pe-icon.mjs";

const PNG_SIG = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);

export function findIcon(root, exts = ["png"]) {
  const list = Array.isArray(exts) ? exts : [exts];
  for (const ext of list) {
    for (const rel of [`icon.${ext}`, path.join("assets", `icon.${ext}`)]) {
      const p = path.join(root, rel);
      if (fs.existsSync(p)) return { path: p, ext };
    }
  }
  return null;
}

export function readPngSize(buf) {
  if (!buf || buf.length < 24 || !buf.subarray(0, 8).equals(PNG_SIG)) return null;
  return { width: buf.readUInt32BE(16), height: buf.readUInt32BE(20) };
}

export function findSizedPngs(root) {
  const map = new Map();
  for (const dirRel of ["icons", path.join("assets", "icons")]) {
    const dir = path.join(root, dirRel);
    if (!fs.existsSync(dir) || !fs.statSync(dir).isDirectory()) continue;
    for (const name of fs.readdirSync(dir)) {
      if (!name.toLowerCase().endsWith(".png")) continue;
      const buf = fs.readFileSync(path.join(dir, name));
      const sz = readPngSize(buf);
      if (sz && sz.width === sz.height && !map.has(sz.width)) {
        map.set(sz.width, buf);
      }
    }
  }
  return map;
}

function cmdExists(bin) {
  try {
    execFileSync(process.platform === "win32" ? "where" : "which", [bin], { stdio: "ignore" });
    return true;
  } catch {
    return false;
  }
}

function convertOrResizeToPng(srcPath, sizePx, tmpDir, outName) 
{
  const outPath = path.join(tmpDir, outName);
  try 
  {
    if (process.platform === "darwin" && cmdExists("sips")) 
    {
      const args = ["-s", "format", "png"];
      if (sizePx) args.push("-z", String(sizePx), String(sizePx));
      args.push(srcPath, "--out", outPath);
      execFileSync("sips", args, { stdio: "ignore" });
      if (fs.existsSync(outPath)) return fs.readFileSync(outPath);
    }

    for (const im of ["magick", "convert"]) 
    {
      if (cmdExists(im)) 
      {
        const args = [srcPath];
        if (sizePx) args.push("-resize", `${sizePx}x${sizePx}`);
        args.push(outPath);
        execFileSync(im, args, { stdio: "ignore" });
        if (fs.existsSync(outPath)) return fs.readFileSync(outPath);
      }
    }

    if (srcPath.toLowerCase().endsWith(".svg") && cmdExists("rsvg-convert")) 
    {
      const args = sizePx ? ["-w", String(sizePx), "-h", String(sizePx), srcPath, "-o", outPath] : [srcPath, "-o", outPath];
      execFileSync("rsvg-convert", args, { stdio: "ignore" });
      if (fs.existsSync(outPath)) return fs.readFileSync(outPath);
    }

    if (cmdExists("ffmpeg")) 
    {
      const args = ["-y", "-i", srcPath];
      if (sizePx) args.push("-vf", `scale=${sizePx}:${sizePx}`);
      args.push(outPath);
      execFileSync("ffmpeg", args, { stdio: "ignore" });
      if (fs.existsSync(outPath)) return fs.readFileSync(outPath);
    }
  } 
  catch 
  {
    // fall back to caller
  }
  return null;
}

export function buildMultiIco(pngBuffers) 
{
  const count = pngBuffers.length;
  const dirSize = 6 + count * 16;
  const header = Buffer.alloc(dirSize);
  header.writeUInt16LE(0, 0);     // reserved
  header.writeUInt16LE(1, 2);     // 1 = ICO
  header.writeUInt16LE(count, 4); // image count

  let offset = dirSize;
  const chunks = [header];
  for (let i = 0; i < count; i++) 
  {
    const png = pngBuffers[i];
    const sz = readPngSize(png);

    if (!sz) throw new Error("Invalid PNG payload for .ico");

    const pos = 6 + i * 16;
    header.writeUInt8(sz.width >= 256 ? 0 : sz.width, pos);
    header.writeUInt8(sz.height >= 256 ? 0 : sz.height, pos + 1);
    header.writeUInt8(0, pos + 2);
    header.writeUInt8(0, pos + 3);
    header.writeUInt16LE(1, pos + 4);
    header.writeUInt16LE(32, pos + 6);
    header.writeUInt32LE(png.length, pos + 8);
    header.writeUInt32LE(offset, pos + 12);
    offset += png.length;
    chunks.push(png);
  }
  return Buffer.concat(chunks);
}

export function pngToIco(pngBuf) 
{
  return buildMultiIco([pngBuf]);
}

export function buildMultiIcns(entries) 
{
  // entries: Array<{ type: string, data: Buffer }>
  let bodyLen = 0;
  const parts = [];
  for (const e of entries) 
  {
    const hdr = Buffer.alloc(8);
    hdr.write(e.type, 0, "ascii");
    hdr.writeUInt32BE(8 + e.data.length, 4);
    parts.push(hdr, e.data);
    bodyLen += 8 + e.data.length;
  }

  const rootHdr = Buffer.alloc(8);
  rootHdr.write("icns", 0, "ascii");
  rootHdr.writeUInt32BE(8 + bodyLen, 4);
  return Buffer.concat([rootHdr, ...parts]);
}

export function pngToIcns(pngBuf) 
{
  const size = readPngSize(pngBuf);
  if (!size) throw new Error("Invalid PNG file for .icns conversion");

  const chunkMap = { 16: "icp4", 32: "icp5", 64: "icp6", 128: "ic07", 256: "ic08", 512: "ic09", 1024: "ic10" };
  let type = chunkMap[size.width];
  if (!type || size.width !== size.height) 
  {
    console.warn(`[vyom] icon.png is ${size.width}x${size.height} (recommended: 512x512 or 1024x1024); wrapping as ic09`);
    type = "ic09";
  }
  return buildMultiIcns([{ type, data: pngBuf }]);
}

function escapeXml(s) 
{
  return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
}

export function buildInfoPlist({ appName, appId, exeName, protocol, version = "0.1.0" }) 
{
  const urlBlock = protocol
    ? `  <key>CFBundleURLTypes</key>
  <array>
    <dict>
      <key>CFBundleURLName</key>
      <string>${escapeXml(appId)}</string>
      <key>CFBundleURLSchemes</key>
      <array>
        <string>${escapeXml(protocol)}</string>
      </array>
    </dict>
  </array>\n`
    : "";

  return `<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key>
  <string>${escapeXml(appName)}</string>
  <key>CFBundleDisplayName</key>
  <string>${escapeXml(appName)}</string>
  <key>CFBundleIdentifier</key>
  <string>${escapeXml(appId)}</string>
  <key>CFBundleExecutable</key>
  <string>${escapeXml(exeName)}</string>
  <key>CFBundleIconFile</key>
  <string>AppIcon</string>
  <key>CFBundlePackageType</key>
  <string>APPL</string>
  <key>CFBundleShortVersionString</key>
  <string>${escapeXml(version)}</string>
  <key>CFBundleVersion</key>
  <string>${escapeXml(version)}</string>
  <key>LSMinimumSystemVersion</key>
  <string>12.0</string>
  <key>NSHighResolutionCapable</key>
  <true/>
${urlBlock}</dict>
</plist>
`;
}

function resolveBasePng(root, tmpDir) 
{
  const png = findIcon(root, "png");
  if (png) return { path: png.path, buf: fs.readFileSync(png.path) };

  const anyIcon = findIcon(root, ["svg", "webp", "jpg", "jpeg"]);
  if (!anyIcon) return null;

  const converted = convertOrResizeToPng(anyIcon.path, 512, tmpDir, "base-512.png");
  if (converted) 
  {
    const out = path.join(tmpDir, "base-512.png");
    return { path: out, buf: converted };
  }
  console.warn(`[vyom] Found ${path.basename(anyIcon.path)}, but no converter (magick/rsvg-convert/sips/ffmpeg) was found; provide icon.png for best results.`);
  return null;
}

function tryDecodePng(buf) {
  if (!buf) return null;
  try {
    return decodePng(buf);
  } catch (err) {
    console.warn(`[vyom] Pure-JS PNG decode fallback: ${err.message}`);
    return null;
  }
}

function tryResizeDecoded(decoded, rawBuf, px) {
  if (!decoded) return null;
  if (decoded.width === px && decoded.height === px) return rawBuf;
  const resized = resizeRgba(decoded, px, px, { fit: "contain" });
  return encodePng(px, px, resized);
}

export function parsePluginNames(cfg) 
{
  const raw = cfg?.["app.plugins"];
  if (!raw || typeof raw !== "string") return [];
  const names = [];
  for (const part of raw.split(",")) 
  {
    const name = part.trim();
    if (!name) continue;
    if (name.includes("..") || !/^[A-Za-z0-9_.-]+$/.test(name)) 
    {
      throw new Error(`Invalid plugin name '${name}' in app.plugins`);
    }
    names.push(name);
  }
  return names;
}

function copyDesktopPlugins(root, destPluginsDir, pluginNames, ext) 
{
  if (pluginNames.length === 0) return;
  fs.mkdirSync(destPluginsDir, { recursive: true });
  for (const name of pluginNames) 
  {
    const fileName = `${name}${ext}`;
    const srcPath = path.join(root, "plugins", fileName);
    if (!fs.existsSync(srcPath)) 
    {
      throw new Error(`Plugin '${name}' enabled in app.plugins but not found at ${srcPath}`);
    }
    const dstPath = path.join(destPluginsDir, fileName);
    if (path.resolve(srcPath) !== path.resolve(dstPath)) 
    {
      fs.copyFileSync(srcPath, dstPath);
    }
  }
}

function loadAndroidPlugins(root, pluginNames, templateApkPath) 
{
  if (pluginNames.length === 0) return [];
  // Detect ABIs present in the template APK if needed; fall back to arm64-v8a
  let abis = ["arm64-v8a"];
  try {
    const buf = fs.readFileSync(templateApkPath);
    const matches = [...buf.toString("latin1").matchAll(/lib\/([a-zA-Z0-9_-]+)\/[^/]+\.so/g)].map((m) => m[1]);
    if (matches.length > 0) abis = [...new Set(matches)];
  } catch {
    // Use default ABI list
  }
  const out = [];
  for (const name of pluginNames) 
  {
    const fileName = `libvyom_${name}.so`;
    for (const abi of abis) 
    {
      const abiPath = path.join(root, "plugins", "android", abi, fileName);
      const flatPath = path.join(root, "plugins", fileName);
      const srcPath = fs.existsSync(abiPath) ? abiPath : (fs.existsSync(flatPath) ? flatPath : null);
      if (!srcPath) {
        throw new Error(`Android plugin '${name}' enabled in app.plugins but not found at ${abiPath} or ${flatPath}`);
      }
      out.push({ name, abi, data: fs.readFileSync(srcPath) });
    }
  }
  return out;
}

export function packageTarget({ target, root, binPath, outDir, baseName, distSrc, distDir, cfg, confBuf, packedBinBuf, version = "0.1.0", noSign = false, keyPath = null, certPath = null }) 
{
  const appName = cfg["app.name"] || baseName;
  const appId = cfg["app.id"] || "com.vyom.app";
  const protocol = cfg["app.protocol"] || "";
  const pluginNames = parsePluginNames(cfg);

  const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), "vyom-pkg-"));
  try 
  {
    const sizedPngs = findSizedPngs(root);
    let basePng = resolveBasePng(root, tmpDir);
    if (!basePng && sizedPngs.size > 0) 
    {
      const largestPx = Math.max(...sizedPngs.keys());
      const largestBuf = sizedPngs.get(largestPx);
      const tmpBase = path.join(tmpDir, "base.png");
      fs.writeFileSync(tmpBase, largestBuf);
      basePng = { path: tmpBase, buf: largestBuf };
    }
    const decodedBase = tryDecodePng(basePng?.buf);

    if (target.key === "android") 
    {
      const androidIcon = sizedPngs.get(512) || sizedPngs.get(192)
        || tryResizeDecoded(decodedBase, basePng?.buf, 512)
        || basePng?.buf || null;
      const androidPlugins = loadAndroidPlugins(root, pluginNames, binPath);
      const { outputPath } = packageAndroidApk({
        templateApkPath: binPath,
        outDir,
        baseName,
        distSrc,
        confBuf,
        iconPngBuf: androidIcon,
        appId,
        appName,
        protocol,
        plugins: androidPlugins,
        sign: !noSign,
        keyPath,
        certPath,
      });
      return { outputPath, binSize: fs.statSync(outputPath).size };
    }

    if (target.key === "macos") 
    {
      const safeTitle = appName.replace(/[^A-Za-z0-9._ -]+/g, "").trim() || baseName;
      const appDir = path.join(outDir, `${safeTitle}.app`);
      const macosDir = path.join(appDir, "Contents", "MacOS");
      const resDir = path.join(appDir, "Contents", "Resources");
      fs.mkdirSync(macosDir, { recursive: true });
      fs.mkdirSync(resDir, { recursive: true });

      const exeOut = path.join(macosDir, baseName);
      fs.writeFileSync(exeOut, packedBinBuf);
      fs.chmodSync(exeOut, 0o755);
      fs.cpSync(distSrc, path.join(macosDir, distDir), { recursive: true });
      copyDesktopPlugins(root, path.join(macosDir, "plugins"), pluginNames, ".dylib");

      const customIcns = findIcon(root, "icns");
      if (customIcns) 
      {
        fs.copyFileSync(customIcns.path, path.join(resDir, "AppIcon.icns"));
      } 
      else if (basePng || sizedPngs.size > 0) 
      {
        const specs = [
          { px: 16, type: "icp4" }, { px: 32, type: "icp5" }, { px: 64, type: "icp6" },
          { px: 128, type: "ic07" }, { px: 256, type: "ic08" },
          { px: 512, type: "ic09" }, { px: 1024, type: "ic10" },
        ];
        const multi = [];
        for (const s of specs) 
        {
          const data = sizedPngs.get(s.px)
            || tryResizeDecoded(decodedBase, basePng?.buf, s.px)
            || (basePng ? convertOrResizeToPng(basePng.path, s.px, tmpDir, `ic-${s.px}.png`) : null);
          if (data) multi.push({ type: s.type, data });
        }
        const icnsBuf = multi.length > 0 ? buildMultiIcns(multi) : pngToIcns(basePng.buf);
        fs.writeFileSync(path.join(resDir, "AppIcon.icns"), icnsBuf);
      }

      fs.writeFileSync(
        path.join(appDir, "Contents", "Info.plist"),
        buildInfoPlist({ appName, appId, exeName: baseName, protocol, version })
      );
      return { outputPath: appDir, binSize: fs.statSync(exeOut).size };
    }

    fs.mkdirSync(outDir, { recursive: true });
    const output = path.join(outDir, baseName + target.ext);
    let finalBinBuf = packedBinBuf;

    if (target.key === "windows") 
    {
      let icoBuf = null;
      const customIco = findIcon(root, "ico");
      if (customIco) 
      {
        icoBuf = fs.readFileSync(customIco.path);
      } 
      else if (basePng || sizedPngs.size > 0) 
      {
        const icoPngs = [];
        for (const px of [16, 32, 48, 256]) 
        {
          const data = sizedPngs.get(px)
            || tryResizeDecoded(decodedBase, basePng?.buf, px)
            || (basePng ? convertOrResizeToPng(basePng.path, px, tmpDir, `ico-${px}.png`) : null);
          if (data) icoPngs.push(data);
        }
        icoBuf = icoPngs.length > 0 ? buildMultiIco(icoPngs) : pngToIco(basePng.buf);
      }
      if (icoBuf) 
      {
        fs.writeFileSync(path.join(outDir, `${baseName}.ico`), icoBuf);
        const patchedExe = embedExeIcon(fs.readFileSync(binPath), icoBuf);
        const footer = Buffer.alloc(8);
        footer.writeUInt32LE(confBuf.length, 0);
        footer.write("VYOM", 4, "ascii");
        finalBinBuf = Buffer.concat([patchedExe, confBuf, footer]);
      }
    } 

    fs.writeFileSync(output, finalBinBuf);
    fs.chmodSync(output, 0o755);
    fs.cpSync(distSrc, path.join(outDir, distDir), { recursive: true });
    copyDesktopPlugins(
      root,
      path.join(outDir, "plugins"),
      pluginNames,
      target.key === "windows" ? ".dll" : ".so"
    );

    if (target.key === "linux") 
    {
      const svgIcon = findIcon(root, "svg");
      if (basePng) fs.writeFileSync(path.join(outDir, "icon.png"), basePng.buf);
      if (svgIcon) fs.copyFileSync(svgIcon.path, path.join(outDir, "icon.svg"));

      const linuxSizes = new Set([...sizedPngs.keys(), 48, 128, 256, 512]);
      for (const px of linuxSizes) 
      {
        const data = sizedPngs.get(px)
          || tryResizeDecoded(decodedBase, basePng?.buf, px)
          || (basePng ? convertOrResizeToPng(basePng.path, px, tmpDir, `lin-${px}.png`) : null);
        if (!data) continue;
        const hicolor = path.join(outDir, "icons", "hicolor", `${px}x${px}`, "apps");
        fs.mkdirSync(hicolor, { recursive: true });
        fs.writeFileSync(path.join(hicolor, `${appId}.png`), data);
      }

      const mime = protocol ? `MimeType=x-scheme-handler/${protocol};\n` : "";
      const desktop = `[Desktop Entry]
                      Type=Application
                      Name=${appName}
                      Exec=${baseName} %u
                      Icon=${appId}
                      Terminal=false
                      StartupWMClass=${appId}
                      Categories=Utility;
                      ${mime}`;
      fs.writeFileSync(path.join(outDir, `${appId}.desktop`), desktop);
    }

    return { outputPath: output, binSize: fs.statSync(output).size };
  } 
  finally 
  {
    fs.rmSync(tmpDir, { recursive: true, force: true });
  }
}
