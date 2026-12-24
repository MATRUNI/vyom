#!/usr/bin/env node
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { downloadAndVerify } from "./download.mjs";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
if (fs.existsSync(path.join(__dirname, "..", "Makefile"))) {
  process.exit(0); // Running inside Vyom source repo
}

const ext = process.platform === "win32" ? ".exe" : "";
const asset = `vyom-${process.platform}-${process.arch}${ext}`;
const destFile = path.join(__dirname, "bin", asset);

await downloadAndVerify(asset, destFile);
