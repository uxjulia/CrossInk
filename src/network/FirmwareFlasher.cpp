#include "FirmwareFlasher.h"

#include <Arduino.h>
#include <BoardConfig.h>
#include <HalStorage.h>
#include <Logging.h>
#include <esp_ota_ops.h>
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
#include <esp_app_desc.h>
#endif
#include <MbedTlsSha256.h>
#include <esp_partition.h>
#include <sdkconfig.h>
#include <spi_flash_mmap.h>

#include <algorithm>
#include <cstring>
#include <memory>

#include "FirmwareBoardTag.h"
#include "OtaBootSwitch.h"

namespace firmware_flash {

namespace {
constexpr uint8_t ESP_IMAGE_MAGIC = 0xE9;
constexpr size_t MIN_FIRMWARE_SIZE = 64 * 1024;
constexpr size_t SEC = SPI_FLASH_SEC_SIZE;  // 4 KiB
constexpr size_t BLK = 64 * 1024;           // 64 KiB block-erase granularity
constexpr size_t CHUNK = 4096;
constexpr size_t SHA_TRAILER = 32;
constexpr uint8_t CHECKSUM_SEED = 0xEF;
constexpr size_t HEADER_SIZE = 24;
constexpr size_t SEG_HEADER_SIZE = 8;
}  // namespace

const char* resultName(Result r) {
  switch (r) {
    case Result::OK:
      return "OK";
    case Result::OPEN_FAIL:
      return "OPEN_FAIL";
    case Result::TOO_SMALL:
      return "TOO_SMALL";
    case Result::TOO_LARGE:
      return "TOO_LARGE";
    case Result::BAD_MAGIC:
      return "BAD_MAGIC";
    case Result::BAD_SEGMENTS:
      return "BAD_SEGMENTS";
    case Result::BAD_CHECKSUM:
      return "BAD_CHECKSUM";
    case Result::BAD_SHA:
      return "BAD_SHA";
    case Result::BAD_CHIP:
      return "BAD_CHIP";
    case Result::BOOTLOADER_MISMATCH:
      return "BOOTLOADER_MISMATCH";
    case Result::WRONG_BOARD:
      return "WRONG_BOARD";
    case Result::BAD_SIZE:
      return "BAD_SIZE";
    case Result::NO_PARTITION:
      return "NO_PARTITION";
    case Result::OOM:
      return "OOM";
    case Result::READ_FAIL:
      return "READ_FAIL";
    case Result::ERASE_FAIL:
      return "ERASE_FAIL";
    case Result::WRITE_FAIL:
      return "WRITE_FAIL";
    case Result::OTADATA_FAIL:
      return "OTADATA_FAIL";
  }
  return "?";
}

namespace {
// The update target is the MCU this binary actually executes on, not bytes on
// flash that a vendor bootloader or a past build might have patched.
constexpr uint16_t TARGET_CHIP = CONFIG_IDF_FIRMWARE_CHIP_ID;

void logRunningHeaderIfUnexpected() {
  const auto* running = esp_ota_get_running_partition();
  uint8_t header[14];
  if (!running || esp_partition_read(running, 0, header, sizeof(header)) != ESP_OK) {
    LOG_ERR("FLASH", "Installed header unreadable; target chip=0x%04X", TARGET_CHIP);
    return;
  }
  const uint16_t installedChip = header[12] | (static_cast<uint16_t>(header[13]) << 8);
  if (header[0] != ESP_IMAGE_MAGIC || installedChip != TARGET_CHIP) {
    LOG_ERR("FLASH", "Installed header magic=0x%02X chip=0x%04X differs from target=0x%04X", header[0], installedChip,
            TARGET_CHIP);
  }
}

class Sha256 {
 public:
  Sha256() { mbedtls_sha256_init(&ctx); }
  ~Sha256() { mbedtls_sha256_free(&ctx); }
  Sha256(const Sha256&) = delete;
  Sha256& operator=(const Sha256&) = delete;
  bool begin() { return mbedtls_sha256_starts(&ctx, 0) == 0; }
  bool add(const uint8_t* p, size_t len) { return mbedtls_sha256_update(&ctx, p, len) == 0; }
  bool finish(uint8_t* out) { return mbedtls_sha256_finish(&ctx, out) == 0; }
  bool prefixDigest(uint8_t* out) const {
    Sha256 copy;
    mbedtls_sha256_clone(&copy.ctx, &ctx);
    return copy.finish(out);
  }

 private:
  mbedtls_sha256_context ctx;
};

bool overlaps(const esp_partition_t* a, const esp_partition_t* b) {
  // Subtraction rather than rounding a 32-bit end address through zero.
  return a->address <= b->address ? b->address - a->address < a->size : a->address - b->address < b->size;
}

// Our vendor-compatible selector uses (sequence - 1) % 2. Require two real
// OTA slots and leave single-slot / factory-recovery-only layouts alone.
const esp_partition_t* safeDestination() {
  const auto* running = esp_ota_get_running_partition();
  const auto* boot = esp_ota_get_boot_partition();
  const auto* dest = esp_ota_get_next_update_partition(nullptr);
  const auto* a = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
  const auto* b = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, nullptr);
  const auto* data = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA, nullptr);
  if (!running || !boot || boot->address != running->address || !dest || !a || !b || !data ||
      (dest != a && dest != b) || esp_ota_get_app_partition_count() != 2 || data->size < 2 * SEC ||
      data->address % SEC != 0 || dest->address % SEC != 0 || dest->size % SEC != 0 || overlaps(a, b) ||
      overlaps(running, dest) || overlaps(data, running) || overlaps(data, dest)) {
    return nullptr;
  }
  // The inactive app is the rollback image until the first healthy boot is
  // confirmed. A vendor bootloader may leave NEW or lack a state record.
  if (running == a || running == b) {
    esp_ota_img_states_t state;
    const auto rc = esp_ota_get_state_partition(running, &state);
    if ((rc != ESP_OK && rc != ESP_ERR_NOT_FOUND) || (rc == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY)) {
      LOG_ERR("FLASH", "Running OTA slot not cleared for another install");
      return nullptr;
    }
  }
  return dest;
}

// Stream `length` bytes from `file` starting at the current read offset, feeding them through
// both the XOR-checksum and SHA256 accumulators. Used by validateImageFile so the whole image
// is verified end-to-end without holding it in RAM (ESP32-C3 only has ~380 KB).
Result feedHashAndChecksum(HalFile& file, size_t length, uint8_t* xorAccum, Sha256& sha, uint8_t* buf,
                           board_tag::Scanner* tagScanner) {
  size_t remaining = length;
  while (remaining > 0) {
    const size_t want = std::min<size_t>(CHUNK, remaining);
    const int got = file.read(buf, want);
    if (got <= 0 || static_cast<size_t>(got) != want) return Result::READ_FAIL;
    if (!sha.add(buf, want)) return Result::BAD_SHA;
    if (tagScanner) tagScanner->feed(buf, want);
    if (xorAccum) {
      uint8_t acc = *xorAccum;
      for (size_t i = 0; i < want; i++) acc ^= buf[i];
      *xorAccum = acc;
    }
    remaining -= want;
  }
  return Result::OK;
}
}  // namespace

Result validateOpenImageFile(HalFile& file, size_t partitionSize, ValidatedImage& image) {
  image = {};
  if (!file.seek(0)) {
    LOG_ERR("FLASH", "validate: seek failed");
    return Result::READ_FAIL;
  }
  const size_t fileSize = file.fileSize();
  if (fileSize < MIN_FIRMWARE_SIZE) {
    LOG_ERR("FLASH", "validate: too small: %u", static_cast<unsigned>(fileSize));
    return Result::TOO_SMALL;
  }
  if (partitionSize > 0 && fileSize > partitionSize) {
    LOG_ERR("FLASH", "validate: too large: %u > %u", static_cast<unsigned>(fileSize),
            static_cast<unsigned>(partitionSize));
    return Result::TOO_LARGE;
  }

  uint8_t header[HEADER_SIZE];
  if (file.read(header, HEADER_SIZE) != static_cast<int>(HEADER_SIZE)) {
    LOG_ERR("FLASH", "validate: header read failed");
    return Result::READ_FAIL;
  }
  if (header[0] != ESP_IMAGE_MAGIC) {
    LOG_ERR("FLASH", "validate: bad magic 0x%02X", header[0]);
    return Result::BAD_MAGIC;
  }
  uint16_t imageChipId;
  std::memcpy(&imageChipId, header + 12, sizeof(imageChipId));
  logRunningHeaderIfUnexpected();
  if (imageChipId != TARGET_CHIP) {
    LOG_ERR("FLASH", "validate: wrong chip: candidate=0x%04X target=0x%04X", imageChipId, TARGET_CHIP);
    return Result::BAD_CHIP;
  }
  const uint8_t segCount = header[1];
  if (segCount == 0 || segCount > 16) return Result::BAD_SEGMENTS;
  const bool hashAppended = header[23] != 0;

#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  // The S31 panel path depends on the loader's clock/PSRAM configuration.
  // Check the actual primary bootloader, not the currently running app, and
  // never accept an app-only update from a different IDF build.
  uint8_t firstSegment[SEG_HEADER_SIZE];
  uint32_t firstSegmentBytes = 0;
  esp_app_desc_t candidate{};
  esp_bootloader_desc_t installed{};
  if (file.read(firstSegment, sizeof(firstSegment)) != sizeof(firstSegment)) return Result::READ_FAIL;
  std::memcpy(&firstSegmentBytes, firstSegment + 4, sizeof(firstSegmentBytes));
  if (firstSegmentBytes < sizeof(candidate)) return Result::BAD_SEGMENTS;
  if (file.read(reinterpret_cast<uint8_t*>(&candidate), sizeof(candidate)) != sizeof(candidate) ||
      !file.seek(HEADER_SIZE)) {
    return Result::READ_FAIL;
  }
  if (candidate.magic_word != ESP_APP_DESC_MAGIC_WORD || candidate.idf_ver[0] == '\0' ||
      !std::memchr(candidate.idf_ver, '\0', sizeof(candidate.idf_ver)) ||
      esp_ota_get_bootloader_description(nullptr, &installed) != ESP_OK ||
      !std::memchr(installed.idf_ver, '\0', sizeof(installed.idf_ver)) ||
      std::strncmp(candidate.idf_ver, installed.idf_ver, sizeof(installed.idf_ver)) != 0) {
    LOG_ERR("FLASH", "Metalio requires a matching bootloader; use the firmware bundle");
    return Result::BOOTLOADER_MISMATCH;
  }
#endif

  auto buf = std::unique_ptr<uint8_t[]>(new (std::nothrow) uint8_t[CHUNK]);
  if (!buf) {
    return Result::OOM;
  }

  Sha256 sha;
  if (!sha.begin() || !sha.add(header, HEADER_SIZE)) return Result::BAD_SHA;

  uint8_t xorAccum = CHECKSUM_SEED;
  size_t pos = HEADER_SIZE;
  // Scan the segment stream already read for integrity validation, avoiding
  // additional SD I/O or a whole-image buffer on memory-constrained X3/X4.
  board_tag::Scanner tagScanner;

  for (uint8_t i = 0; i < segCount; i++) {
    if (SEG_HEADER_SIZE > fileSize - pos) {
      LOG_ERR("FLASH", "validate: seg %u header overruns EOF at %u", i, static_cast<unsigned>(pos));
      return Result::BAD_SEGMENTS;
    }
    uint8_t segHdr[SEG_HEADER_SIZE];
    if (file.read(segHdr, SEG_HEADER_SIZE) != static_cast<int>(SEG_HEADER_SIZE)) {
      return Result::READ_FAIL;
    }
    if (!sha.add(segHdr, SEG_HEADER_SIZE)) return Result::BAD_SHA;
    pos += SEG_HEADER_SIZE;

    uint32_t dataLen;
    std::memcpy(&dataLen, segHdr + 4, sizeof(dataLen));
    if (dataLen > fileSize - pos) {
      LOG_ERR("FLASH", "validate: seg %u data overruns EOF (%u + %u > %u)", i, static_cast<unsigned>(pos),
              static_cast<unsigned>(dataLen), static_cast<unsigned>(fileSize));
      return Result::BAD_SEGMENTS;
    }

    const Result feedRes = feedHashAndChecksum(file, dataLen, &xorAccum, sha, buf.get(), &tagScanner);
    if (feedRes != Result::OK) {
      return feedRes;
    }
    pos += dataLen;
  }

  if (tagScanner.mismatch()) {
    LOG_ERR("FLASH", "validate: wrong board: image=%s device=%.*s", tagScanner.foundName(),
            static_cast<int>(board_tag::boardNameLen()), board_tag::boardName());
    return Result::WRONG_BOARD;
  }
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  if (!tagScanner.hasMatchingTag()) {
    LOG_ERR("FLASH", "Metalio image is missing its board identifier");
    return Result::WRONG_BOARD;
  }
#endif

  // At least one padding byte is needed for the checksum, even at an aligned offset.
  const size_t padLen = 16 - pos % 16;
  if (fileSize - pos != padLen + (hashAppended ? SHA_TRAILER : 0)) {
    LOG_ERR("FLASH", "validate: payload and trailer size mismatch");
    return Result::BAD_SIZE;
  }
  uint8_t padBuf[16];
  if (file.read(padBuf, padLen) != static_cast<int>(padLen)) {
    return Result::READ_FAIL;
  }
  if (!sha.add(padBuf, padLen)) return Result::BAD_SHA;

  const uint8_t storedChecksum = padBuf[padLen - 1];
  if ((xorAccum & 0xFF) != storedChecksum) {
    LOG_ERR("FLASH", "validate: checksum mismatch computed=0x%02X stored=0x%02X", xorAccum, storedChecksum);
    return Result::BAD_CHECKSUM;
  }

  if (hashAppended) {
    uint8_t computed[SHA_TRAILER];
    if (!sha.prefixDigest(computed)) return Result::BAD_SHA;
    uint8_t stored[SHA_TRAILER];
    if (file.read(stored, SHA_TRAILER) != static_cast<int>(SHA_TRAILER)) {
      return Result::READ_FAIL;
    }
    if (std::memcmp(computed, stored, SHA_TRAILER) != 0 || !sha.add(stored, SHA_TRAILER)) {
      LOG_ERR("FLASH", "validate: SHA256 mismatch");
      return Result::BAD_SHA;
    }
  }

  if (!file.seek(0)) {
    LOG_ERR("FLASH", "validate: rewind failed");
    return Result::READ_FAIL;
  }
  if (!sha.finish(image.sha256)) return Result::BAD_SHA;
  image.size = fileSize;
  return Result::OK;
}

Result validateImageFile(const char* sdPath, size_t partitionSize) {
  HalFile file;
  if (!Storage.openFileForRead("FLASH", sdPath, file) || !file) {
    LOG_ERR("FLASH", "validate: open failed: %s", sdPath);
    return Result::OPEN_FAIL;
  }
  ValidatedImage image;
  const Result result = validateOpenImageFile(file, partitionSize, image);
  file.close();
  return result;
}

Result flashValidatedFile(HalFile& file, const ValidatedImage& image, ProgressCb onProgress, void* ctx) {
  const esp_partition_t* dest = safeDestination();
  if (!dest) {
    LOG_ERR("FLASH", "No safe inactive OTA destination");
    return Result::NO_PARTITION;
  }

  const size_t firmwareSize = file.fileSize();
  if (image.size < MIN_FIRMWARE_SIZE || firmwareSize != image.size) return Result::BAD_SIZE;
  if (firmwareSize > dest->size) return Result::TOO_LARGE;
  LOG_INF("FLASH", "open image size=%u dest=%s @0x%x partsize=%u", static_cast<unsigned>(firmwareSize), dest->label,
          static_cast<unsigned>(dest->address), static_cast<unsigned>(dest->size));
  if (!file.seek(0)) {
    LOG_ERR("FLASH", "seek before flash failed");
    return Result::READ_FAIL;
  }

  auto buffer = std::unique_ptr<uint8_t[]>(new (std::nothrow) uint8_t[CHUNK]);
  if (!buffer) {
    LOG_ERR("FLASH", "OOM");
    return Result::OOM;
  }

  // Interleave erase + write so the progress bar advances 0→100% smoothly
  // rather than stalling for several seconds during a single up-front erase.
  size_t streamPos = 0;
  size_t erasedUpto = 0;
  while (streamPos < firmwareSize) {
    if (streamPos >= erasedUpto) {
      size_t eraseLen = std::min<size_t>(BLK, dest->size - streamPos);
      eraseLen = (eraseLen + SEC - 1) & ~(SEC - 1);
      eraseLen = std::min<size_t>(eraseLen, dest->size - streamPos);
      if (esp_partition_erase_range(dest, streamPos, eraseLen) != ESP_OK) {
        LOG_ERR("FLASH", "erase @%u (len=%u) failed", static_cast<unsigned>(streamPos),
                static_cast<unsigned>(eraseLen));
        return Result::ERASE_FAIL;
      }
      erasedUpto = streamPos + eraseLen;
    }

    const size_t want = std::min<size_t>(CHUNK, firmwareSize - streamPos);
    const int read = file.read(buffer.get(), want);
    if (read <= 0 || static_cast<size_t>(read) != want) {
      LOG_ERR("FLASH", "read @%u: got=%d want=%u", static_cast<unsigned>(streamPos), read, static_cast<unsigned>(want));
      return Result::READ_FAIL;
    }
    if (esp_partition_write(dest, streamPos, buffer.get(), want) != ESP_OK) {
      LOG_ERR("FLASH", "write @%u failed", static_cast<unsigned>(streamPos));
      return Result::WRITE_FAIL;
    }
    streamPos += want;
    if (onProgress) onProgress(streamPos, firmwareSize, ctx);
    delay(1);
  }
  // Verify what persisted, not the source buffer that was handed to write().
  // Keep the running image selected until the entire inactive image matches.
  Sha256 readback;
  if (!readback.begin()) return Result::BAD_SHA;
  for (size_t offset = 0; offset < firmwareSize;) {
    const size_t count = std::min(CHUNK, firmwareSize - offset);
    if (esp_partition_read(dest, offset, buffer.get(), count) != ESP_OK) {
      LOG_ERR("FLASH", "Flash readback failed at %u", static_cast<unsigned>(offset));
      return Result::READ_FAIL;
    }
    if (!readback.add(buffer.get(), count)) return Result::BAD_SHA;
    offset += count;
    if (offset % BLK == 0) delay(1);
  }
  uint8_t digest[SHA_TRAILER];
  if (!readback.finish(digest) || std::memcmp(digest, image.sha256, sizeof(digest)) != 0) {
    LOG_ERR("FLASH", "Flash readback did not match the validated image; boot selection unchanged");
    return Result::BAD_SHA;
  }
  if (!ota_boot::switchTo(dest)) {
    LOG_ERR("FLASH", "otadata switch failed");
    return Result::OTADATA_FAIL;
  }
  return Result::OK;
}

Result flashFromSdPath(const char* sdPath, ProgressCb onProgress, void* ctx) {
  // Resolve destination first so validation can enforce the OTA partition
  // limit before the same open file is used for the write pass.
  const esp_partition_t* dest = safeDestination();
  if (!dest) {
    LOG_ERR("FLASH", "No safe inactive OTA destination");
    return Result::NO_PARTITION;
  }

  HalFile file;
  if (!Storage.openFileForRead("FLASH", sdPath, file) || !file) {
    LOG_ERR("FLASH", "open failed: %s", sdPath);
    return Result::OPEN_FAIL;
  }

  ValidatedImage image;
  const Result validateRes = validateOpenImageFile(file, dest->size, image);
  if (validateRes != Result::OK) {
    LOG_ERR("FLASH", "image validation failed: %s", resultName(validateRes));
    file.close();
    return validateRes;
  }
  const Result result = flashValidatedFile(file, image, onProgress, ctx);
  file.close();
  return result;
}

}  // namespace firmware_flash
