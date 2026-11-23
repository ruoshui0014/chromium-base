// Minimal stand-in for BoringSSL's <openssl/mem.h>.
// See openssl/base.h for why this exists.

#ifndef OPENSSL_HEADER_MEM_H
#define OPENSSL_HEADER_MEM_H

#include <openssl/base.h>

OPENSSL_BEGIN_DECLS

// CRYPTO_memcmp returns zero if |len| bytes at |a| and |b| are equal and
// non-zero otherwise, in constant time.
OPENSSL_EXPORT int CRYPTO_memcmp(const void* a, const void* b, size_t len);

OPENSSL_END_DECLS

#endif  // OPENSSL_HEADER_MEM_H
