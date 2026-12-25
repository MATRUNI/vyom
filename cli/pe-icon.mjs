const RT_ICON = 3;
const RT_GROUP_ICON = 14;
const LANG_EN_US = 1033;
const PNG_SIG = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);

function alignUp(val, align) {
  return Math.ceil(val / align) * align;
}

function isPow2(n) {
  return n > 0 && (n & (n - 1)) === 0;
}

function assertU32(val, label) {
  if (!Number.isSafeInteger(val) || val < 0 || val > 0xffffffff) {
    throw new RangeError(`${label} exceeds 32-bit PE limit: ${val}`);
  }
}

/**
 * Parses a Windows .ico Buffer into individual icon payloads and a GRPICONDIR buffer.
 * @param {Buffer} icoBuf
 * @returns {{ groupBuf: Buffer, icons: Buffer[] }}
 */
export function parseIco(icoBuf) {
  if (!Buffer.isBuffer(icoBuf) || icoBuf.length < 6) {
    throw new TypeError("parseIco expects a valid .ico Buffer");
  }
  const reserved = icoBuf.readUInt16LE(0);
  const type = icoBuf.readUInt16LE(2);
  const count = icoBuf.readUInt16LE(4);
  if (reserved !== 0 || type !== 1 || count < 1) {
    throw new Error(`Invalid .ico header (reserved=${reserved}, type=${type}, count=${count})`);
  }
  const dirEnd = 6 + count * 16;
  if (dirEnd > icoBuf.length) {
    throw new Error("Truncated .ico directory");
  }

  const groupBuf = Buffer.alloc(6 + count * 14);
  icoBuf.copy(groupBuf, 0, 0, 6);
  const icons = [];

  for (let i = 0; i < count; i++) {
    const srcOff = 6 + i * 16;
    const dstOff = 6 + i * 14;
    const bytesInRes = icoBuf.readUInt32LE(srcOff + 8);
    const imageOffset = icoBuf.readUInt32LE(srcOff + 12);
    if (bytesInRes === 0 || imageOffset < dirEnd || imageOffset + bytesInRes > icoBuf.length) {
      throw new Error(`Invalid .ico entry ${i}: offset=${imageOffset}, size=${bytesInRes}`);
    }
    const payload = icoBuf.subarray(imageOffset, imageOffset + bytesInRes);
    const isPng = payload.length >= 8 && payload.subarray(0, 8).equals(PNG_SIG);
    const isDib = payload.length >= 40 && payload.readUInt32LE(0) >= 40;
    if (!isPng && !isDib) {
      throw new Error(`Invalid .ico entry ${i}: payload is neither PNG nor DIB`);
    }
    icoBuf.copy(groupBuf, dstOff, srcOff, srcOff + 12);
    groupBuf.writeUInt16LE(i + 1, dstOff + 12);
    icons.push(payload);
  }

  return { groupBuf, icons };
}

function writeDirHeader(buf, offset, numIdEntries) {
  buf.fill(0, offset, offset + 16);
  buf.writeUInt16LE(numIdEntries, offset + 14);
  return offset + 16;
}

function writeDirEntry(buf, offset, id, valueOffset, isSubDir) {
  buf.writeUInt32LE(id >>> 0, offset);
  buf.writeUInt32LE((isSubDir ? (valueOffset | 0x80000000) : valueOffset) >>> 0, offset + 4);
  return offset + 8;
}

/**
 * Builds a complete PE .rsrc section containing RT_ICON (3) and RT_GROUP_ICON (14).
 * @param {number} sectionRVA
 * @param {Buffer[]} icons
 * @param {Buffer} groupBuf
 * @returns {Buffer}
 */
function buildRsrcSection(sectionRVA, icons, groupBuf) {
  const nIcons = icons.length;
  const totalLeaves = nIcons + 1;

  const rootOff = 0;
  const iconTypeDirOff = 32;
  const groupTypeDirOff = iconTypeDirOff + 16 + nIcons * 8;
  const langDirsOff = groupTypeDirOff + 24;
  const dataEntriesOff = langDirsOff + totalLeaves * 24;
  const payloadsOff = dataEntriesOff + totalLeaves * 16;

  const allPayloads = [...icons, groupBuf];
  let payloadCursor = payloadsOff;
  const payloadOffsets = [];
  for (const p of allPayloads) {
    payloadOffsets.push(payloadCursor);
    payloadCursor = alignUp(payloadCursor + p.length, 4);
  }
  assertU32(sectionRVA + payloadCursor, ".rsrc RVA range");

  const rsrc = Buffer.alloc(payloadCursor);

  // Level 1: Root -> RT_ICON (3), RT_GROUP_ICON (14) (sorted ascending by ID)
  let pos = writeDirHeader(rsrc, rootOff, 2);
  pos = writeDirEntry(rsrc, pos, RT_ICON, iconTypeDirOff, true);
  writeDirEntry(rsrc, pos, RT_GROUP_ICON, groupTypeDirOff, true);

  // Level 2a: RT_ICON -> 1 .. nIcons
  pos = writeDirHeader(rsrc, iconTypeDirOff, nIcons);
  for (let i = 0; i < nIcons; i++) {
    pos = writeDirEntry(rsrc, pos, i + 1, langDirsOff + i * 24, true);
  }

  // Level 2b: RT_GROUP_ICON -> 1
  pos = writeDirHeader(rsrc, groupTypeDirOff, 1);
  writeDirEntry(rsrc, pos, 1, langDirsOff + nIcons * 24, true);

  // Level 3 + IMAGE_RESOURCE_DATA_ENTRY + Payloads
  for (let i = 0; i < totalLeaves; i++) {
    const langOff = langDirsOff + i * 24;
    const dataEntryOff = dataEntriesOff + i * 16;
    const pOff = payloadOffsets[i];
    const p = allPayloads[i];

    const ePos = writeDirHeader(rsrc, langOff, 1);
    writeDirEntry(rsrc, ePos, LANG_EN_US, dataEntryOff, false);

    rsrc.writeUInt32LE((sectionRVA + pOff) >>> 0, dataEntryOff);
    rsrc.writeUInt32LE(p.length >>> 0, dataEntryOff + 4);
    p.copy(rsrc, pOff);
  }

  return rsrc;
}

/**
 * Embeds an .ico Buffer into a Windows PE32/PE32+ executable's .rsrc section.
 * Must be called BEFORE appending any vyom.conf EOF trailer.
 * @param {Buffer} exeBuf
 * @param {Buffer} icoBuf
 * @returns {Buffer}
 */
export function embedExeIcon(exeBuf, icoBuf) {
  if (!Buffer.isBuffer(exeBuf) || exeBuf.length < 0x40 || exeBuf.readUInt16LE(0) !== 0x5a4d) {
    throw new Error("Invalid Windows PE executable (missing MZ header)");
  }
  const peOff = exeBuf.readUInt32LE(0x3c);
  if (peOff + 24 > exeBuf.length || exeBuf.readUInt32LE(peOff) !== 0x00004550) {
    throw new Error("Invalid Windows PE executable (missing PE signature)");
  }

  const numSections = exeBuf.readUInt16LE(peOff + 6);
  const optHeaderSize = exeBuf.readUInt16LE(peOff + 20);
  if (numSections < 1) {
    throw new Error("Invalid Windows PE executable: no sections");
  }
  const optOff = peOff + 24;
  if (optOff + optHeaderSize + numSections * 40 > exeBuf.length) {
    throw new Error("Truncated PE optional header or section table");
  }

  const optMagic = exeBuf.readUInt16LE(optOff);
  if (optMagic !== 0x020b && optMagic !== 0x010b) {
    throw new Error(`Unsupported PE optional header magic: 0x${optMagic.toString(16)}`);
  }
  const isPe64 = optMagic === 0x020b;
  const dataDirBase = optOff + (isPe64 ? 112 : 96);
  if (optHeaderSize < (isPe64 ? 112 : 96) + 3 * 8) {
    throw new Error("PE optional header too small for Resource DataDirectory");
  }
  const numRvaAndSizes = exeBuf.readUInt32LE(dataDirBase - 4);
  if (numRvaAndSizes < 3) {
    throw new Error(`PE NumberOfRvaAndSizes (${numRvaAndSizes}) < 3`);
  }

  const sectionAlign = exeBuf.readUInt32LE(optOff + 32);
  const fileAlign = exeBuf.readUInt32LE(optOff + 36);
  if (!isPow2(sectionAlign) || !isPow2(fileAlign) || sectionAlign < fileAlign) {
    throw new Error(`Invalid PE alignment (section=${sectionAlign}, file=${fileAlign})`);
  }

  const sizeOfImageOff = optOff + 56;
  const sizeOfHeadersOff = optOff + 60;
  const sizeOfHeaders = exeBuf.readUInt32LE(sizeOfHeadersOff);
  const checkSumOff = optOff + 64;
  const rsrcDirOff = dataDirBase + 2 * 8;
  const secTableOff = optOff + optHeaderSize;

  const sections = [];
  for (let i = 0; i < numSections; i++) {
    const off = secTableOff + i * 40;
    const name = exeBuf.subarray(off, off + 8).toString("ascii").replace(/\0+$/, "");
    sections.push({
      off,
      name,
      virtualSize: exeBuf.readUInt32LE(off + 8),
      virtualAddress: exeBuf.readUInt32LE(off + 12),
      sizeOfRawData: exeBuf.readUInt32LE(off + 16),
      pointerToRawData: exeBuf.readUInt32LE(off + 20),
    });
  }

  const { groupBuf, icons } = parseIco(icoBuf);
  const out = Buffer.from(exeBuf);

  // Clear stale Authenticode Security DataDirectory[4] if present
  if (numRvaAndSizes >= 5 && optHeaderSize >= (isPe64 ? 112 : 96) + 5 * 8) {
    out.writeUInt32LE(0, dataDirBase + 4 * 8);
    out.writeUInt32LE(0, dataDirBase + 4 * 8 + 4);
  }

  const lastSec = sections[sections.length - 1];
  const rsrcIdx = sections.findIndex((s) => s.name === ".rsrc");
  const rsrcIsPhysicallyLast = rsrcIdx === sections.length - 1
    && sections[rsrcIdx].pointerToRawData >= sizeOfHeaders
    && sections[rsrcIdx].pointerToRawData <= out.length
    && sections.every((s, i) => i === rsrcIdx || s.pointerToRawData < sections[rsrcIdx].pointerToRawData);

  if (rsrcIsPhysicallyLast) {
    const sec = sections[rsrcIdx];
    const rsrcRaw = buildRsrcSection(sec.virtualAddress, icons, groupBuf);
    const paddedSize = alignUp(rsrcRaw.length, fileAlign);
    const newSizeOfImage = alignUp(sec.virtualAddress + rsrcRaw.length, sectionAlign);
    assertU32(sec.pointerToRawData + paddedSize, "PE file size");
    assertU32(newSizeOfImage, "SizeOfImage");

    const paddedRsrc = Buffer.alloc(paddedSize);
    rsrcRaw.copy(paddedRsrc);

    out.writeUInt32LE(rsrcRaw.length >>> 0, sec.off + 8);
    out.writeUInt32LE(paddedSize >>> 0, sec.off + 16);
    out.writeUInt32LE(sec.virtualAddress >>> 0, rsrcDirOff);
    out.writeUInt32LE(rsrcRaw.length >>> 0, rsrcDirOff + 4);
    out.writeUInt32LE(newSizeOfImage >>> 0, sizeOfImageOff);
    out.writeUInt32LE(0, checkSumOff);

    return Buffer.concat([out.subarray(0, sec.pointerToRawData), paddedRsrc]);
  }

  // Fallback when .rsrc is missing or followed by another section (e.g. .reloc): append new .rsrc
  const rawOffsets = sections.map((s) => s.pointerToRawData).filter((p) => p > 0);
  if (rawOffsets.length === 0) {
    throw new Error("Invalid Windows PE executable: no raw section data");
  }
  const firstRaw = Math.min(...rawOffsets);
  const newSecHeaderOff = secTableOff + numSections * 40;
  if (newSecHeaderOff + 40 > firstRaw) {
    throw new Error("Cannot append .rsrc section: no room in PE section header table");
  }

  const nextRVA = alignUp(lastSec.virtualAddress + Math.max(lastSec.virtualSize, lastSec.sizeOfRawData), sectionAlign);
  const nextRaw = alignUp(out.length, fileAlign);
  const rsrcRaw = buildRsrcSection(nextRVA, icons, groupBuf);
  const paddedSize = alignUp(rsrcRaw.length, fileAlign);
  const newSizeOfImage = alignUp(nextRVA + rsrcRaw.length, sectionAlign);
  assertU32(nextRaw + paddedSize, "PE file size");
  assertU32(newSizeOfImage, "SizeOfImage");

  const paddedRsrc = Buffer.alloc(paddedSize);
  rsrcRaw.copy(paddedRsrc);

  if (rsrcIdx !== -1) {
    out.fill(0, sections[rsrcIdx].off, sections[rsrcIdx].off + 8);
    out.write(".orsrc", sections[rsrcIdx].off, "ascii");
  }

  out.fill(0, newSecHeaderOff, newSecHeaderOff + 40);
  out.write(".rsrc", newSecHeaderOff, "ascii");
  out.writeUInt32LE(rsrcRaw.length >>> 0, newSecHeaderOff + 8);
  out.writeUInt32LE(nextRVA >>> 0, newSecHeaderOff + 12);
  out.writeUInt32LE(paddedSize >>> 0, newSecHeaderOff + 16);
  out.writeUInt32LE(nextRaw >>> 0, newSecHeaderOff + 20);
  out.writeUInt32LE(0x40000040, newSecHeaderOff + 36); // IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ

  out.writeUInt16LE(numSections + 1, peOff + 6);
  if (newSecHeaderOff + 40 > sizeOfHeaders) {
    const newSizeOfHeaders = alignUp(newSecHeaderOff + 40, fileAlign);
    if (newSizeOfHeaders > firstRaw) {
      throw new Error("Cannot expand PE SizeOfHeaders past first section");
    }
    out.writeUInt32LE(newSizeOfHeaders >>> 0, sizeOfHeadersOff);
  }
  out.writeUInt32LE(nextRVA >>> 0, rsrcDirOff);
  out.writeUInt32LE(rsrcRaw.length >>> 0, rsrcDirOff + 4);
  out.writeUInt32LE(newSizeOfImage >>> 0, sizeOfImageOff);
  out.writeUInt32LE(0, checkSumOff);

  const prePad = Buffer.alloc(nextRaw - out.length);
  return Buffer.concat([out, prePad, paddedRsrc]);
}
