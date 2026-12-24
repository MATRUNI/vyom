import fs from "node:fs";
import path from "node:path";
import https from "node:https";
import crypto from "node:crypto";

const RELEASE_BASE = "https://github.com/MATRUNI/vyom/releases/latest/download";

export function downloadAsset(asset, destFile, redirects = 0) {
  return new Promise((resolve) => {
    if (redirects > 5) {
      console.warn(`[vyom] Too many redirects downloading ${asset}`);
      return resolve(false);
    }
    https.get(`${RELEASE_BASE}/${asset}`, (res) => {
      if (res.statusCode >= 300 && res.statusCode < 400 && res.headers.location) {
        res.resume();
        const nextUrl = res.headers.location;
        return https.get(nextUrl, (r2) => handleStream(r2, asset, destFile, resolve, redirects + 1))
          .on("error", (err) => {
            console.warn(`[vyom] Could not download ${asset}: ${err.message}`);
            resolve(false);
          });
      }
      handleStream(res, asset, destFile, resolve, redirects);
    }).on("error", (err) => {
      console.warn(`[vyom] Could not download ${asset}: ${err.message}`);
      resolve(false);
    });
  });
}

function handleStream(res, asset, destFile, resolve, redirects) {
  if (res.statusCode >= 300 && res.statusCode < 400 && res.headers.location) {
    res.resume();
    if (redirects > 5) return resolve(false);
    return https.get(res.headers.location, (r2) => handleStream(r2, asset, destFile, resolve, redirects + 1))
      .on("error", () => resolve(false));
  }
  if (res.statusCode !== 200) {
    res.resume();
    console.warn(`[vyom] Prebuilt binary not available yet (${res.statusCode}): ${asset}`);
    return resolve(false);
  }
  fs.mkdirSync(path.dirname(destFile), { recursive: true });
  const file = fs.createWriteStream(destFile);
  res.pipe(file);
  file.on("finish", () => {
    file.close();
    fs.chmodSync(destFile, 0o755);
    console.log(`[vyom] Downloaded ${asset}`);
    resolve(true);
  });
  file.on("error", (err) => {
    console.warn(`File writing failed: ${err.message}`);
    resolve(false);
  });
}

async function getExpectedChecksum(asset, checksumFile)
{
  const downloaded = await downloadAsset("vyom-checksums.txt", checksumFile);
  if (!downloaded) return null;

  const lines = fs.readFileSync(checksumFile, "utf8");
  for (const raw of lines.split(/\r?\n/)) {
    const parts = raw.trim().split(/\s+/);
    if (parts.length < 2) continue;
    const name = path.basename(parts[1].replace(/^\*/, ""));
    if (name === asset) return parts[0].toLowerCase();
  }
  return null;
}

async function verifyChecksum(filePath, expectedHash)
{
  const hash = crypto.createHash("sha256");
  const stream = fs.createReadStream(filePath);

  for await (const chunk of stream)
  {
    hash.update(chunk);
  }

  const actualHash = hash.digest("hex");
  return actualHash === expectedHash.toLowerCase();
}

export async function downloadAndVerify(asset, destFile)
{
  const checksumFile = path.join(path.dirname(destFile), "vyom-checksums.txt");
  const expectedHash = await getExpectedChecksum(asset, checksumFile);
  if (!expectedHash)
  {
    console.error(`[vyom] Could not obtain expected checksum for ${asset}`);
    return false;
  }

  const downloaded = await downloadAsset(asset, destFile);
  if (!downloaded) return false;

  const valid = await verifyChecksum(destFile, expectedHash);
  if (!valid) 
  {
    console.error("Checksum verification failed!");
    fs.unlinkSync(destFile);
    return false;
  }
  console.log("Checksum verified successfully!");
  return true;
}