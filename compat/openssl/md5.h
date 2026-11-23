// Minimal stand-in for BoringSSL's <openssl/md5.h>, implemented on top of
// Windows CNG.  See openssl/base.h for why this exists.

#ifndef OPENSSL_HEADER_MD5_H
#define OPENSSL_HEADER_MD5_H

#include <openssl/base.h>

OPENSSL_BEGIN_DECLS

#define MD5_DIGEST_LENGTH 16
#define MD5_CBLOCK 64

// MD5_CTX is opaque to //base.  It must be initialised with MD5_Init before
// use.
typedef OPENSSL_HASH_CTX MD5_CTX;

// MD5_Init initialises |md5| for a new MD5 computation.  Returns 1 on success.
OPENSSL_EXPORT int MD5_Init(MD5_CTX* md5);

// MD5_Update hashes |len| bytes of |data|.  Returns 1 on success.
OPENSSL_EXPORT int MD5_Update(MD5_CTX* md5, const void* data, size_t len);

// MD5_Final writes the digest to |out| (which must have MD5_DIGEST_LENGTH
// bytes) and releases |md5|.  Returns 1 on success.
OPENSSL_EXPORT int MD5_Final(uint8_t* out, MD5_CTX* md5);

// MD5 computes the digest of |len| bytes from |data| into |out| in one call.
OPENSSL_EXPORT uint8_t* MD5(const uint8_t* data, size_t len, uint8_t* out);

OPENSSL_END_DECLS

#endif  // OPENSSL_HEADER_MD5_H
