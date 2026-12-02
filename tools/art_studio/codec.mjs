/* SPDX-License-Identifier: Apache-2.0 */
// Largest store any firmware reports (one 16 KB bank since 1.0.57; 8,176 B before).
export const capacity = 16368;
export const fullHeight = 176;
export const slots = [
  { name: '상단 배너', width: 124, height: 28 },
  { name: '메인 배경', width: 320, height: 148 },
  ...Array.from({length: 4}, (_, i) => ({ name: '스위치 ' + (i + 1), width: 80, height: 148 }))
];
export const le = n => [n & 255, n >> 8 & 255];
export const word = (bytes, i) => bytes[i] | bytes[i + 1] << 8;
export const u14 = n => [n & 127, n >> 7 & 127];
export function hash(bytes) {
  let h = 2166136261;
  for (const byte of bytes) h = Math.imul(h ^ byte, 16777619);
  return Array.from({length: 5}, (_, i) => h >>> (i * 7) & 127);
}
export function packMidi(bytes) {
  const result = [];
  for (let i = 0; i < bytes.length; i += 7) {
    const mask = result.length;
    result.push(0);
    for (let j = 0; j < 7 && i + j < bytes.length; j++) {
      result[mask] |= (bytes[i + j] >> 7) << j;
      result.push(bytes[i + j] & 127);
    }
  }
  return result;
}
export function unpackMidi(bytes, size) {
  const result = new Uint8Array(size);
  if (bytes.length !== size + Math.ceil(size / 7)) throw Error('전송 데이터 길이 오류');
  let at = 0;
  for (let i = 0; i < size;) {
    const mask = bytes[at++];
    for (let j = 0; j < 7 && i < size; j++) result[i++] = bytes[at++] | ((mask >> j & 1) << 7);
  }
  return result;
}
function rgb565(r, g, b) { return (r >> 3) << 11 | (g >> 2) << 5 | b >> 3; }
export function rgb(c) {
  return [Math.floor((c >> 11) * 255 / 31), Math.floor((c >> 5 & 63) * 255 / 63), Math.floor((c & 31) * 255 / 31)];
}
function makePalette(histogram, limit) {
  // Weighted median cut in panel colour space.
  let buckets = [[...histogram].map(([key, count]) => ({rgb: rgb(key), count}))];
  while (buckets.length < limit) {
    let best = null;
    for (const [i, bucket] of buckets.entries()) {
      if (bucket.length < 2) continue;
      const lo = [255,255,255], hi = [0,0,0];
      let weight = 0;
      for (const c of bucket) {
        weight += c.count;
        for (let k = 0; k < 3; k++) {
          lo[k] = Math.min(lo[k], c.rgb[k]);
          hi[k] = Math.max(hi[k], c.rgb[k]);
        }
      }
      for (let k = 0; k < 3; k++) {
        const score = (hi[k] - lo[k]) * Math.sqrt(weight);
        if (!best || score > best.score) best = {i, k, score, weight};
      }
    }
    if (!best) break;
    const {i, k, weight} = best;
    const bucket = buckets[i].sort((a,b) => a.rgb[k] - b.rgb[k]);
    let n = 0, split = 0;
    do { n += bucket[split++].count; } while (split < bucket.length - 1 && n < weight / 2);
    buckets.splice(i, 1, bucket.slice(0,split), bucket.slice(split));
  }
  return buckets.map(bucket => {
    let r = 0, g = 0, b = 0, count = 0;
    for (const c of bucket) {
      r += c.rgb[0] * c.count;
      g += c.rgb[1] * c.count;
      b += c.rgb[2] * c.count;
      count += c.count;
    }
    return rgb565(Math.round(r/count), Math.round(g/count), Math.round(b/count));
  });
}
export function compress(bytes) {
  const output = [];
  const repeat = i => {
    let n = 1;
    while (n < 128 && i + n < bytes.length && bytes[i + n] === bytes[i]) n++;
    return n;
  };
  for (let i = 0; i < bytes.length;) {
    const n = repeat(i);
    if (n >= 3) {
      output.push(127 + n, bytes[i]);
      i += n;
    } else {
      const start = i++;
      while (i - start < 128 && i < bytes.length && repeat(i) < 3) i++;
      output.push(i - start - 1, ...bytes.subarray(start, i));
    }
  }
  return output;
}
export function compressLz(bytes) {
  const output = [], literals = [];
  const heads = new Int32Array(4096).fill(-1);
  const previous = new Int32Array(bytes.length);
  const key = i => (bytes[i] * 251 ^ bytes[i+1] * 29 ^ bytes[i+2]) & 4095;
  const flush = () => {
    if (literals.length) output.push(literals.length - 1, ...literals.splice(0));
  };
  for (let i = 0; i < bytes.length;) {
    let run = 1;
    while (run < 66 && i + run < bytes.length && bytes[i+run] === bytes[i]) run++;
    let best = run >= 3 ? run : 0, distance = 0;
    const limit = Math.min(34, bytes.length - i);
    if (limit >= 3 && best < limit) {
      let attempts = 24;
      for (let p = heads[key(i)]; p >= 0 && i-p <= 512 && attempts--; p = previous[p]) {
        let n = 0;
        while (n < limit && bytes[p+n] === bytes[i+n]) n++;
        if (n >= 3 && n > best) {
          best = n;
          distance = i - p;
          if (n === limit) break;
        }
      }
    }
    if (best) {
      flush();
      if (distance) output.push(192 + (((distance-1) >> 8) << 5) + best-3, (distance-1) & 255);
      else output.push(128 + best-3, bytes[i]);
    } else {
      literals.push(bytes[i]);
      if (literals.length === 128) flush();
    }
    const next = i + (best || 1);
    while (i < next) {
      if (i+2 < bytes.length) {
        const k = key(i);
        previous[i] = heads[k];
        heads[k] = i;
      }
      i++;
    }
  }
  flush();
  return output;
}
export function decompress(bytes, size, lz = false) {
  const result = new Uint8Array(size);
  let i = 0, at = 0;
  while (i < bytes.length) {
    const head = bytes[i++], backref = lz && head >= 192, repeat = head >= 128;
    const n = backref ? (head & 31) + 3 : lz && repeat ? (head & 63) + 3 : (head & 127) + 1;
    if (at + n > size || i + (repeat ? 1 : n) > bytes.length) throw Error('압축 데이터 오류');
    if (backref) {
      const distance = 1 + ((head & 32) << 3) + bytes[i++];
      if (distance > at) throw Error('압축 참조 위치 오류');
      for (let j = 0; j < n; j++) result[at+j] = result[at+j-distance];
    } else if (repeat) result.fill(bytes[i++], at, at + n);
    else { result.set(bytes.subarray(i, i + n), at); i += n; }
    at += n;
  }
  if (at !== size) throw Error('이미지 길이 오류');
  return result;
}
export function encodeAsset(width, height, frames, colors, format = 2) {
  const histogram = new Map();
  const scaled = frames.map(({rgba}) => {
    const frame = new Uint16Array(width * height);
    for (let i = 0; i < frame.length; i++) {
      const c = rgb565(rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]);
      frame[i] = c;
      histogram.set(c, (histogram.get(c) || 0) + 1);
    }
    return frame;
  });
  const palette = makePalette(histogram, colors);
  const paletteRgb = palette.map(rgb);
  const lookup = new Map();
  for (const c of histogram.keys()) {
    const [r,g,b] = rgb(c);
    let best = Infinity, index = 0;
    for (const [i, [pr,pg,pb]] of paletteRgb.entries()) {
      const distance = 2 * (r-pr)**2 + 4 * (g-pg)**2 + (b-pb)**2;
      if (distance < best) { best = distance; index = i; }
    }
    lookup.set(c, index);
  }
  const bits = format < 2 ? 4 : Math.max(2, Math.ceil(Math.log2(palette.length)));
  const raw = scaled.map(f => {
    const packed = new Uint8Array(Math.ceil(f.length * bits / 8));
    for (let i = 0; i < f.length; i++) {
      const offset = i * bits, byte = offset >> 3, shift = 8 - bits - (offset & 7);
      const index = lookup.get(f[i]);
      if (shift >= 0) packed[byte] |= index << shift;
      else {
        packed[byte] |= index >> -shift;
        packed[byte+1] |= index << (8 + shift);
      }
    }
    return packed;
  });
  let encoded = raw.map(compress);
  let lz = false;
  if (format >= 2) {
    const alternative = raw.map(compressLz);
    const total = frames => frames.reduce((sum, bytes) => sum + bytes.length, 0);
    lz = total(alternative) < total(encoded);
    if (lz) encoded = alternative;
  }
  const out = [...le(width | (bits === 4 ? 0 : bits << 12) | (lz ? 0x8000 : 0)), height, frames.length];
  for (let i = 0; i < 1 << bits; i++) {
    const c = palette[i] || 0;
    out.push(c >> 8, c & 255);
  }
  encoded.forEach((data, j) => out.push(frames[j].ticks, ...le(data.length), ...data));
  return Uint8Array.from(out);
}
export function decodeAsset(bytes, slot) {
  if (bytes.length < 4) throw Error('이미지 헤더 오류');
  const descriptor = word(bytes, 0), width = descriptor & 4095, height = bytes[2], count = bytes[3];
  const bits = (descriptor >> 12 & 7) || 4;
  const scale = slots[slot].width / width;
  const full = slot === 1 && height * scale === fullHeight;
  if (bits < 2 || bits > 5 || ![1,2,4].includes(scale) || (!full && height * scale !== slots[slot].height) ||
      !count || count > (slot === 0 ? 24 : 1)) throw Error('이미지 크기 오류');
  const palette = Array.from({length: 1 << bits}, (_, i) => rgb(bytes[4 + i*2] << 8 | bytes[5 + i*2]));
  let at = 4 + palette.length * 2;
  const frames = [];
  for (let i = 0; i < count; i++) {
    if (at + 3 > bytes.length) throw Error('프레임 헤더 오류');
    const ticks = bytes[at], size = word(bytes, at + 1);
    at += 3;
    if (!ticks || at + size > bytes.length) throw Error('프레임 길이 오류');
    const data = decompress(bytes.subarray(at, at + size), Math.ceil(width * height * bits / 8), !!(descriptor & 0x8000));
    at += size;
    const pixels = new Uint8ClampedArray(width*height*4);
    for (let p = 0; p < width*height; p++) {
      const offset = p * bits, byte = offset >> 3, shift = 16 - bits - (offset & 7);
      const c = palette[((data[byte] << 8 | (data[byte+1] || 0)) >> shift) & ((1 << bits) - 1)];
      pixels.set(c, p * 4);
      pixels[p * 4 + 3] = 255;
    }
    frames.push({pixels, ticks});
  }
  if (at !== bytes.length) throw Error('프레임 뒤에 데이터가 남았습니다');
  return {width, height, frames, full, colors: palette.length};
}
export function bundle(assets) {
  let offset = 24;
  const directory = [], parts = [];
  for (const bytes of assets) {
    if (bytes) {
      directory.push(...le(offset), ...le(bytes.length));
      parts.push(bytes);
      offset += bytes.length;
    } else directory.push(0,0,0,0);
  }
  const output = new Uint8Array(offset);
  output.set(directory);
  offset = 24;
  for (const bytes of parts) { output.set(bytes, offset); offset += bytes.length; }
  return output;
}
export function unpackBundle(bytes) {
  if (bytes.length < 24) throw Error('저장된 이미지 목록 오류');
  let expected = 24;
  const result = slots.map((_, i) => {
    const offset = word(bytes, i*4), length = word(bytes, i*4 + 2);
    if (!length && !offset) return null;
    if (!length || offset !== expected || offset + length > bytes.length) throw Error('저장된 이미지 위치 오류');
    expected += length;
    return bytes.slice(offset, offset+length);
  });
  if (expected !== bytes.length) throw Error('저장된 이미지 묶음 길이 오류');
  return result;
}
