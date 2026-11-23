// Minimal stand-in for BoringSSL's <openssl/sha.h>, implemented on top of
// Windows CNG.  See openssl/base.h for why this exists.

#ifndef OPENSSL_HEADER_SHA_H
#define OPENSSL_HEADER_SHA_H

#include <openssl/base.h>

OPENSSL_BEGIN_DECLS

#define SHA_DIGEST_LENGTH 20
#define SHA_CBLOCK 64

// SHA_CTX is opaque to //base.  It must be initialised with SHA1_Init.
typedef OPENSSL_HASH_CTX SHA_CTX;

OPENSSL_EXPORT int SHA1_Init(SHA_CTX* sha);
OPENSSL_EXPORT int SHA1_Update(SHA_CTX* sha, const void* data, size_t len);
OPENSSL_EXPORT int SHA1_Final(uint8_t* out, SHA_CTX* sha);
OPENSSL_EXPORT uint8_t* SHA1(const uint8_t* data, size_t len, uint8_t* out);

#define SHA256_DIGEST_LENGTH 32
#define SHA256_CBLOCK 64

typedef OPENSSL_HASH_CTX SHA256_CTX;

OPENSSL_EXPORT int SHA256_Init(SHA256_CTX* sha);
OPENSSL_EXPORT int SHA256_Update(SHA256_CTX* sha, const void* data, size_t len);
OPENSSL_EXPORT int SHA256_Final(uint8_t* out, SHA256_CTX* sha);
OPENSSL_EXPORT uint8_t* SHA256(const uint8_t* data, size_t len, uint8_t* out);

OPENSSL_END_DECLS

#endif  // OPENSSL_HEADER_SHA_H
