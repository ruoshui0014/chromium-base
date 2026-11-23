// BoringSSL replacement for //base, implemented with Windows CNG (bcrypt.dll).
//
// //base only needs MD5, SHA-1, SHA-256, RAND_bytes and CRYPTO_memcmp.  Rather
// than vendoring ~135 MB of BoringSSL, these five entry points are implemented
// on top of the platform crypto library.  Windows CNG is FIPS validated and is
// the same primitive provider BoringSSL's Windows build uses for entropy.

#include <windows.h>

#include <bcrypt.h>

#include <openssl/md5.h>
#include <openssl/mem.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

#include <cstdlib>
#include <cstring>

namespace {

// BCryptCreateHash needs a scratch buffer; passing nullptr lets CNG allocate
// the hash object on the heap instead.
bool StartHash(OPENSSL_HASH_CTX* ctx, LPCWSTR algorithm) {
  if (ctx == nullptr) {
    return false;
  }
  BCRYPT_ALG_HANDLE alg = nullptr;
  if (BCryptOpenAlgorithmProvider(&alg, algorithm, nullptr, 0) < 0) {
    return false;
  }
  BCRYPT_HASH_HANDLE hash = nullptr;
  if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) < 0) {
    BCryptCloseAlgorithmProvider(alg, 0);
    return false;
  }
  ctx->algorithm = alg;
  ctx->hash = hash;
  return true;
}

bool UpdateHash(OPENSSL_HASH_CTX* ctx, const void* data, size_t len) {
  if (ctx == nullptr || ctx->hash == nullptr) {
    return false;
  }
  if (len == 0) {
    return true;
  }
  const auto* bytes = static_cast<const unsigned char*>(data);
  // BCryptHashData takes a ULONG length; feed large inputs in chunks.
  constexpr size_t kMaxChunk = 1u << 30;
  while (len > 0) {
    const ULONG chunk = static_cast<ULONG>(len < kMaxChunk ? len : kMaxChunk);
    if (BCryptHashData(static_cast<BCRYPT_HASH_HANDLE>(ctx->hash),
                       const_cast<unsigned char*>(bytes), chunk, 0) < 0) {
      return false;
    }
    bytes += chunk;
    len -= chunk;
  }
  return true;
}

bool FinishHash(OPENSSL_HASH_CTX* ctx, uint8_t* out, ULONG out_len) {
  if (ctx == nullptr || ctx->hash == nullptr) {
    return false;
  }
  const bool ok =
      BCryptFinishHash(static_cast<BCRYPT_HASH_HANDLE>(ctx->hash), out, out_len,
                       0) >= 0;
  BCryptDestroyHash(static_cast<BCRYPT_HASH_HANDLE>(ctx->hash));
  BCryptCloseAlgorithmProvider(static_cast<BCRYPT_ALG_HANDLE>(ctx->algorithm),
                               0);
  ctx->hash = nullptr;
  ctx->algorithm = nullptr;
  return ok;
}

// Hash failures are unrecoverable: //base ignores the return value of MD5_*,
// SHA1_* and SHA256_*, exactly like it does for BoringSSL (whose one-shot
// helpers cannot fail).  Abort instead of returning a wrong digest.
[[noreturn]] void HashFailure() {
  // __fastfail(FAST_FAIL_FATAL_APP_EXIT) mirrors base::ImmediateCrash().
  __fastfail(7 /* FAST_FAIL_FATAL_APP_EXIT */);
}

int FinishOrDie(OPENSSL_HASH_CTX* ctx, uint8_t* out, ULONG out_len) {
  if (!FinishHash(ctx, out, out_len)) {
    HashFailure();
  }
  return 1;
}

int UpdateOrDie(OPENSSL_HASH_CTX* ctx, const void* data, size_t len) {
  if (!UpdateHash(ctx, data, len)) {
    HashFailure();
  }
  return 1;
}

int StartOrDie(OPENSSL_HASH_CTX* ctx, LPCWSTR algorithm) {
  if (!StartHash(ctx, algorithm)) {
    HashFailure();
  }
  return 1;
}

}  // namespace

extern "C" {

// ---------------------------------------------------------------- MD5

int MD5_Init(MD5_CTX* md5) {
  return StartOrDie(md5, BCRYPT_MD5_ALGORITHM);
}

int MD5_Update(MD5_CTX* md5, const void* data, size_t len) {
  return UpdateOrDie(md5, data, len);
}

int MD5_Final(uint8_t* out, MD5_CTX* md5) {
  return FinishOrDie(md5, out, MD5_DIGEST_LENGTH);
}

uint8_t* MD5(const uint8_t* data, size_t len, uint8_t* out) {
  MD5_CTX ctx = {};
  MD5_Init(&ctx);
  MD5_Update(&ctx, data, len);
  MD5_Final(out, &ctx);
  return out;
}

// ---------------------------------------------------------------- SHA-1

int SHA1_Init(SHA_CTX* sha) {
  return StartOrDie(sha, BCRYPT_SHA1_ALGORITHM);
}

int SHA1_Update(SHA_CTX* sha, const void* data, size_t len) {
  return UpdateOrDie(sha, data, len);
}

int SHA1_Final(uint8_t* out, SHA_CTX* sha) {
  return FinishOrDie(sha, out, SHA_DIGEST_LENGTH);
}

uint8_t* SHA1(const uint8_t* data, size_t len, uint8_t* out) {
  SHA_CTX ctx = {};
  SHA1_Init(&ctx);
  SHA1_Update(&ctx, data, len);
  SHA1_Final(out, &ctx);
  return out;
}

// ---------------------------------------------------------------- SHA-256

int SHA256_Init(SHA256_CTX* sha) {
  return StartOrDie(sha, BCRYPT_SHA256_ALGORITHM);
}

int SHA256_Update(SHA256_CTX* sha, const void* data, size_t len) {
  return UpdateOrDie(sha, data, len);
}

int SHA256_Final(uint8_t* out, SHA256_CTX* sha) {
  return FinishOrDie(sha, out, SHA256_DIGEST_LENGTH);
}

uint8_t* SHA256(const uint8_t* data, size_t len, uint8_t* out) {
  SHA256_CTX ctx = {};
  SHA256_Init(&ctx);
  SHA256_Update(&ctx, data, len);
  SHA256_Final(out, &ctx);
  return out;
}

// ---------------------------------------------------------------- RAND

int RAND_bytes(uint8_t* buf, size_t len) {
  RAND_get_system_entropy_for_custom_prng(buf, len);
  return 1;
}

void RAND_get_system_entropy_for_custom_prng(uint8_t* buf, size_t len) {
  constexpr size_t kMaxChunk = 1u << 30;
  while (len > 0) {
    const ULONG chunk = static_cast<ULONG>(len < kMaxChunk ? len : kMaxChunk);
    if (BCryptGenRandom(nullptr, buf, chunk, BCRYPT_USE_SYSTEM_PREFERRED_RNG) <
        0) {
      // BoringSSL's RAND_bytes never returns 0 on Windows: it crashes instead.
      HashFailure();
    }
    buf += chunk;
    len -= chunk;
  }
}

// ---------------------------------------------------------------- misc

int CRYPTO_memcmp(const void* a, const void* b, size_t len) {
  const auto* pa = static_cast<const unsigned char*>(a);
  const auto* pb = static_cast<const unsigned char*>(b);
  unsigned char result = 0;
  for (size_t i = 0; i < len; ++i) {
    result |= static_cast<unsigned char>(pa[i] ^ pb[i]);
  }
  return result;
}

}  // extern "C"
