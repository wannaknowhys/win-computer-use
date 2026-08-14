import zlib from "node:zlib"

// Minimal dependency-free PNG encoder for raw BGRA (4 bytes/pixel, no palette).
// Returns a Buffer containing a valid PNG (color type 6 = RGBA, 8-bit).

const CRC_TABLE = (() => {
  const t = new Uint32Array(256)
  for (let n = 0; n < 256; n++) {
    let c = n
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1
    t[n] = c >>> 0
  }
  return t
})()

function crc32(buf) {
  let c = 0xffffffff
  for (let i = 0; i < buf.length; i++) c = CRC_TABLE[(c ^ buf[i]) & 0xff] ^ (c >>> 8)
  return (c ^ 0xffffffff) >>> 0
}

function chunk(type, data) {
  const len = Buffer.alloc(4)
  len.writeUInt32BE(data.length, 0)
  const typeBuf = Buffer.from(type, "latin1")
  const crc = Buffer.alloc(4)
  crc.writeUInt32BE(crc32(Buffer.concat([typeBuf, data])), 0)
  return Buffer.concat([len, typeBuf, data, crc])
}

export function bgraToPng(width, height, bgra, opts = {}) {
  // Optional nearest-neighbor upscale (for tiny locate regions) so the
  // vision model actually sees enlarged pixels instead of a tiny image.
  let outW = width
  let outH = height
  let src = bgra
  let srcW = width
  let srcH = height
  const up = Number(opts?.upscale)
  if (up > 0 && (srcW < up || srcH < up)) {
    const scale = Math.max(up / srcW, up / srcH)
    outW = Math.max(1, Math.round(srcW * scale))
    outH = Math.max(1, Math.round(srcH * scale))
    const dst = Buffer.alloc(outW * outH * 4)
    for (let y = 0; y < outH; y++) {
      const sy = Math.min(srcH - 1, Math.floor((y * srcH) / outH))
      for (let x = 0; x < outW; x++) {
        const sx = Math.min(srcW - 1, Math.floor((x * srcW) / outW))
        const s = (sy * srcW + sx) * 4
        const d = (y * outW + x) * 4
        dst[d] = src[s]
        dst[d + 1] = src[s + 1]
        dst[d + 2] = src[s + 2]
        dst[d + 3] = src[s + 3]
      }
    }
    src = dst
    srcW = outW
    srcH = outH
  }
  width = srcW
  height = srcH
  bgra = src
  const stride = width * 4
  const ihdr = Buffer.alloc(13)
  ihdr.writeUInt32BE(width, 0)
  ihdr.writeUInt32BE(height, 4)
  ihdr[8] = 8  // bit depth
  ihdr[9] = 6  // color type RGBA
  ihdr[10] = 0 // compression
  ihdr[11] = 0 // filter
  ihdr[12] = 0 // interlace

  // Each scan line prefixed by a filter byte (0 = None), BGRA -> RGBA.
  const raw = Buffer.alloc(height * (stride + 1))
  for (let y = 0; y < height; y++) {
    const dstBase = y * (stride + 1)
    raw[dstBase] = 0
    const srcBase = y * stride
    for (let x = 0; x < width; x++) {
      const s = srcBase + x * 4
      const d = dstBase + 1 + x * 4
      raw[d] = bgra[s + 2]
      raw[d + 1] = bgra[s + 1]
      raw[d + 2] = bgra[s]
      raw[d + 3] = 255
    }
  }

  const idat = zlib.deflateSync(raw)
  const sig = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a])
  return Buffer.concat([
    sig,
    chunk("IHDR", ihdr),
    chunk("IDAT", idat),
    chunk("IEND", Buffer.alloc(0)),
  ])
}