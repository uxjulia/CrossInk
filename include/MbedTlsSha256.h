#pragma once

// Mbed TLS 4 moved the SHA-256 declarations to a private header.
#if __has_include(<mbedtls/sha256.h>)
#include <mbedtls/sha256.h>
#else
#define MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS
#include <mbedtls/private/sha256.h>
#endif
