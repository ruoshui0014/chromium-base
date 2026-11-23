// Minimal stand-in for BoringSSL's <openssl/rand.h>.
// See openssl/base.h for why this exists.

#ifndef OPENSSL_HEADER_RAND_H
#define OPENSSL_HEADER_RAND_H

#include <openssl/base.h>

OPENSSL_BEGIN_DECLS

// RAND_bytes writes |len| cryptographically secure random bytes to |buf| and
// returns 1.  As in BoringSSL, an unrecoverable failure aborts the process, so
// the return value is always 1 in practice.
OPENSSL_EXPORT int RAND_bytes(uint8_t* buf, size_t len);

// RAND_get_system_entropy_for_custom_prng fills |len| bytes of |buf| with
// system entropy, for use by a custom PRNG that must not allocate.  This is a
// BoringSSL specific extension used by base::NonAllocatingRandomBitGenerator.
OPENSSL_EXPORT void RAND_get_system_entropy_for_custom_prng(uint8_t* buf,
                                                           size_t len);

OPENSSL_END_DECLS

#endif  // OPENSSL_HEADER_RAND_H
