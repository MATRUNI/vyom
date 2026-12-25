import crypto from "node:crypto";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";

const APK_SIG_BLOCK_MAGIC = Buffer.from("APK Sig Block 42", "ascii");
const APK_SIG_V2_BLOCK_ID = 0x7109871a;
const SIG_ALG_RSA_PKCS1_SHA256 = 0x0103;
const CHUNK_SIZE = 1024 * 1024; // 1 MB

function u32le(n) {
  const b = Buffer.allocUnsafe(4);
  b.writeUInt32LE(n >>> 0, 0);
  return b;
}

function u64le(n) {
  const b = Buffer.allocUnsafe(8);
  b.writeBigUInt64LE(BigInt(n), 0);
  return b;
}

function lenPrefixed32(buf) {
  return Buffer.concat([u32le(buf.length), buf]);
}

// --- Minimal ASN.1 DER builder for self-signed X.509 v1 certificate ---
function derLen(len) {
  if (len < 0 || len >= 0x10000) {
    throw new RangeError(`DER length out of supported range: ${len}`);
  }
  if (len < 0x80) return Buffer.from([len]);
  if (len < 0x100) return Buffer.from([0x81, len]);
  return Buffer.from([0x82, (len >> 8) & 0xff, len & 0xff]);
}

function derTag(tag, content) {
  return Buffer.concat([Buffer.from([tag]), derLen(content.length), content]);
}

const derSeq = (...items) => derTag(0x30, Buffer.concat(items));
const derSet = (...items) => derTag(0x31, Buffer.concat(items));
const derOid = (bytes) => derTag(0x06, Buffer.from(bytes));
const derUtf8 = (str) => derTag(0x0c, Buffer.from(str, "utf8"));
const derBitStr = (buf) => derTag(0x03, Buffer.concat([Buffer.from([0]), buf]));
const derInt = (buf) => {
  let b = Buffer.from(buf);
  while (b.length > 1 && b[0] === 0 && (b[1] & 0x80) === 0) b = b.subarray(1);
  if (b[0] & 0x80) b = Buffer.concat([Buffer.from([0]), b]);
  return derTag(0x02, b);
};

function buildSelfSignedCert(privateKey, publicKeyDer) {
  const sha256WithRsaOid = derOid([0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x0b]);
  const algId = derSeq(sha256WithRsaOid, derTag(0x05, Buffer.alloc(0)));
  const cnOid = derOid([0x55, 0x04, 0x03]);
  const name = derSeq(derSet(derSeq(cnOid, derUtf8("Vyom Debug"))));
  // RFC 5280: UTCTime years >= 50 mean 19YY, so use GeneralizedTime (0x18) for 2050+
  const validity = derSeq(
    derTag(0x17, Buffer.from("240101000000Z", "ascii")),
    derTag(0x18, Buffer.from("20500101000000Z", "ascii"))
  );
  const serialBytes = crypto.randomBytes(8);
  serialBytes[0] |= 0x01; // ensure strictly positive non-zero serial
  const serial = derInt(serialBytes);

  const tbs = derSeq(serial, algId, name, validity, name, publicKeyDer);
  const sig = crypto.sign("sha256", tbs, privateKey);
  return derSeq(tbs, algId, derBitStr(sig));
}

export function getOrCreateSigningIdentity() {
  const cachePath = path.join(os.homedir(), ".vyom", "android-debug-key.json");
  if (fs.existsSync(cachePath)) {
    let raw;
    try {
      raw = fs.readFileSync(cachePath, "utf8");
    } catch (err) {
      if (err.code !== "ENOENT") {
        throw new Error(`Failed to read Android debug key at ${cachePath}: ${err.message}`);
      }
    }
    if (raw !== undefined) {
      try {
        const saved = JSON.parse(raw);
        if (
          typeof saved?.privateKeyPem === "string" &&
          typeof saved?.publicKeyDer === "string" &&
          typeof saved?.certDer === "string"
        ) {
          const privateKey = crypto.createPrivateKey(saved.privateKeyPem);
          const publicKeyDer = Buffer.from(saved.publicKeyDer, "base64");
          const certDer = Buffer.from(saved.certDer, "base64");
          if (
            privateKey.asymmetricKeyType === "rsa" &&
            publicKeyDer.length > 0 &&
            certDer.length > 0 &&
            certDer[0] === 0x30
          ) {
            return { privateKey, publicKeyDer, certDer };
          }
        }
      } catch {
        // regenerate if cached JSON/PEM is corrupt
      }
    }
  }

  const { privateKey, publicKey } = crypto.generateKeyPairSync("rsa", { modulusLength: 2048 });
  const privateKeyPem = privateKey.export({ type: "pkcs8", format: "pem" });
  const publicKeyDer = publicKey.export({ type: "spki", format: "der" });
  const certDer = buildSelfSignedCert(privateKey, publicKeyDer);

  const payload = JSON.stringify({
    privateKeyPem,
    publicKeyDer: publicKeyDer.toString("base64"),
    certDer: certDer.toString("base64"),
  });
  try {
    const dir = path.dirname(cachePath);
    fs.mkdirSync(dir, { recursive: true, mode: 0o700 });
    const tmpPath = `${cachePath}.${process.pid}.tmp`;
    fs.writeFileSync(tmpPath, payload, { mode: 0o600 });
    fs.renameSync(tmpPath, cachePath);
  } catch (err) {
    if (err.code === "EACCES" || err.code === "EROFS" || err.code === "EPERM") {
      console.warn(`[vyom] Could not cache Android debug key at ${cachePath} (${err.code}); using ephemeral key`);
    } else {
      throw err;
    }
  }
  return { privateKey, publicKeyDer, certDer };
}

export function loadSigningIdentity(keyPath, certPath) {
  if (!keyPath || !certPath) {
    throw new Error("Both --key <private.pem> and --cert <cert.pem|der> are required for custom APK signing");
  }
  const privateKey = crypto.createPrivateKey(fs.readFileSync(keyPath));
  if (privateKey.asymmetricKeyType !== "rsa") {
    throw new Error(`Unsupported APK signing key type "${privateKey.asymmetricKeyType}" (expected RSA)`);
  }
  const x509 = new crypto.X509Certificate(fs.readFileSync(certPath));
  const certPubDer = x509.publicKey.export({ type: "spki", format: "der" });
  const keyPubDer = crypto.createPublicKey(privateKey).export({ type: "spki", format: "der" });
  if (!certPubDer.equals(keyPubDer)) {
    throw new Error("APK signing certificate public key does not match private key");
  }
  return { privateKey, publicKeyDer: keyPubDer, certDer: Buffer.from(x509.raw) };
}

function computeV2Digest(sections) {
  const chunkDigests = [];
  for (const sec of sections) {
    for (let off = 0; off < sec.length; off += CHUNK_SIZE) {
      const chunk = sec.subarray(off, Math.min(sec.length, off + CHUNK_SIZE));
      const h = crypto.createHash("sha256");
      h.update(Buffer.from([0xa5]));
      h.update(u32le(chunk.length));
      h.update(chunk);
      chunkDigests.push(h.digest());
    }
  }

  const top = crypto.createHash("sha256");
  top.update(Buffer.from([0x5a]));
  top.update(u32le(chunkDigests.length));
  for (const d of chunkDigests) top.update(d);
  return top.digest();
}

/**
 * Signs an unsigned APK buffer using APK Signature Scheme v2 (Android 7.0+ / API 24+).
 * @param {Buffer} zipBuf - Complete unsigned ZIP/APK buffer.
 * @param {number} cdOffset - Byte offset of the Central Directory in `zipBuf`.
 * @param {number} cdSize - Byte length of the Central Directory in `zipBuf`.
 * @returns {Buffer} Complete v2-signed APK buffer.
 */
export function signApkV2(zipBuf, cdOffset, cdSize, customIdentity = null) {
  if (!Buffer.isBuffer(zipBuf)) {
    throw new TypeError("signApkV2 expects a Buffer");
  }
  if (!Number.isInteger(cdOffset) || cdOffset < 0 || !Number.isInteger(cdSize) || cdSize <= 0) {
    throw new RangeError(`Invalid Central Directory range: offset=${cdOffset}, size=${cdSize}`);
  }
  if (cdOffset + cdSize + 22 > zipBuf.length) {
    throw new RangeError("ZIP buffer truncated before EOCD");
  }

  const eocdSec = Buffer.from(zipBuf.subarray(cdOffset + cdSize));
  if (eocdSec.readUInt32LE(0) !== 0x06054b50) {
    throw new Error("Invalid APK/ZIP: EOCD signature mismatch");
  }
  const commentLen = eocdSec.readUInt16LE(20);
  if (eocdSec.length !== 22 + commentLen) {
    throw new Error("Invalid APK/ZIP: EOCD length/comment mismatch");
  }
  if (eocdSec.readUInt32LE(16) === 0xffffffff) {
    throw new Error("Unsupported APK/ZIP: ZIP64 archives are not supported");
  }

  const { privateKey, publicKeyDer, certDer } = customIdentity || getOrCreateSigningIdentity();
  const entriesSec = zipBuf.subarray(0, cdOffset);
  const cdSec = zipBuf.subarray(cdOffset, cdOffset + cdSize);

  const rsaBits = privateKey.asymmetricKeyDetails?.modulusLength || 2048;
  const sigLen = rsaBits >> 3;
  // Deterministic v2 block length: avoids running crypto.sign twice
  const signedDataLen = (4 + 4 + 4 + 4 + 32) + (4 + 4 + certDer.length) + 4;
  const signerLen = (4 + signedDataLen) + (4 + 4 + 4 + 4 + sigLen) + (4 + publicKeyDer.length);
  const v2BlockLen = 4 + 4 + signerLen;
  const pairLen = 8 + 4 + v2BlockLen;
  const signingBlockLen = 8 + pairLen + 8 + 16;

  if (cdOffset + signingBlockLen > 0xffffffff) {
    throw new RangeError("Signed APK Central Directory offset exceeds 4 GiB ZIP32 limit");
  }

  // Per APK v2 spec, digest hashes EoCD with its pre-signing-block Central Directory offset
  const digest = computeV2Digest([entriesSec, cdSec, eocdSec]);

  const digestEntry = lenPrefixed32(Buffer.concat([u32le(SIG_ALG_RSA_PKCS1_SHA256), lenPrefixed32(digest)]));
  const digests = lenPrefixed32(digestEntry);
  const certs = lenPrefixed32(lenPrefixed32(certDer));
  const attrs = lenPrefixed32(Buffer.alloc(0));
  const signedData = Buffer.concat([digests, certs, attrs]);

  const sig = crypto.sign("sha256", signedData, privateKey);
  const sigEntry = lenPrefixed32(Buffer.concat([u32le(SIG_ALG_RSA_PKCS1_SHA256), lenPrefixed32(sig)]));
  const signatures = lenPrefixed32(sigEntry);

  const signer = lenPrefixed32(Buffer.concat([
    lenPrefixed32(signedData),
    signatures,
    lenPrefixed32(publicKeyDer),
  ]));
  const v2Block = lenPrefixed32(signer);
  const pair = Buffer.concat([u64le(4 + v2Block.length), u32le(APK_SIG_V2_BLOCK_ID), v2Block]);
  const sizeOfBlock = pair.length + 8 + 16;
  const signingBlock = Buffer.concat([u64le(sizeOfBlock), pair, u64le(sizeOfBlock), APK_SIG_BLOCK_MAGIC]);

  if (signingBlock.length !== signingBlockLen) {
    throw new Error(`Unexpected APK v2 signing block size mismatch (${signingBlock.length} != ${signingBlockLen})`);
  }

  eocdSec.writeUInt32LE(cdOffset + signingBlock.length, 16);
  return Buffer.concat([entriesSec, signingBlock, cdSec, eocdSec]);
}
