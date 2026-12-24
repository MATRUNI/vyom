import zlib from "node:zlib";

const PNG_SIG = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);

/**
 * Hardened resource limits for PNG decoding, resizing, and encoding.
 * Frozen to prevent accidental runtime tampering.
 */
export const PNG_LIMITS = Object.freeze({
  maxInputBytes: 16 * 1024 * 1024,          // 16 MB max input PNG
  maxOutputBytes: 16 * 1024 * 1024,         // 16 MB max encoded PNG
  maxDimension: 4096,                       // 4096px max width or height
  maxPixels: 16 * 1024 * 1024,              // 16 MP max (~64 MB RGBA)
  maxIntermediatePixels: 16 * 1024 * 1024,  // 16 MP max intermediate Float32 buffer
  maxChunks: 10000,                         // DoS guard against chunk-flooded PNGs
});

// Precomputed sRGB <-> linear-light LUTs for artifact-free alpha & color blending
const SRGB_TO_LINEAR = new Float32Array(256);
for (let i = 0; i < 256; i++) {
  const s = i / 255;
  SRGB_TO_LINEAR[i] = s <= 0.04045 ? s / 12.92 : Math.pow((s + 0.055) / 1.055, 2.4);
}

function linearToSrgbByte(lin) {
  if (lin <= 0) return 0;
  if (lin >= 1) return 255;
  const s = lin <= 0.0031308 ? lin * 12.92 : 1.055 * Math.pow(lin, 1 / 2.4) - 0.055;
  return s <= 0 ? 0 : s >= 1 ? 255 : Math.round(s * 255);
}

function crc32(buf, init = 0) {
  if (!Buffer.isBuffer(buf)) throw new TypeError("crc32 expects a Buffer");
  if (typeof zlib.crc32 === "function") return zlib.crc32(buf, init >>> 0) >>> 0;
  let c = (init >>> 0) ^ 0xffffffff;
  for (let i = 0; i < buf.length; i++) {
    c ^= buf[i];
    for (let k = 0; k < 8; k++) c = (c >>> 1) ^ (c & 1 ? 0xedb88320 : 0);
  }
  return (c ^ 0xffffffff) >>> 0;
}

function makeChunk(type, data) {
  if (typeof type !== "string" || type.length !== 4) {
    throw new TypeError("PNG chunk type must be a 4-character ASCII string");
  }
  if (!Buffer.isBuffer(data)) {
    throw new TypeError("PNG chunk data must be a Buffer");
  }
  const len = Buffer.allocUnsafe(4);
  len.writeUInt32BE(data.length, 0);
  const typeBuf = Buffer.from(type, "ascii");
  const crcVal = crc32(data, crc32(typeBuf));
  const crcBuf = Buffer.allocUnsafe(4);
  crcBuf.writeUInt32BE(crcVal, 0);
  return Buffer.concat([len, typeBuf, data, crcBuf]);
}

function paeth(a, b, c) {
  const p = a + b - c;
  const pa = Math.abs(p - a);
  const pb = Math.abs(p - b);
  const pc = Math.abs(p - c);
  if (pa <= pb && pa <= pc) return a;
  return pb <= pc ? b : c;
}

function validateDimensions(width, height, label = "PNG") {
  if (!Number.isInteger(width) || !Number.isInteger(height) || width <= 0 || height <= 0) {
    throw new RangeError(`${label} dimensions must be positive integers (got ${width}x${height})`);
  }
  if (width > PNG_LIMITS.maxDimension || height > PNG_LIMITS.maxDimension) {
    throw new RangeError(`${label} dimensions ${width}x${height} exceed max ${PNG_LIMITS.maxDimension}`);
  }
  if (width * height > PNG_LIMITS.maxPixels) {
    throw new RangeError(`${label} pixel count ${width * height} exceeds max ${PNG_LIMITS.maxPixels}`);
  }
}

function scaleGraySample(val, bitDepth) {
  if (bitDepth === 8) return val;
  if (bitDepth === 4) return val * 17;
  if (bitDepth === 2) return val * 85;
  if (bitDepth === 1) return val ? 255 : 0;
  throw new Error(`Unsupported bit depth: ${bitDepth}`);
}

function unpackSample(row, pixelIndex, bitDepth) {
  if (bitDepth === 8) return row[pixelIndex];
  if (bitDepth === 4) {
    const byte = row[pixelIndex >> 1];
    return (pixelIndex & 1) === 0 ? (byte >> 4) & 0x0f : byte & 0x0f;
  }
  if (bitDepth === 2) {
    const byte = row[pixelIndex >> 2];
    const shift = 6 - ((pixelIndex & 3) * 2);
    return (byte >> shift) & 0x03;
  }
  if (bitDepth === 1) {
    const byte = row[pixelIndex >> 3];
    const shift = 7 - (pixelIndex & 7);
    return (byte >> shift) & 0x01;
  }
  throw new Error(`Unsupported bit depth: ${bitDepth}`);
}

/**
 * Strictly parses and decodes a static 1/2/4/8-bit PNG buffer into RGBA.
 * Metadata chunks (sRGB, gAMA, iCCP, eXIf, tEXt) are CRC-verified and discarded.
 * Rejects malformed chunks, CRC mismatches, Adam7 interlacing, 16-bit samples, APNG, and decompression bombs.
 *
 * @param {Buffer} buf - Raw PNG file bytes.
 * @returns {{ width: number, height: number, rgba: Buffer }}
 */
export function decodePng(buf) {
  if (!Buffer.isBuffer(buf)) {
    throw new TypeError("decodePng expects a Buffer");
  }
  if (buf.length > PNG_LIMITS.maxInputBytes) {
    throw new RangeError(`PNG input (${buf.length} bytes) exceeds max ${PNG_LIMITS.maxInputBytes}`);
  }
  if (buf.length < 33 || !buf.subarray(0, 8).equals(PNG_SIG)) {
    throw new Error("Invalid PNG signature or truncated header");
  }

  let pos = 8;
  let chunkCount = 0;
  let width = 0;
  let height = 0;
  let bitDepth = 0;
  let colorType = 0;
  let seenIhdr = false;
  let seenPlte = false;
  let seenTrns = false;
  let seenIdat = false;
  let idatEnded = false;
  let seenIend = false;

  const idats = [];
  let plte = null;
  let plteCount = 0;
  let trns = null;
  let totalIdatBytes = 0;

  while (pos < buf.length) {
    if (seenIend) {
      throw new Error("Malformed PNG: trailing data after IEND chunk");
    }
    if (++chunkCount > PNG_LIMITS.maxChunks) {
      throw new RangeError(`PNG chunk count exceeds max ${PNG_LIMITS.maxChunks}`);
    }
    if (pos + 12 > buf.length) {
      throw new Error("Malformed PNG: truncated chunk header");
    }

    const len = buf.readUInt32BE(pos);
    const typeBuf = buf.subarray(pos + 4, pos + 8);
    for (let i = 0; i < 4; i++) {
      const ch = typeBuf[i];
      if (!((ch >= 65 && ch <= 90) || (ch >= 97 && ch <= 122))) {
        throw new Error("Malformed PNG: chunk type must contain ASCII letters only");
      }
    }
    // PNG spec: bit 5 of byte 2 (reserved bit) MUST be 0 (uppercase A-Z)
    if ((typeBuf[2] & 0x20) !== 0) {
      throw new Error(`Malformed PNG: invalid reserved bit in chunk type ${typeBuf.toString("ascii")}`);
    }

    const type = typeBuf.toString("ascii");
    const dataStart = pos + 8;
    const dataEnd = dataStart + len;
    if (dataEnd + 4 > buf.length) {
      throw new Error(`Malformed PNG: chunk ${type} extends past EOF`);
    }

    const expectedCrc = buf.readUInt32BE(dataEnd);
    const actualCrc = crc32(buf.subarray(pos + 4, dataEnd));
    if (actualCrc !== expectedCrc) {
      throw new Error(`CRC mismatch in PNG chunk ${type}`);
    }

    const data = buf.subarray(dataStart, dataEnd);
    if (!seenIhdr && type !== "IHDR") {
      throw new Error(`Malformed PNG: first chunk must be IHDR, got ${type}`);
    }

    if (type === "IHDR") {
      if (seenIhdr) throw new Error("Malformed PNG: duplicate IHDR chunk");
      if (len !== 13) throw new Error(`Malformed PNG: invalid IHDR length ${len}`);
      width = data.readUInt32BE(0);
      height = data.readUInt32BE(4);
      bitDepth = data[8];
      colorType = data[9];
      const compression = data[10];
      const filterMethod = data[11];
      const interlace = data[12];

      validateDimensions(width, height, "IHDR");
      if (compression !== 0) throw new Error(`Unsupported PNG compression method: ${compression}`);
      if (filterMethod !== 0) throw new Error(`Unsupported PNG filter method: ${filterMethod}`);
      if (interlace === 1) throw new Error("Unsupported interlaced PNG (Adam7)");
      if (interlace !== 0) throw new Error(`Invalid PNG interlace method: ${interlace}`);

      const allowedDepths = {
        0: [1, 2, 4, 8],
        2: [8],
        3: [1, 2, 4, 8],
        4: [8],
        6: [8],
      }[colorType];
      if (!allowedDepths) throw new Error(`Unsupported or invalid PNG color type: ${colorType}`);
      if (!allowedDepths.includes(bitDepth)) {
        throw new Error(`Unsupported bit depth ${bitDepth} for color type ${colorType}`);
      }
      seenIhdr = true;
    } else if (type === "PLTE") {
      if (seenPlte) throw new Error("Malformed PNG: duplicate PLTE chunk");
      if (seenIdat) throw new Error("Malformed PNG: PLTE must appear before IDAT");
      if (seenTrns) throw new Error("Malformed PNG: PLTE must appear before tRNS");
      if (colorType === 0 || colorType === 4) {
        throw new Error(`Malformed PNG: PLTE forbidden for color type ${colorType}`);
      }
      if (len === 0 || len % 3 !== 0 || len > 256 * 3) {
        throw new Error(`Malformed PNG: invalid PLTE length ${len}`);
      }
      plteCount = len / 3;
      if (colorType === 3 && plteCount > (1 << bitDepth)) {
        throw new Error(`Malformed PNG: PLTE has ${plteCount} entries, max ${1 << bitDepth} for ${bitDepth}-bit indexed`);
      }
      plte = data;
      seenPlte = true;
    } else if (type === "tRNS") {
      if (seenTrns) throw new Error("Malformed PNG: duplicate tRNS chunk");
      if (seenIdat) throw new Error("Malformed PNG: tRNS must appear before IDAT");
      if (colorType === 4 || colorType === 6) {
        throw new Error(`Malformed PNG: tRNS forbidden for color type ${colorType}`);
      }
      if (colorType === 0) {
        if (len !== 2) throw new Error(`Malformed PNG: grayscale tRNS length must be 2, got ${len}`);
        const maxSample = (1 << bitDepth) - 1;
        if (data.readUInt16BE(0) > maxSample) {
          throw new Error(`Malformed PNG: grayscale tRNS sample ${data.readUInt16BE(0)} exceeds max ${maxSample}`);
        }
      } else if (colorType === 2) {
        if (len !== 6) throw new Error(`Malformed PNG: RGB tRNS length must be 6, got ${len}`);
        const maxSample = (1 << bitDepth) - 1;
        if (data.readUInt16BE(0) > maxSample || data.readUInt16BE(2) > maxSample || data.readUInt16BE(4) > maxSample) {
          throw new Error(`Malformed PNG: RGB tRNS sample exceeds max ${maxSample}`);
        }
      } else if (colorType === 3) {
        if (!seenPlte) throw new Error("Malformed PNG: tRNS must appear after PLTE");
        if (len === 0 || len > plteCount) {
          throw new Error(`Malformed PNG: tRNS length ${len} exceeds palette size ${plteCount}`);
        }
      }
      trns = data;
      seenTrns = true;
    } else if (type === "IDAT") {
      if (idatEnded) throw new Error("Malformed PNG: IDAT chunks must be contiguous");
      if (colorType === 3 && !seenPlte) {
        throw new Error("Malformed PNG: indexed-color PNG missing PLTE before IDAT");
      }
      seenIdat = true;
      totalIdatBytes += len;
      if (totalIdatBytes > PNG_LIMITS.maxInputBytes) {
        throw new RangeError("Compressed IDAT exceeds size limit");
      }
      idats.push(data);
    } else if (type === "IEND") {
      if (len !== 0) throw new Error(`Malformed PNG: IEND length must be 0, got ${len}`);
      if (!seenIdat) throw new Error("Malformed PNG: missing IDAT chunk before IEND");
      seenIend = true;
    } else if (type === "acTL") {
      throw new Error("Unsupported animated PNG (APNG)");
    } else {
      if (seenIdat) idatEnded = true;
      const isCritical = (typeBuf[0] & 0x20) === 0;
      if (isCritical) {
        throw new Error(`Unsupported critical PNG chunk: ${type}`);
      }
    }

    pos = dataEnd + 4;
  }

  if (!seenIhdr || !seenIdat || !seenIend) {
    throw new Error("Malformed PNG: missing required IHDR, IDAT, or IEND chunk");
  }

  const samplesMap = { 0: 1, 2: 3, 3: 1, 4: 2, 6: 4 };
  const samplesPerPixel = samplesMap[colorType];
  const stride = Math.ceil((width * samplesPerPixel * bitDepth) / 8);
  const expectedRawSize = height * (stride + 1);
  if (!Number.isSafeInteger(expectedRawSize) || expectedRawSize <= 0) {
    throw new RangeError("PNG decompressed buffer size overflow");
  }

  const compressed = idats.length === 1 ? idats[0] : Buffer.concat(idats, totalIdatBytes);
  const { buffer: raw, engine } = zlib.inflateSync(compressed, {
    info: true,
    maxOutputLength: expectedRawSize,
  });
  if (engine.bytesWritten !== compressed.length) {
    throw new Error("Malformed PNG: unexpected trailing data after zlib stream");
  }
  if (raw.length !== expectedRawSize) {
    throw new Error(`Malformed PNG: decompressed length ${raw.length} != expected ${expectedRawSize}`);
  }

  const filterBpp = Math.max(1, Math.ceil((samplesPerPixel * bitDepth) / 8));
  const recon = Buffer.allocUnsafe(height * stride);
  for (let y = 0; y < height; y++) {
    const filter = raw[y * (stride + 1)];
    if (filter > 4) {
      throw new Error(`Invalid PNG scanline filter type ${filter} at row ${y}`);
    }
    const rowIn = y * (stride + 1) + 1;
    const rowOut = y * stride;
    const prevOut = (y - 1) * stride;

    for (let x = 0; x < stride; x++) {
      const val = raw[rowIn + x];
      const a = x >= filterBpp ? recon[rowOut + x - filterBpp] : 0;
      const b = y > 0 ? recon[prevOut + x] : 0;
      const c = (x >= filterBpp && y > 0) ? recon[prevOut + x - filterBpp] : 0;
      let out = val;
      if (filter === 1) out = (val + a) & 0xff;
      else if (filter === 2) out = (val + b) & 0xff;
      else if (filter === 3) out = (val + ((a + b) >> 1)) & 0xff;
      else if (filter === 4) out = (val + paeth(a, b, c)) & 0xff;
      recon[rowOut + x] = out;
    }
  }

  const trnsGray = (colorType === 0 && trns) ? trns.readUInt16BE(0) : -1;
  const trnsR = (colorType === 2 && trns) ? trns.readUInt16BE(0) : -1;
  const trnsG = (colorType === 2 && trns) ? trns.readUInt16BE(2) : -1;
  const trnsB = (colorType === 2 && trns) ? trns.readUInt16BE(4) : -1;

  const rgba = Buffer.allocUnsafe(width * height * 4);
  for (let y = 0; y < height; y++) {
    const row = recon.subarray(y * stride, (y + 1) * stride);
    let outPos = y * width * 4;
    for (let x = 0; x < width; x++) {
      if (colorType === 6) {
        const si = x * 4;
        rgba[outPos++] = row[si];
        rgba[outPos++] = row[si + 1];
        rgba[outPos++] = row[si + 2];
        rgba[outPos++] = row[si + 3];
      } else if (colorType === 2) {
        const si = x * 3;
        const r = row[si], g = row[si + 1], b = row[si + 2];
        rgba[outPos++] = r;
        rgba[outPos++] = g;
        rgba[outPos++] = b;
        rgba[outPos++] = (r === trnsR && g === trnsG && b === trnsB) ? 0 : 255;
      } else if (colorType === 4) {
        const si = x * 2;
        const g = row[si];
        rgba[outPos++] = g;
        rgba[outPos++] = g;
        rgba[outPos++] = g;
        rgba[outPos++] = row[si + 1];
      } else if (colorType === 0) {
        const rawSample = unpackSample(row, x, bitDepth);
        const g = scaleGraySample(rawSample, bitDepth);
        rgba[outPos++] = g;
        rgba[outPos++] = g;
        rgba[outPos++] = g;
        rgba[outPos++] = (rawSample === trnsGray) ? 0 : 255;
      } else if (colorType === 3) {
        const idx = unpackSample(row, x, bitDepth);
        if (idx >= plteCount) {
          throw new RangeError(`PNG palette index ${idx} out of range (palette size ${plteCount})`);
        }
        rgba[outPos++] = plte[idx * 3];
        rgba[outPos++] = plte[idx * 3 + 1];
        rgba[outPos++] = plte[idx * 3 + 2];
        rgba[outPos++] = (trns && idx < trns.length) ? trns[idx] : 255;
      }
    }
  }
  return { width, height, rgba };
}

function sinc(x) {
  if (x === 0) return 1;
  const px = Math.PI * x;
  return Math.sin(px) / px;
}

function lanczos3(x) {
  const ax = Math.abs(x);
  if (ax >= 3) return 0;
  return sinc(x) * sinc(x / 3);
}

function clampByte(v) {
  return v <= 0 ? 0 : v >= 255 ? 255 : Math.round(v);
}

function writeLinearPremulPixel(out, di, pr, pg, pb, pa) {
  const alpha = Math.max(0, Math.min(1, pa));
  if (alpha > 1e-5) {
    const invA = 1 / alpha;
    out[di]     = linearToSrgbByte(pr * invA);
    out[di + 1] = linearToSrgbByte(pg * invA);
    out[di + 2] = linearToSrgbByte(pb * invA);
    out[di + 3] = clampByte(alpha * 255);
  }
}

function build1DWeights(srcLen, dstLen, filterMode) {
  const useLanczos = filterMode === "lanczos3" || (filterMode === "auto" && dstLen > srcLen);
  const taps = new Array(dstLen);

  if (useLanczos) {
    const scale = dstLen < srcLen ? dstLen / srcLen : 1;
    const support = 3 / scale;
    for (let d = 0; d < dstLen; d++) {
      const center = ((d + 0.5) * srcLen) / dstLen - 0.5;
      const start = Math.max(0, Math.ceil(center - support));
      const end = Math.min(srcLen - 1, Math.floor(center + support));
      const weights = new Float32Array(end - start + 1);
      let wSum = 0;
      for (let s = start; s <= end; s++) {
        const w = lanczos3((s - center) * scale);
        weights[s - start] = w;
        wSum += w;
      }
      if (wSum > 0) for (let k = 0; k < weights.length; k++) weights[k] /= wSum;
      taps[d] = { start, weights };
    }
  } else if (dstLen < srcLen) {
    const scale = srcLen / dstLen;
    for (let d = 0; d < dstLen; d++) {
      const s0 = d * scale;
      const s1 = Math.min(srcLen, (d + 1) * scale);
      const start = Math.floor(s0);
      const end = Math.min(srcLen - 1, Math.floor(s1 - 1e-6));
      const weights = new Float32Array(end - start + 1);
      let wSum = 0;
      for (let s = start; s <= end; s++) {
        const w = Math.min(s + 1, s1) - Math.max(s, s0);
        weights[s - start] = w;
        wSum += w;
      }
      if (wSum > 0) for (let k = 0; k < weights.length; k++) weights[k] /= wSum;
      taps[d] = { start, weights };
    }
  } else {
    for (let d = 0; d < dstLen; d++) {
      const s = ((d + 0.5) * srcLen) / dstLen - 0.5;
      const s0 = Math.max(0, Math.floor(s));
      const s1 = Math.min(srcLen - 1, s0 + 1);
      const f = Math.max(0, Math.min(1, s - s0));
      const weights = s0 === s1 ? new Float32Array([1]) : new Float32Array([1 - f, f]);
      taps[d] = { start: s0, weights };
    }
  }
  return taps;
}

function resizeExactLinearPremul(srcW, srcH, rgba, dstW, dstH, filterMode) {
  // Pass 1: Horizontal resize in linear-light premultiplied Float32Array (dstW * srcH * 4)
  const horiz = new Float32Array(dstW * srcH * 4);
  if (dstW === srcW) {
    for (let i = 0; i < srcW * srcH * 4; i += 4) {
      const af = rgba[i + 3] / 255;
      horiz[i]     = SRGB_TO_LINEAR[rgba[i]] * af;
      horiz[i + 1] = SRGB_TO_LINEAR[rgba[i + 1]] * af;
      horiz[i + 2] = SRGB_TO_LINEAR[rgba[i + 2]] * af;
      horiz[i + 3] = af;
    }
  } else {
    const xTaps = build1DWeights(srcW, dstW, filterMode);
    for (let y = 0; y < srcH; y++) {
      const rowIn = y * srcW * 4;
      const rowOut = y * dstW * 4;
      for (let dx = 0; dx < dstW; dx++) {
        const { start, weights } = xTaps[dx];
        let r = 0, g = 0, b = 0, a = 0;
        for (let k = 0; k < weights.length; k++) {
          const w = weights[k];
          const si = rowIn + (start + k) * 4;
          const af = rgba[si + 3] / 255;
          r += SRGB_TO_LINEAR[rgba[si]] * af * w;
          g += SRGB_TO_LINEAR[rgba[si + 1]] * af * w;
          b += SRGB_TO_LINEAR[rgba[si + 2]] * af * w;
          a += af * w;
        }
        const di = rowOut + dx * 4;
        horiz[di] = r; horiz[di + 1] = g; horiz[di + 2] = b; horiz[di + 3] = a;
      }
    }
  }

  // Pass 2: Vertical resize into sRGB RGBA Buffer
  const out = Buffer.alloc(dstW * dstH * 4);
  if (dstH === srcH) {
    for (let i = 0; i < dstW * dstH * 4; i += 4) {
      writeLinearPremulPixel(out, i, horiz[i], horiz[i + 1], horiz[i + 2], horiz[i + 3]);
    }
  } else {
    const yTaps = build1DWeights(srcH, dstH, filterMode);
    for (let dy = 0; dy < dstH; dy++) {
      const { start, weights } = yTaps[dy];
      for (let dx = 0; dx < dstW; dx++) {
        let r = 0, g = 0, b = 0, a = 0;
        for (let k = 0; k < weights.length; k++) {
          const w = weights[k];
          const si = ((start + k) * dstW + dx) * 4;
          r += horiz[si] * w;
          g += horiz[si + 1] * w;
          b += horiz[si + 2] * w;
          a += horiz[si + 3] * w;
        }
        writeLinearPremulPixel(out, (dy * dstW + dx) * 4, r, g, b, a);
      }
    }
  }
  return out;
}

/**
 * Resizes an RGBA image using separable linear-light premultiplied-alpha filtering.
 *
 * @param {{ width: number, height: number, rgba: Buffer }} src
 * @param {number} dstW
 * @param {number} dstH
 * @param {{ fit?: "exact" | "contain", filter?: "auto" | "lanczos3" | "bilinear" }} [options]
 * @returns {Buffer} Resized RGBA pixel buffer of length dstW * dstH * 4.
 */
export function resizeRgba(src, dstW, dstH, options = {}) {
  if (!src || typeof src !== "object") {
    throw new TypeError("resizeRgba expects a { width, height, rgba } object");
  }
  validateDimensions(src.width, src.height, "Source");
  validateDimensions(dstW, dstH, "Target");
  if (!Buffer.isBuffer(src.rgba) || src.rgba.length !== src.width * src.height * 4) {
    throw new TypeError("Source rgba must be a Buffer of length width * height * 4");
  }

  const fit = options.fit || "exact";
  const filter = options.filter || "auto";
  if (fit !== "exact" && fit !== "contain") {
    throw new RangeError(`Unsupported resize fit mode: ${fit}`);
  }
  if (filter !== "auto" && filter !== "lanczos3" && filter !== "bilinear") {
    throw new RangeError(`Unsupported resize filter: ${filter}`);
  }

  const { width: srcW, height: srcH, rgba } = src;
  if (srcW === dstW && srcH === dstH) {
    return Buffer.from(rgba);
  }

  if (fit === "exact") {
    return resizeExactLinearPremul(srcW, srcH, rgba, dstW, dstH, filter);
  }

  // "contain": preserve aspect ratio and center on a transparent canvas
  const scale = Math.min(dstW / srcW, dstH / srcH);
  const fitW = Math.max(1, Math.round(srcW * scale));
  const fitH = Math.max(1, Math.round(srcH * scale));
  const inner = (fitW === srcW && fitH === srcH)
    ? rgba
    : resizeExactLinearPremul(srcW, srcH, rgba, fitW, fitH, filter);

  if (fitW === dstW && fitH === dstH) return (inner === rgba) ? Buffer.from(rgba) : inner;

  const canvas = Buffer.alloc(dstW * dstH * 4);
  const offX = Math.floor((dstW - fitW) / 2);
  const offY = Math.floor((dstH - fitH) / 2);
  for (let y = 0; y < fitH; y++) {
    const srcStart = y * fitW * 4;
    const dstStart = ((offY + y) * dstW + offX) * 4;
    inner.copy(canvas, dstStart, srcStart, srcStart + fitW * 4);
  }
  return canvas;
}

/**
 * Encodes a raw 8-bit RGBA pixel buffer into a valid PNG buffer.
 *
 * @param {number} width
 * @param {number} height
 * @param {Buffer} rgba - Buffer of length width * height * 4.
 * @param {{ level?: number }} [options] - Zlib compression level (0-9, default 6).
 * @returns {Buffer}
 */
export function encodePng(width, height, rgba, options = {}) {
  validateDimensions(width, height, "encodePng");
  if (!Buffer.isBuffer(rgba) || rgba.length !== width * height * 4) {
    throw new TypeError("encodePng expects rgba Buffer of length width * height * 4");
  }
  const level = options.level ?? 6;
  if (!Number.isInteger(level) || level < 0 || level > 9) {
    throw new RangeError(`Compression level must be integer 0..9 (got ${level})`);
  }

  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(width, 0);
  ihdr.writeUInt32BE(height, 4);
  ihdr[8] = 8;  // bit depth
  ihdr[9] = 6;  // RGBA
  ihdr[10] = 0; // compression
  ihdr[11] = 0; // filter
  ihdr[12] = 0; // interlace

  const stride = width * 4;
  const raw = Buffer.allocUnsafe(height * (stride + 1));
  for (let y = 0; y < height; y++) {
    const rowOut = y * (stride + 1);
    raw[rowOut] = 1; // Sub filter
    const rowIn = y * stride;
    for (let x = 0; x < stride; x++) {
      const left = x >= 4 ? rgba[rowIn + x - 4] : 0;
      raw[rowOut + 1 + x] = (rgba[rowIn + x] - left) & 0xff;
    }
  }

  const idat = zlib.deflateSync(raw, { level });
  const out = Buffer.concat([
    PNG_SIG,
    makeChunk("IHDR", ihdr),
    makeChunk("IDAT", idat),
    makeChunk("IEND", Buffer.alloc(0)),
  ]);
  if (out.length > PNG_LIMITS.maxOutputBytes) {
    throw new RangeError(`Encoded PNG (${out.length} bytes) exceeds maxOutputBytes ${PNG_LIMITS.maxOutputBytes}`);
  }
  return out;
}

/**
 * Decodes, resizes, and re-encodes a PNG buffer in pure Node.js.
 *
 * @param {Buffer} pngBuf
 * @param {number} targetW
 * @param {number} [targetH=targetW]
 * @param {{ fit?: "exact" | "contain", filter?: "auto" | "lanczos3" | "bilinear", level?: number }} [options]
 * @returns {Buffer}
 */
export function resizePngPureJs(pngBuf, targetW, targetH = targetW, options = {}) {
  if (!Buffer.isBuffer(pngBuf)) {
    throw new TypeError("resizePngPureJs expects a Buffer");
  }
  validateDimensions(targetW, targetH, "Target");
  const decoded = decodePng(pngBuf);
  if (decoded.width === targetW && decoded.height === targetH) {
    return Buffer.from(pngBuf);
  }
  const resized = resizeRgba(decoded, targetW, targetH, options);
  return encodePng(targetW, targetH, resized, options);
}
