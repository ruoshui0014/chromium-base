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

// The shim can end up in the same binary as a *real* BoringSSL: a Node addon
// links node.lib, whose single import member exports the whole OpenSSL surface
// (MD5_Init, SHA256_Final, RAND_bytes, CRYPTO_memcmp, ...).  Defining those
// names here as well makes the linker report LNK2005 for every one of them, so
// the headers redirect the BoringSSL spellings to symbols owned by the shim.
// Nothing outside this directory refers to the prefixed names.
#define MD5_Init chromium_base_MD5_Init
#define MD5_Update chromium_base_MD5_Update
#define MD5_Final chromium_base_MD5_Final
#define MD5 chromium_base_MD5
#define SHA1_Init chromium_base_SHA1_Init
#define SHA1_Update chromium_base_SHA1_Update
#define SHA1_Final chromium_base_SHA1_Final
#define SHA1 chromium_base_SHA1
#define SHA256_Init chromium_base_SHA256_Init
#define SHA256_Update chromium_base_SHA256_Update
#define SHA256_Final chromium_base_SHA256_Final
#define SHA256 chromium_base_SHA256
#define RAND_bytes chromium_base_RAND_bytes
#define RAND_get_system_entropy_for_custom_prng \
  chromium_base_RAND_get_system_entropy_for_custom_prng
#define CRYPTO_memcmp chromium_base_CRYPTO_memcmp

// Layout of the streaming hash contexts below: an algorithm provider handle
// and a hash object handle.  BoringSSL's structs are bigger, but //base only
// ever stores them on the stack and passes pointers around, so an opaque,
// smaller struct is ABI compatible with the way //base uses it.
typedef struct OPENSSL_HASH_CTX {
  void* algorithm;
  void* hash;
} OPENSSL_HASH_CTX;

#endif  // OPENSSL_HEADER_BASE_H
