/* Espressif's ROM libc linker scripts define these entry points.
 * The flash driver calls memcpy while code in flash is inaccessible. */
ASSERT(DEFINED(memcpy), "Missing cache-safe memcpy")
ASSERT((DEFINED(IDF_TARGET_ESP32C3) && memcpy == 0x40000358) ||
       (DEFINED(IDF_TARGET_ESP32S3) && memcpy == 0x400011f4) ||
       (DEFINED(IDF_TARGET_ESP32S31) && memcpy == 0x2f8004c4),
       "memcpy must use the chip ROM before CrossInk can boot")
