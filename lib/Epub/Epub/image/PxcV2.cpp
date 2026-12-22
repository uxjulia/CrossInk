#include "PxcV2.h"

#include <algorithm>

#include "../converters/DitherUtils.h"

using namespace OptimizerFormat;
namespace {
// Intersect the possible original gray values for all 16 pixels. Only
// real flat-tone Bayer patterns should be shifted to the output phase.
bool isFlatDither(const PxcV2Workspace& ws, size_t column) {
  int low = 0, high = 255;
  for (int y = 0; y < 4; ++y) {
    const auto row = ws.rows[y][column];
    for (int x = 0; x < 4; ++x) {
      const int level = (row >> (6 - x * 2)) & 3;
      const int bias = (bayer4x4[y][x] - 8) * 5;
      // The endpoint levels include clamped pixels.
      if (level > 0) low = std::max(low, 64 * level - bias);
      if (level < 3) high = std::min(high, 64 * level + 63 - bias);
      if (low > high) return false;
    }
  }
  return true;
}
}  // namespace

PxcV2::PxcV2(PxcV2Workspace& workspace, Print& output, const Record& r, uint16_t w, uint16_t h)
    : ws(workspace), out(output), record(r), targetW(w), targetH(h) {
  failed = !valid(r) || r.format != 2 || !dimensions(w, h);
}
bool PxcV2::header() {
  const uint32_t raw = uint32_t((record.width + 3) / 4) * record.height;
  if (memcmp(meta, "PXC2", 4) || meta[4] != 2 || meta[5] != 1 || u16(meta + 6) != 32 || u16(meta + 8) != record.width ||
      u16(meta + 10) != record.height || u16(meta + 12) != (record.width + 3) / 4 || u16(meta + 14) != 2048 ||
      u16(meta + 16) != (raw + 2047) / 2048 || u16(meta + 18) || u32(meta + 20) != raw ||
      u32(meta + 24) != record.pixelCrc || u32(meta + 28) != record.bytes)
    return false;
  uint8_t dest[4];
  put16(dest, targetW);
  put16(dest + 2, targetH);
  return out.write(dest, 4) == 4;
}
bool PxcV2::block() {
  const uint32_t total = uint32_t((record.width + 3) / 4) * record.height;
  codec = meta[0];
  rawLength = u16(meta + 2);
  encodedLength = u16(meta + 4);
  blockCrc = u32(meta + 8);
  return rawTotal < total && codec <= 2 && !meta[1] && rawLength == std::min<uint32_t>(2048, total - rawTotal) &&
         encodedLength && encodedLength <= 2048 && u16(meta + 6) == sequence &&
         ((codec == 0 && encodedLength == rawLength) || (codec != 0 && encodedLength < rawLength));
}
bool PxcV2::pixels() {
  if (codec == 0)
    memcpy(ws.decoded, ws.encoded, rawLength);
  else if (codec == 1) {
    ws.inflate.init();
    ws.inflate.setSource(ws.encoded, encodedLength);
    if (!ws.inflate.readExact(ws.decoded, rawLength)) return false;
  } else {
    size_t i = 0, j = 0;
    while (i < encodedLength) {
      const uint8_t c = ws.encoded[i++];
      if (c == 128) return false;
      const size_t n = c < 128 ? c + 1 : 257 - c;
      if (j + n > rawLength) return false;
      if (c < 128) {
        if (i + n > encodedLength) return false;
        memcpy(ws.decoded + j, ws.encoded + i, n);
        i += n;
      } else {
        if (i == encodedLength) return false;
        memset(ws.decoded + j, ws.encoded[i++], n);
      }
      j += n;
    }
    if (j != rawLength) return false;
  }
  if (crc(0, ws.decoded, rawLength) != blockCrc) return false;
  pixelCrc = crc(pixelCrc, ws.decoded, rawLength);
  const uint16_t rowBytes = (record.width + 3) / 4;
  for (size_t i = 0; i < rawLength; ++i) {
    ws.rows[sourceY % 4][rowUsed++] = ws.decoded[i];
    if (rowUsed != rowBytes) continue;
    rowUsed = 0;
    ++sourceY;
    if (sourceY % 4 && sourceY != record.height) continue;
    // The compressed block has already been decoded. Borrow its first
    // 256 bytes for the output row instead of allocating another buffer.
    auto* target = ws.encoded;
    const size_t targetBytes = (targetW + 3) / 4;
    const bool reduceCover = targetW <= record.width && targetH <= record.height && targetW * 2 > record.width &&
                             targetH * 2 > record.height && (targetW != record.width || targetH != record.height);
    auto* flat = target + 256;
    if (reduceCover && sourceY % 4 == 0) {
      for (int col = 0; col < record.width / 4; ++col) flat[col] = isFlatDither(ws, col);
    }
    while (targetY < targetH) {
      const uint16_t sy = uint32_t(targetY) * record.height / targetH;
      if (sy >= sourceY) break;
      const auto* nearest = ws.rows[sy % 4];
      if (targetW == record.width && !reduceCover) {
        if (out.write(nearest, targetBytes) != targetBytes) return false;
      } else {
        memset(target, 0, targetBytes);
        // Keep the source Bayer phase in smooth tones. At sharp edges
        // (e.g. lettering) prefer the geometrically nearest pixel.
        const auto* phase = ws.rows[targetY % 4];
        const bool completeRows = (sy | 3) < record.height;
        for (uint16_t x = 0; x < targetW; ++x) {
          const uint16_t sx = uint32_t(x) * record.width / targetW;
          const int shift = 6 - 2 * (x % 4);
          int level = (nearest[sx / 4] >> (6 - 2 * (sx % 4))) & 3;
          if (reduceCover && completeRows && (sx | 3) < record.width && flat[sx / 4]) {
            level = (phase[sx / 4] >> shift) & 3;
          }
          target[x / 4] |= level << shift;
        }
        if (out.write(target, targetBytes) != targetBytes) return false;
        if (preview && preview->write(target, targetBytes) != targetBytes) preview = nullptr;
      }
      ++targetY;
    }
  }
  rawTotal += rawLength;
  ++sequence;
  return true;
}
size_t PxcV2::write(const uint8_t* data, size_t size) {
  if (failed) return 0;
  const size_t original = size;
  while (size) {
    if (fileTotal >= record.bytes) {
      failed = true;
      return 0;
    }
    const size_t n = std::min<size_t>(size, needed - used);
    memcpy((state == 2 ? ws.encoded : meta) + used, data, n);
    used += n;
    data += n;
    size -= n;
    fileTotal += n;
    if (used != needed) continue;
    bool ok;
    if (state == 0) {
      ok = header();
      state = 1;
      needed = 12;
    } else if (state == 1) {
      ok = block();
      state = 2;
      needed = encodedLength;
    } else {
      ok = pixels();
      state = 1;
      needed = 12;
    }
    used = 0;
    if (!ok) {
      failed = true;
      return 0;
    }
  }
  return original;
}
bool PxcV2::finish() const {
  return !failed && state == 1 && !used && fileTotal == record.bytes &&
         rawTotal == uint32_t((record.width + 3) / 4) * record.height && pixelCrc == record.pixelCrc &&
         sourceY == record.height && targetY == targetH && !rowUsed;
}
