// Minimal stand-in for BoringSSL's <openssl/base.h>.
//
// This repository is a trimmed //base: BoringSSL is not vendored (it is ~135 MB
// and //base only uses MD5, SHA-1, SHA-256, RAND_bytes and CRYPTO_memcmp).
// The four headers in this directory declare exactly that surface and
// ../shim/crypto_shim.cc implements it with Windows CNG (bcrypt.dll).
//
// Everything here is source compatible with the BoringSSL declarations, so no
// //base source file is modified.

#ifndef OPENSSL_HEADER_BASE_H
#define OPENSSL_HEADER_BASE_H

#include <stddef.h>
#include <stdint.h>

#if defined(__cplusplus)
#define OPENSSL_BEGIN_DECLS extern "C" {
#define OPENSSL_END_DECLS }
#else
#define OPENSSL_BEGIN_DECLS
#define OPENSSL_END_DECLS
#endif

#if defined(_WIN32)
#define OPENSSL_EXPORT
#else
#define OPENSSL_EXPORT __attribute__((visibility("default")))
#endif

// Layout of the streaming hash contexts below: an algorithm provider handle
// and a hash object handle.  BoringSSL's structs are bigger, but //base only
// ever stores them on the stack and passes pointers around, so an opaque,
// smaller struct is ABI compatible with the way //base uses it.
typedef struct OPENSSL_HASH_CTX {
  void* algorithm;
  void* hash;
} OPENSSL_HASH_CTX;

#endif  // OPENSSL_HEADER_BASE_H
