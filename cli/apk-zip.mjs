import fs from "node:fs";
import path from "node:path";
import zlib from "node:zlib";
import { signApkV2, loadSigningIdentity } from "./apk-sign.mjs";

const EOCD_SIG = 0x06054b50;
const CD_SIG = 0x02014b50;
const LFH_SIG = 0x04034b50;

function crc32(buf) {
  if (typeof zlib.crc32 === "function") return zlib.crc32(buf) >>> 0;
  let c = 0xffffffff;
  for (let i = 0; i < buf.length; i++) {
    c ^= buf[i];
    for (let k = 0; k < 8; k++) c = (c >>> 1) ^ (c & 1 ? 0xedb88320 : 0);
  }
  return (c ^ 0xffffffff) >>> 0;
}

function readZipEntries(zipBuf) {
  if (!Buffer.isBuffer(zipBuf) || zipBuf.length < 22) {
    throw new Error("Invalid APK/ZIP: buffer too small");
  }
  let eocdPos = -1;
  for (let i = zipBuf.length - 22; i >= Math.max(0, zipBuf.length - 65557); i--) {
    if (zipBuf.readUInt32LE(i) === EOCD_SIG && zipBuf.readUInt16LE(i + 20) === zipBuf.length - i - 22) {
      eocdPos = i;
      break;
    }
  }
  if (eocdPos < 0) throw new Error("Invalid APK/ZIP: missing EOCD");

  const totalEntries = zipBuf.readUInt16LE(eocdPos + 10);
  const cdSize = zipBuf.readUInt32LE(eocdPos + 12);
  const cdOffset = zipBuf.readUInt32LE(eocdPos + 16);
  if (totalEntries === 0xffff || cdOffset === 0xffffffff || cdSize === 0xffffffff) {
    throw new Error("Unsupported APK/ZIP: ZIP64 archives are not supported");
  }
  if (cdOffset + cdSize > eocdPos) {
    throw new Error("Invalid APK/ZIP: central directory out of bounds");
  }
  const entries = [];

  let pos = cdOffset;
  for (let i = 0; i < totalEntries; i++) {
    if (pos + 46 > eocdPos || zipBuf.readUInt32LE(pos) !== CD_SIG) {
      throw new Error("Invalid APK/ZIP central directory");
    }
    const method = zipBuf.readUInt16LE(pos + 10);
    const modTime = zipBuf.readUInt16LE(pos + 12);
    const modDate = zipBuf.readUInt16LE(pos + 14);
    const crc = zipBuf.readUInt32LE(pos + 16);
    const compSize = zipBuf.readUInt32LE(pos + 20);
    const uncompSize = zipBuf.readUInt32LE(pos + 24);
    const nameLen = zipBuf.readUInt16LE(pos + 28);
    const extraLen = zipBuf.readUInt16LE(pos + 30);
    const commentLen = zipBuf.readUInt16LE(pos + 32);
    const lfhOffset = zipBuf.readUInt32LE(pos + 42);
    if (pos + 46 + nameLen + extraLen + commentLen > eocdPos) {
      throw new Error("Invalid APK/ZIP: central directory entry out of bounds");
    }
    const name = zipBuf.toString("utf8", pos + 46, pos + 46 + nameLen);

    if (lfhOffset + 30 > cdOffset || zipBuf.readUInt32LE(lfhOffset) !== LFH_SIG) {
      throw new Error(`Invalid local header for ${name}`);
    }
    const lfhNameLen = zipBuf.readUInt16LE(lfhOffset + 26);
    const lfhExtraLen = zipBuf.readUInt16LE(lfhOffset + 28);
    const dataStart = lfhOffset + 30 + lfhNameLen + lfhExtraLen;
    if (dataStart + compSize > cdOffset) {
      throw new Error(`Invalid APK/ZIP: entry data out of bounds for ${name}`);
    }
    const rawCompressed = zipBuf.subarray(dataStart, dataStart + compSize);

    entries.push({ name, method, modTime, modDate, crc, compSize, uncompSize, rawCompressed });
    pos += 46 + nameLen + extraLen + commentLen;
  }
  return entries;
}

function makeRawEntry(name, rawData, compress = true) {
  const crc = crc32(rawData);
  const method = compress ? 8 : 0;
  const rawCompressed = compress ? zlib.deflateRawSync(rawData, { level: 6 }) : rawData;
  return {
    name,
    method,
    modTime: 0,
    modDate: 0x5421,
    crc,
    compSize: rawCompressed.length,
    uncompSize: rawData.length,
    rawCompressed,
  };
}

function writeZip(entries) {
  const localParts = [];
  const cdParts = [];
  let offset = 0;

  for (const e of entries) {
    const nameBuf = Buffer.from(e.name, "utf8");
    // Keep 4-byte alignment for stored entries (required by Android for resources.arsc / .so)
    let extraBuf = Buffer.alloc(0);
    if (e.method === 0) {
      const mod = (offset + 30 + nameBuf.length) % 4;
      if (mod !== 0) extraBuf = Buffer.alloc(4 - mod);
    }

    const lfh = Buffer.alloc(30);
    lfh.writeUInt32LE(LFH_SIG, 0);
    lfh.writeUInt16LE(20, 4);
    lfh.writeUInt16LE(0, 6);
    lfh.writeUInt16LE(e.method, 8);
    lfh.writeUInt16LE(e.modTime, 10);
    lfh.writeUInt16LE(e.modDate, 12);
    lfh.writeUInt32LE(e.crc, 14);
    lfh.writeUInt32LE(e.compSize, 18);
    lfh.writeUInt32LE(e.uncompSize, 22);
    lfh.writeUInt16LE(nameBuf.length, 26);
    lfh.writeUInt16LE(extraBuf.length, 28);

    const cd = Buffer.alloc(46);
    cd.writeUInt32LE(CD_SIG, 0);
    cd.writeUInt16LE(20, 4);
    cd.writeUInt16LE(20, 6);
    cd.writeUInt16LE(0, 8);
    cd.writeUInt16LE(e.method, 10);
    cd.writeUInt16LE(e.modTime, 12);
    cd.writeUInt16LE(e.modDate, 14);
    cd.writeUInt32LE(e.crc, 16);
    cd.writeUInt32LE(e.compSize, 20);
    cd.writeUInt32LE(e.uncompSize, 24);
    cd.writeUInt16LE(nameBuf.length, 28);
    cd.writeUInt16LE(0, 30);
    cd.writeUInt16LE(0, 32);
    cd.writeUInt16LE(0, 34);
    cd.writeUInt16LE(0, 36);
    cd.writeUInt32LE(0, 38);
    cd.writeUInt32LE(offset, 42);

    localParts.push(lfh, nameBuf, extraBuf, e.rawCompressed);
    cdParts.push(cd, nameBuf);
    offset += 30 + nameBuf.length + extraBuf.length + e.rawCompressed.length;
  }

  const cdBuf = Buffer.concat(cdParts);
  if (entries.length > 0xffff || offset > 0xffffffff || cdBuf.length > 0xffffffff) {
    throw new RangeError("APK exceeds 32-bit ZIP limits (entries > 65535 or size > 4 GiB)");
  }
  const eocd = Buffer.alloc(22);
  eocd.writeUInt32LE(EOCD_SIG, 0);
  eocd.writeUInt16LE(0, 4);
  eocd.writeUInt16LE(0, 6);
  eocd.writeUInt16LE(entries.length, 8);
  eocd.writeUInt16LE(entries.length, 10);
  eocd.writeUInt32LE(cdBuf.length, 12);
  eocd.writeUInt32LE(offset, 16);
  eocd.writeUInt16LE(0, 20);

  return { buf: Buffer.concat([...localParts, cdBuf, eocd]), cdOffset: offset, cdSize: cdBuf.length };
}

function collectFiles(dir, prefix = "") {
  if (!fs.existsSync(dir) || !fs.statSync(dir).isDirectory()) {
    throw new Error(`APK asset directory not found or not a directory: ${dir}`);
  }
  const out = [];
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const full = path.join(dir, entry.name);
    const rel = prefix ? `${prefix}/${entry.name}` : entry.name;
    const isDir = entry.isSymbolicLink() ? fs.statSync(full).isDirectory() : entry.isDirectory();
    if (isDir) out.push(...collectFiles(full, rel));
    else out.push({ rel, data: fs.readFileSync(full) });
  }
  return out;
}

export function packageAndroidApk({ templateApkPath, outDir, baseName, distSrc, confBuf, iconPngBuf, sign = true, keyPath = null, certPath = null }) {
  const existing = readZipEntries(fs.readFileSync(templateApkPath));
  const filtered = existing.filter((e) => {
    if (e.name.startsWith("assets/dist/")) return false;
    if (e.name === "assets/vyom.conf") return false;
    if (iconPngBuf && e.name === "res/drawable/ic_launcher.png") return false;
    // Strip stale v1 signature files while preserving META-INF/services or androidx metadata
    if (/^META-INF\/(MANIFEST\.MF|[^/]+\.(SF|RSA|DSA|EC))$/i.test(e.name)) return false;
    return true;
  });

  for (const f of collectFiles(distSrc)) {
    filtered.push(makeRawEntry(`assets/dist/${f.rel}`, f.data, true));
  }
  if (confBuf && confBuf.length > 0) {
    filtered.push(makeRawEntry("assets/vyom.conf", confBuf, true));
  }
  if (iconPngBuf) {
    filtered.push(makeRawEntry("res/drawable/ic_launcher.png", iconPngBuf, false));
  }

  fs.mkdirSync(outDir, { recursive: true });
  const { buf: unsignedZip, cdOffset, cdSize } = writeZip(filtered);
  if (!sign) {
    const unsignedPath = path.join(outDir, `${baseName}-unsigned.apk`);
    fs.writeFileSync(unsignedPath, unsignedZip);
    return { outputPath: unsignedPath, signed: false };
  }
  const identity = (keyPath || certPath) ? loadSigningIdentity(keyPath, certPath) : null;
  const signedApk = signApkV2(unsignedZip, cdOffset, cdSize, identity);
  const signedPath = path.join(outDir, `${baseName}.apk`);
  fs.writeFileSync(signedPath, signedApk);
  return { outputPath: signedPath, signed: true };
}
