#pragma once
// Use the same OpenSSL-backed host adapter as the asset downloader.
#include "../../../asset_download/stubs/mbedtls/sha256.h"
inline void mbedtls_sha256_clone(mbedtls_sha256_context* dest, const mbedtls_sha256_context* src) { *dest = *src; }
