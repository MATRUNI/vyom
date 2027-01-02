import { describe, it, before, after } from "node:test";
import assert from "node:assert/strict";
import crypto from "node:crypto";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";

import { CONFIG_SCHEMA, validateConfigValue, generateConfTemplate } from "../config-schema.mjs";
import { decodePng, encodePng, resizeRgba, resizePngPureJs } from "../png-resize.mjs";
import { parseIco, embedExeIcon } from "../pe-icon.mjs";
import { loadSigningIdentity, signApkV2 } from "../apk-sign.mjs";
import { packageAndroidApk, patchManifestXml } from "../apk-zip.mjs";
import { buildMultiIco, packageTarget, parsePluginNames } from "../packager.mjs";

const tmpDirs = [];
const origHome = process.env.HOME;
const origUserProfile = process.env.USERPROFILE;

function makeTmpDir(prefix = "vyom-test-") {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), prefix));
  tmpDirs.push(dir);
  return dir;
}

function makeSolidPng(w, h, r, g, b, a = 255) {
  const rgba = Buffer.alloc(w * h * 4);
  for (let i = 0; i < w * h; i++) {
    rgba[i * 4] = r;
    rgba[i * 4 + 1] = g;
    rgba[i * 4 + 2] = b;
    rgba[i * 4 + 3] = a;
  }
  return encodePng(w, h, rgba);
}

function makeSelfSignedPem(commonName = "Vyom Test") {
  const { privateKey, publicKey } = crypto.generateKeyPairSync("rsa", { modulusLength: 2048 });
  const keyPem = privateKey.export({ type: "pkcs8", format: "pem" });
  const pubDer = publicKey.export({ type: "spki", format: "der" });

  const derLen = (n) => (n < 0x80 ? Buffer.from([n]) : n < 0x100 ? Buffer.from([0x81, n]) : Buffer.from([0x82, n >> 8, n & 0xff]));
  const derTag = (t, c) => Buffer.concat([Buffer.from([t]), derLen(c.length), c]);
  const derSeq = (...items) => derTag(0x30, Buffer.concat(items));
  const algId = derSeq(derTag(0x06, Buffer.from([0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x0b])), derTag(0x05, Buffer.alloc(0)));
  const name = derSeq(derTag(0x31, derSeq(derTag(0x06, Buffer.from([0x55, 0x04, 0x03])), derTag(0x0c, Buffer.from(commonName, "utf8")))));
  const validity = derSeq(derTag(0x17, Buffer.from("240101000000Z")), derTag(0x18, Buffer.from("20500101000000Z")));
  const tbs = derSeq(derTag(0x02, Buffer.from([1])), algId, name, validity, name, pubDer);
  const sig = crypto.sign("sha256", tbs, privateKey);
  const certDer = derSeq(tbs, algId, derTag(0x03, Buffer.concat([Buffer.from([0]), sig])));
  const certPem = `-----BEGIN CERTIFICATE-----\n${certDer.toString("base64").match(/.{1,64}/g).join("\n")}\n-----END CERTIFICATE-----\n`;
  return { keyPem, certPem, privateKey };
}

function makeMinimalZip(entries) {
  const localParts = [];
  const cdParts = [];
  let offset = 0;
  for (const { name, data } of entries) {
    const nameBuf = Buffer.from(name, "utf8");
    const lfh = Buffer.alloc(30);
    lfh.writeUInt32LE(0x04034b50, 0);
    lfh.writeUInt16LE(20, 4);
    lfh.writeUInt32LE(data.length, 18);
    lfh.writeUInt32LE(data.length, 22);
    lfh.writeUInt16LE(nameBuf.length, 26);

    const cd = Buffer.alloc(46);
    cd.writeUInt32LE(0x02014b50, 0);
    cd.writeUInt16LE(20, 4);
    cd.writeUInt16LE(20, 6);
    cd.writeUInt32LE(data.length, 20);
    cd.writeUInt32LE(data.length, 24);
    cd.writeUInt16LE(nameBuf.length, 28);
    cd.writeUInt32LE(offset, 42);

    localParts.push(lfh, nameBuf, data);
    cdParts.push(cd, nameBuf);
    offset += 30 + nameBuf.length + data.length;
  }
  const cdBuf = Buffer.concat(cdParts);
  const eocd = Buffer.alloc(22);
  eocd.writeUInt32LE(0x06054b50, 0);
  eocd.writeUInt16LE(entries.length, 8);
  eocd.writeUInt16LE(entries.length, 10);
  eocd.writeUInt32LE(cdBuf.length, 12);
  eocd.writeUInt32LE(offset, 16);
  return { buf: Buffer.concat([...localParts, cdBuf, eocd]), cdOffset: offset, cdSize: cdBuf.length };
}

function readZipSummary(buf) {
  let eocdPos = -1;
  for (let i = buf.length - 22; i >= Math.max(0, buf.length - 65557); i--) {
    if (buf.readUInt32LE(i) === 0x06054b50 && buf.readUInt16LE(i + 20) === buf.length - i - 22) {
      eocdPos = i;
      break;
    }
  }
  assert.ok(eocdPos >= 0, "EOCD found");
  const total = buf.readUInt16LE(eocdPos + 10);
  const cdOffset = buf.readUInt32LE(eocdPos + 16);
  const items = new Map();
  let pos = cdOffset;
  for (let i = 0; i < total; i++) {
    assert.equal(buf.readUInt32LE(pos), 0x02014b50);
    const method = buf.readUInt16LE(pos + 10);
    const nameLen = buf.readUInt16LE(pos + 28);
    const extraLen = buf.readUInt16LE(pos + 30);
    const commentLen = buf.readUInt16LE(pos + 32);
    const lfhOffset = buf.readUInt32LE(pos + 42);
    const name = buf.toString("utf8", pos + 46, pos + 46 + nameLen);
    const lfhNameLen = buf.readUInt16LE(lfhOffset + 26);
    const lfhExtraLen = buf.readUInt16LE(lfhOffset + 28);
    const dataStart = lfhOffset + 30 + lfhNameLen + lfhExtraLen;
    items.set(name, { method, dataStart });
    pos += 46 + nameLen + extraLen + commentLen;
  }
  return { eocdPos, cdOffset, items };
}

function makeMinimalPe64(sectionNames = [".text", ".rsrc"]) {
  const peOff = 0x80;
  const optOff = peOff + 24;
  const optSize = 240;
  const secOff = optOff + optSize;
  const exe = Buffer.alloc(0x400 + sectionNames.length * 0x200);
  exe.writeUInt16LE(0x5a4d, 0);
  exe.writeUInt32LE(peOff, 0x3c);
  exe.writeUInt32LE(0x00004550, peOff);
  exe.writeUInt16LE(sectionNames.length, peOff + 6);
  exe.writeUInt16LE(optSize, peOff + 20);
  exe.writeUInt16LE(0x020b, optOff);
  exe.writeUInt32LE(0x1000, optOff + 32);
  exe.writeUInt32LE(0x200, optOff + 36);
  exe.writeUInt32LE(0x400, optOff + 60); // SizeOfHeaders
  exe.writeUInt32LE(16, optOff + 108);   // NumberOfRvaAndSizes
  // Fake DataDirectory[4] (Authenticode) to verify it gets cleared
  exe.writeUInt32LE(0x9999, optOff + 112 + 4 * 8);
  exe.writeUInt32LE(0x100, optOff + 112 + 4 * 8 + 4);

  sectionNames.forEach((name, idx) => {
    const off = secOff + idx * 40;
    exe.write(name, off, "ascii");
    exe.writeUInt32LE(0x100, off + 8);
    exe.writeUInt32LE((idx + 1) * 0x1000, off + 12);
    exe.writeUInt32LE(0x200, off + 16);
    exe.writeUInt32LE((idx + 2) * 0x200, off + 20);
  });
  return exe;
}

function findPeSection(peBuf, name) {
  const peOff = peBuf.readUInt32LE(0x3c);
  const numSec = peBuf.readUInt16LE(peOff + 6);
  const optOff = peOff + 24;
  const optSize = peBuf.readUInt16LE(peOff + 20);
  const secOff = optOff + optSize;
  for (let i = 0; i < numSec; i++) {
    const off = secOff + i * 40;
    const secName = peBuf.subarray(off, off + 8).toString("ascii").replace(/\0+$/, "");
    if (secName === name) {
      return {
        virtualAddress: peBuf.readUInt32LE(off + 12),
        pointerToRawData: peBuf.readUInt32LE(off + 20),
      };
    }
  }
  return null;
}

before(() => {
  const fakeHome = makeTmpDir("vyom-home-");
  process.env.HOME = fakeHome;
  process.env.USERPROFILE = fakeHome;
});

after(() => {
  process.env.HOME = origHome;
  process.env.USERPROFILE = origUserProfile;
  for (const dir of tmpDirs) {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

describe("config-schema.mjs", () => {
  it("generates starter and full templates and validates all key types", () => {
    const keys = Object.keys(CONFIG_SCHEMA);
    assert.equal(keys.length, 41);

    const starter = generateConfTemplate({ appName: "TestApp", appId: "com.test.app", full: false });
    assert.ok(starter.includes("app.name = TestApp"));
    assert.ok(!starter.includes("window.fullscreen"));

    const full = generateConfTemplate({ appName: "TestApp", appId: "com.test.app", full: true });
    for (const k of keys) {
      assert.ok(full.includes(k), `full template missing ${k}`);
    }

    assert.equal(validateConfigValue("window.width", "1280").ok, true);
    assert.equal(validateConfigValue("window.width", "-5").ok, false);
    assert.equal(validateConfigValue("window.resizable", "true").ok, true);
    assert.equal(validateConfigValue("window.resizable", "yes").ok, false);
    assert.equal(validateConfigValue("app.id", "com.test.app").ok, true);
    assert.equal(validateConfigValue("app.id", ".bad..id").ok, false);
    assert.equal(validateConfigValue("permissions.fs.documents", "readonly").ok, true);
    assert.equal(validateConfigValue("permissions.fs.documents", "bogus").ok, false);
    assert.equal(validateConfigValue("unknown.key", "1").ok, false);
  });
});

describe("png-resize.mjs", () => {
  it("roundtrips, resizes with contain padding, and rejects corrupt CRCs", () => {
    const solid = makeSolidPng(16, 8, 200, 100, 50, 255);
    const decoded = decodePng(solid);
    assert.equal(decoded.width, 16);
    assert.equal(decoded.height, 8);
    assert.equal(decoded.rgba[0], 200);

    // 16x8 into 16x16 with fit: "contain" -> top/bottom rows transparent, center pixel opaque
    const contained = resizeRgba(decoded, 16, 16, { fit: "contain" });
    assert.equal(contained[3], 0);
    const midIdx = (8 * 16 + 8) * 4;
    assert.equal(contained[midIdx], 200);
    assert.equal(contained[midIdx + 3], 255);

    const up = decodePng(resizePngPureJs(solid, 24, 24));
    assert.equal(up.width, 24);
    assert.equal(up.height, 24);

    const bad = Buffer.from(solid);
    bad[bad.length - 1] ^= 0xff;
    assert.throws(() => decodePng(bad), /CRC mismatch/);
  });
});

describe("pe-icon.mjs", () => {
  const ico = buildMultiIco([makeSolidPng(16, 16, 10, 20, 30, 255), makeSolidPng(32, 32, 40, 50, 60, 255)]);

  it("embeds .ico in .rsrc-last, append-only, and .reloc-last (.orsrc rename) PEs", () => {
    const { icons, groupBuf } = parseIco(ico);
    assert.equal(icons.length, 2);
    assert.equal(groupBuf.length, 6 + 2 * 14);

    for (const sections of [[".text", ".rsrc"], [".text"], [".text", ".rsrc", ".reloc"]]) {
      const patched = embedExeIcon(makeMinimalPe64(sections), ico);
      const peOff = patched.readUInt32LE(0x3c);
      const optOff = peOff + 24;
      const rsrcRva = patched.readUInt32LE(optOff + 128);
      const rsrcSize = patched.readUInt32LE(optOff + 132);
      // Authenticode DataDirectory[4] cleared
      assert.equal(patched.readUInt32LE(optOff + 112 + 4 * 8), 0);

      const rsrcSec = findPeSection(patched, ".rsrc");
      assert.ok(rsrcSec && rsrcSec.virtualAddress === rsrcRva);
      assert.ok(rsrcSize > groupBuf.length);
      assert.equal(patched.readUInt16LE(rsrcSec.pointerToRawData + 14), 2);
      assert.equal(patched.readUInt32LE(rsrcSec.pointerToRawData + 16), 3);  // RT_ICON
      assert.equal(patched.readUInt32LE(rsrcSec.pointerToRawData + 24), 14); // RT_GROUP_ICON

      if (sections.includes(".reloc")) {
        assert.ok(findPeSection(patched, ".orsrc"), "old .rsrc renamed to .orsrc");
      }
    }
  });

  it("rejects malformed PE and overlapping ICO headers", () => {
    assert.throws(() => embedExeIcon(Buffer.alloc(32), ico), /MZ/);
    const badPe = makeMinimalPe64([".text", ".rsrc"]);
    badPe.writeUInt16LE(0, badPe.readUInt32LE(0x3c) + 6);
    assert.throws(() => embedExeIcon(badPe, ico), /no sections/);

    const badIco = Buffer.from(ico);
    badIco.writeUInt32LE(0, 6 + 12);
    assert.throws(() => parseIco(badIco), /Invalid \.ico entry/);
  });
});

describe("apk-zip.mjs & apk-sign.mjs", () => {
  it("packages unsigned, debug-signed, and custom-signed APKs with proper ZIP layout", () => {
    const tmp = makeTmpDir("vyom-apk-test-");
    const dist = path.join(tmp, "dist");
    fs.mkdirSync(dist, { recursive: true });
    fs.writeFileSync(path.join(dist, "index.html"), "<h1>Vyom</h1>");
    const iconPng = makeSolidPng(64, 64, 10, 200, 100, 255);

    const tplPath = path.join(tmp, "template.apk");
    const tplZip = makeMinimalZip([
      { name: "AndroidManifest.xml", data: Buffer.from("manifest") },
      { name: "assets/bridge.js", data: Buffer.from("bridge") },
      { name: "assets/old.js", data: Buffer.from("stale-asset") },
      { name: "res/S5.png", data: Buffer.from("old-icon") },
      { name: "META-INF/CERT.SF", data: Buffer.from("stale-v1") },
      { name: "META-INF/services/test.Service", data: Buffer.from("keep-me") },
    ]);
    fs.writeFileSync(tplPath, tplZip.buf);

    const uns = packageAndroidApk({
      templateApkPath: tplPath,
      outDir: path.join(tmp, "out-uns"),
      baseName: "testapp",
      distSrc: dist,
      confBuf: Buffer.from("app.name = TestApp\n"),
      iconPngBuf: iconPng,
      sign: false,
    });
    assert.equal(uns.signed, false);
    const unsSummary = readZipSummary(fs.readFileSync(uns.outputPath));
    assert.equal(unsSummary.items.has("META-INF/CERT.SF"), false);
    assert.equal(unsSummary.items.has("META-INF/services/test.Service"), true);
    assert.equal(unsSummary.items.has("assets/bridge.js"), true);
    assert.equal(unsSummary.items.has("assets/old.js"), false);
    assert.equal(unsSummary.items.has("assets/index.html"), true);
    assert.equal(unsSummary.items.has("assets/vyom.conf"), true);
    const iconEntry = unsSummary.items.get("res/S5.png");
    assert.ok(iconEntry, "res/S5.png replaced");
    assert.equal(iconEntry.method, 0);
    assert.equal(iconEntry.dataStart % 4, 0);

    // AXML StringPool patching preserves class name while updating package, label, and protocol
    const strs = ["Vyom", "com.vyom.app", "com.vyom.app.VyomActivity", "vyomprotocol"];
    const strBufs = strs.map((s) => {
      const b = Buffer.alloc(2 + s.length * 2 + 2);
      b.writeUInt16LE(s.length, 0);
      b.write(s, 2, "utf16le");
      return b;
    });
    const offs = Buffer.alloc(strs.length * 4);
    let cur = 0;
    strBufs.forEach((b, i) => { offs.writeUInt32LE(cur, i * 4); cur += b.length; });
    const spPad = (4 - (cur % 4)) % 4;
    const spHdr = Buffer.alloc(28);
    spHdr.writeUInt16LE(0x0001, 0);
    spHdr.writeUInt16LE(28, 2);
    spHdr.writeUInt32LE(28 + offs.length + cur + spPad, 4);
    spHdr.writeUInt32LE(strs.length, 8);
    spHdr.writeUInt32LE(28 + offs.length, 20);
    const fHdr = Buffer.alloc(8);
    fHdr.writeUInt16LE(0x0003, 0);
    fHdr.writeUInt16LE(8, 2);
    fHdr.writeUInt32LE(8 + spHdr.readUInt32LE(4), 4);
    const axml = Buffer.concat([fHdr, spHdr, offs, ...strBufs, Buffer.alloc(spPad)]);
    const patchedAxml = patchManifestXml(axml, { appId: "com.demo.apidoot", appName: "APIDoot", protocol: "apidoot" });
    assert.ok(patchedAxml.includes(Buffer.from("APIDoot", "utf16le")));
    assert.ok(patchedAxml.includes(Buffer.from("com.demo.apidoot\0", "utf16le")));
    assert.ok(patchedAxml.includes(Buffer.from("com.vyom.app.VyomActivity", "utf16le")));
    assert.ok(patchedAxml.includes(Buffer.from("apidoot\0", "utf16le")));

    // Default debug signing (uses isolated HOME)
    const dbg = packageAndroidApk({
      templateApkPath: tplPath,
      outDir: path.join(tmp, "out-dbg"),
      baseName: "testapp",
      distSrc: dist,
      confBuf: Buffer.from("app.name = TestApp\n"),
      iconPngBuf: iconPng,
      sign: true,
    });
    assert.equal(dbg.signed, true);
    const dbgBuf = fs.readFileSync(dbg.outputPath);
    const dbgZip = readZipSummary(dbgBuf);
    assert.ok(dbgBuf.subarray(dbgZip.cdOffset - 16, dbgZip.cdOffset).equals(Buffer.from("APK Sig Block 42", "ascii")));

    // Custom signing identity + validation
    const id1 = makeSelfSignedPem("Signer One");
    const id2 = makeSelfSignedPem("Signer Two");
    const keyPath = path.join(tmp, "custom.key.pem");
    const certPath = path.join(tmp, "custom.cert.pem");
    const cert2Path = path.join(tmp, "other.cert.pem");
    fs.writeFileSync(keyPath, id1.keyPem);
    fs.writeFileSync(certPath, id1.certPem);
    fs.writeFileSync(cert2Path, id2.certPem);

    const cust = packageAndroidApk({
      templateApkPath: tplPath,
      outDir: path.join(tmp, "out-cust"),
      baseName: "testapp",
      distSrc: dist,
      confBuf: Buffer.from("app.name = TestApp\n"),
      iconPngBuf: iconPng,
      sign: true,
      keyPath,
      certPath,
    });
    assert.equal(cust.signed, true);
    assert.throws(() => loadSigningIdentity(keyPath, null), /Both --key/);
    assert.throws(() => loadSigningIdentity(keyPath, cert2Path), /does not match/);
    assert.throws(() => signApkV2(Buffer.alloc(16), 0, 10), /truncated/i);
    assert.throws(() => signApkV2(Buffer.alloc(32), 0, 10), /EOCD signature mismatch/);
  });
});

describe("packager.mjs", () => {
  it("packages linux, windows, macos, and android (signed & unsigned) targets", () => {
    const tmp = makeTmpDir("vyom-pkg-test-");
    const root = path.join(tmp, "app");
    const dist = path.join(root, "dist");
    fs.mkdirSync(dist, { recursive: true });
    fs.writeFileSync(path.join(dist, "index.html"), "<h1>Hi</h1>");
    fs.writeFileSync(path.join(root, "icon.png"), makeSolidPng(64, 64, 25, 130, 230, 255));

    const confBuf = Buffer.from("app.name = Demo\napp.id = com.demo.app\n");
    const footer = Buffer.alloc(8);
    footer.writeUInt32LE(confBuf.length, 0);
    footer.write("VYOM", 4, "ascii");

    const dummyPe = makeMinimalPe64([".text", ".rsrc"]);
    const peBinPath = path.join(tmp, "win.exe");
    fs.writeFileSync(peBinPath, dummyPe);

    const linBinPath = path.join(tmp, "lin");
    fs.writeFileSync(linBinPath, Buffer.from("ELF"));

    const tplApkPath = path.join(tmp, "tpl.apk");
    fs.writeFileSync(tplApkPath, makeMinimalZip([{ name: "AndroidManifest.xml", data: Buffer.from("m") }]).buf);

    const cfg = { "app.name": "Demo", "app.id": "com.demo.app", "app.protocol": "demo" };

    const winRes = packageTarget({
      target: { key: "windows", ext: ".exe" },
      root, binPath: peBinPath, outDir: path.join(tmp, "out-win"), baseName: "demo",
      distSrc: dist, distDir: "dist", cfg, confBuf,
      packedBinBuf: Buffer.concat([dummyPe, confBuf, footer]),
    });
    const winBytes = fs.readFileSync(winRes.outputPath);
    assert.equal(winBytes.subarray(winBytes.length - 4).toString("ascii"), "VYOM");
    assert.equal(winBytes.readUInt32LE(winBytes.length - 8), confBuf.length);
    assert.deepEqual(winBytes.subarray(winBytes.length - 8 - confBuf.length, winBytes.length - 8), confBuf);

    const linRes = packageTarget({
      target: { key: "linux", ext: "" },
      root, binPath: linBinPath, outDir: path.join(tmp, "out-lin"), baseName: "demo",
      distSrc: dist, distDir: "dist", cfg, confBuf,
      packedBinBuf: Buffer.concat([Buffer.from("ELF"), confBuf, footer]),
    });
    assert.ok(fs.existsSync(linRes.outputPath));
    const desktopTxt = fs.readFileSync(path.join(tmp, "out-lin", "com.demo.app.desktop"), "utf8");
    assert.ok(desktopTxt.includes("MimeType=x-scheme-handler/demo;"));

    const macRes = packageTarget({
      target: { key: "macos", ext: "" },
      root, binPath: linBinPath, outDir: path.join(tmp, "out-mac"), baseName: "demo",
      distSrc: dist, distDir: "dist", cfg, confBuf,
      packedBinBuf: Buffer.concat([Buffer.from("MACHO"), confBuf, footer]),
    });
    const plistTxt = fs.readFileSync(path.join(macRes.outputPath, "Contents", "Info.plist"), "utf8");
    assert.ok(plistTxt.includes("<string>demo</string>"));
    const icnsBuf = fs.readFileSync(path.join(macRes.outputPath, "Contents", "Resources", "AppIcon.icns"));
    assert.equal(icnsBuf.subarray(0, 4).toString("ascii"), "icns");

    const andUns = packageTarget({
      target: { key: "android", ext: ".apk" },
      root, binPath: tplApkPath, outDir: path.join(tmp, "out-and-uns"), baseName: "demo",
      distSrc: dist, distDir: "dist", cfg, confBuf, packedBinBuf: null, noSign: true,
    });
    assert.ok(andUns.outputPath.endsWith("-unsigned.apk"));

    const andSig = packageTarget({
      target: { key: "android", ext: ".apk" },
      root, binPath: tplApkPath, outDir: path.join(tmp, "out-and-sig"), baseName: "demo",
      distSrc: dist, distDir: "dist", cfg, confBuf, packedBinBuf: null, noSign: false,
    });
    assert.ok(andSig.outputPath.endsWith("demo.apk"));
  });

  it("bundles app.plugins across linux, windows, macos, and android (4096-aligned stored .so)", () => {
    assert.deepEqual(parsePluginNames({}), []);
    assert.deepEqual(parsePluginNames({ "app.plugins": " hello , sqlite , " }), ["hello", "sqlite"]);
    assert.throws(() => parsePluginNames({ "app.plugins": "../evil" }), /Invalid plugin name/);
    assert.throws(() => parsePluginNames({ "app.plugins": "a/b" }), /Invalid plugin name/);

    const tmp = makeTmpDir("vyom-plug-pkg-");
    const root = path.join(tmp, "app");
    const dist = path.join(root, "dist");
    const pluginsSrc = path.join(root, "plugins");
    fs.mkdirSync(dist, { recursive: true });
    fs.mkdirSync(path.join(pluginsSrc, "android", "arm64-v8a"), { recursive: true });
    fs.writeFileSync(path.join(dist, "index.html"), "<h1>Hi</h1>");

    fs.writeFileSync(path.join(pluginsSrc, "hello.so"), Buffer.from("LIN_SO"));
    fs.writeFileSync(path.join(pluginsSrc, "hello.dll"), Buffer.from("WIN_DLL"));
    fs.writeFileSync(path.join(pluginsSrc, "hello.dylib"), Buffer.from("MAC_DYLIB"));
    fs.writeFileSync(path.join(pluginsSrc, "android", "arm64-v8a", "libvyom_hello.so"), Buffer.from("AND_SO"));

    const confBuf = Buffer.from("app.name = Demo\napp.plugins = hello\n");
    const footer = Buffer.alloc(8);
    footer.writeUInt32LE(confBuf.length, 0);
    footer.write("VYOM", 4, "ascii");

    const dummyPe = makeMinimalPe64([".text", ".rsrc"]);
    const peBinPath = path.join(tmp, "win.exe");
    fs.writeFileSync(peBinPath, dummyPe);
    const linBinPath = path.join(tmp, "lin");
    fs.writeFileSync(linBinPath, Buffer.from("ELF"));
    const tplApkPath = path.join(tmp, "tpl.apk");
    fs.writeFileSync(
      tplApkPath,
      makeMinimalZip([
        { name: "AndroidManifest.xml", data: Buffer.from("m") },
        { name: "lib/arm64-v8a/libvyom.so", data: Buffer.from("CORE") },
      ]).buf
    );

    const cfg = { "app.name": "Demo", "app.id": "com.demo.app", "app.plugins": "hello" };

    const linOut = path.join(tmp, "out-lin");
    packageTarget({
      target: { key: "linux", ext: "" },
      root, binPath: linBinPath, outDir: linOut, baseName: "demo",
      distSrc: dist, distDir: "dist", cfg, confBuf,
      packedBinBuf: Buffer.concat([Buffer.from("ELF"), confBuf, footer]),
    });
    assert.equal(fs.readFileSync(path.join(linOut, "plugins", "hello.so"), "utf8"), "LIN_SO");

    const winOut = path.join(tmp, "out-win");
    packageTarget({
      target: { key: "windows", ext: ".exe" },
      root, binPath: peBinPath, outDir: winOut, baseName: "demo",
      distSrc: dist, distDir: "dist", cfg, confBuf,
      packedBinBuf: Buffer.concat([dummyPe, confBuf, footer]),
    });
    assert.equal(fs.readFileSync(path.join(winOut, "plugins", "hello.dll"), "utf8"), "WIN_DLL");

    const macRes = packageTarget({
      target: { key: "macos", ext: "" },
      root, binPath: linBinPath, outDir: path.join(tmp, "out-mac"), baseName: "demo",
      distSrc: dist, distDir: "dist", cfg, confBuf,
      packedBinBuf: Buffer.concat([Buffer.from("MACHO"), confBuf, footer]),
    });
    assert.equal(fs.readFileSync(path.join(macRes.outputPath, "Contents", "MacOS", "plugins", "hello.dylib"), "utf8"), "MAC_DYLIB");

    const andRes = packageTarget({
      target: { key: "android", ext: ".apk" },
      root, binPath: tplApkPath, outDir: path.join(tmp, "out-and"), baseName: "demo",
      distSrc: dist, distDir: "dist", cfg, confBuf, packedBinBuf: null, noSign: true,
    });
    const apkSummary = readZipSummary(fs.readFileSync(andRes.outputPath));
    const soEntry = apkSummary.items.get("lib/arm64-v8a/libvyom_hello.so");
    assert.ok(soEntry, "libvyom_hello.so packed in APK");
    assert.equal(soEntry.method, 0, "Android .so must be stored uncompressed");
    assert.equal(soEntry.dataStart % 4096, 0, "Android .so must be 4096-byte aligned");

    assert.throws(() => packageTarget({
      target: { key: "linux", ext: "" },
      root, binPath: linBinPath, outDir: path.join(tmp, "out-miss"), baseName: "demo",
      distSrc: dist, distDir: "dist",
      cfg: { ...cfg, "app.plugins": "missing_plug" }, confBuf,
      packedBinBuf: Buffer.concat([Buffer.from("ELF"), confBuf, footer]),
    }), /not found/);
  });
});
