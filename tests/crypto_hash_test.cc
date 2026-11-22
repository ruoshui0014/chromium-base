// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Tests for base/hash and base/rand_util.  These also validate the windows CNG
// based BoringSSL replacement (third_party/boringssl/src/shim) against the
// published MD5/SHA-1/SHA-256 test vectors.

#include <openssl/sha.h>

#include <array>
#include <cstring>
#include <string>

#include "base/containers/span.h"
#include "base/hash/hash.h"
#include "base/hash/md5.h"
#include "base/hash/sha1.h"
#include "base/rand_util.h"
#include "base/strings/string_util.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace {

constexpr char kAbcMd5[] = "900150983cd24fb0d6963f7d28e17f72";
constexpr char kEmptyMd5[] = "d41d8cd98f00b204e9800998ecf8427e";

constexpr std::array<uint8_t, 20> kAbcSha1 = {
    0xa9, 0x99, 0x3e, 0x36, 0x47, 0x06, 0x81, 0x6a, 0xba, 0x3e,
    0x25, 0x71, 0x78, 0x50, 0xc2, 0x6c, 0x9c, 0xd0, 0xd8, 0x9d};

constexpr std::array<uint8_t, 32> kAbcSha256 = {
    0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40,
    0xde, 0x5d, 0xae, 0x22, 0x23, 0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17,
    0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad};

TEST(CryptoTest, Md5KnownAnswers) {
  EXPECT_EQ(kEmptyMd5, base::MD5String(""));
  EXPECT_EQ(kAbcMd5, base::MD5String("abc"));

  base::MD5Digest digest;
  base::MD5Sum(base::as_byte_span(std::string_view("abc")), &digest);
  EXPECT_EQ(kAbcMd5, base::MD5DigestToBase16(digest));
}

TEST(CryptoTest, Md5Streaming) {
  base::MD5Context context;
  base::MD5Init(&context);
  base::MD5Update(&context, std::string_view("a"));
  base::MD5Update(&context, std::string_view("bc"));

  base::MD5Digest digest;
  base::MD5Final(&digest, &context);
  EXPECT_EQ(kAbcMd5, base::MD5DigestToBase16(digest));
}

TEST(CryptoTest, Sha1KnownAnswers) {
  const base::SHA1Digest digest =
      base::SHA1Hash(base::as_byte_span(std::string_view("abc")));
  EXPECT_EQ(0, std::memcmp(digest.data(), kAbcSha1.data(), kAbcSha1.size()));

  // SHA1HashString returns the raw digest bytes.
  const std::string raw = base::SHA1HashString("abc");
  ASSERT_EQ(20u, raw.size());
  EXPECT_EQ(0, std::memcmp(raw.data(), kAbcSha1.data(), kAbcSha1.size()));
}

TEST(CryptoTest, Sha1Streaming) {
  base::SHA1Context context;
  base::SHA1Init(context);
  base::SHA1Update(std::string_view("ab"), context);
  base::SHA1Update(std::string_view("c"), context);

  base::SHA1Digest digest;
  base::SHA1Final(context, digest);
  EXPECT_EQ(0, std::memcmp(digest.data(), kAbcSha1.data(), kAbcSha1.size()));
}

TEST(CryptoTest, Sha256KnownAnswers) {
  uint8_t digest[SHA256_DIGEST_LENGTH];
  SHA256(reinterpret_cast<const uint8_t*>("abc"), 3, digest);
  EXPECT_EQ(0, std::memcmp(digest, kAbcSha256.data(), kAbcSha256.size()));
}

TEST(CryptoTest, BaseHash) {
  const std::string_view value = "base";
  EXPECT_EQ(base::Hash(std::string(value)), base::Hash(std::string(value)));
  EXPECT_NE(base::Hash("base"), base::Hash("base2"));
  EXPECT_EQ(base::PersistentHash(value), base::PersistentHash(value));
  EXPECT_EQ(base::FastHash(base::as_byte_span(value)),
            base::FastHash(base::as_byte_span(value)));
}

TEST(CryptoTest, Random) {
  const uint64_t a = base::RandUint64();
  const uint64_t b = base::RandUint64();
  EXPECT_NE(a, b);

  const std::string bytes1 = base::RandBytesAsString(32);
  const std::string bytes2 = base::RandBytesAsString(32);
  ASSERT_EQ(32u, bytes1.size());
  EXPECT_NE(bytes1, bytes2);

  // Not all bytes are equal (probability of a false failure is 2^-255).
  EXPECT_NE(std::string(32, bytes1[0]), bytes1);

  base::NonAllocatingRandomBitGenerator generator;
  EXPECT_NE(0u, generator() | generator());
}

}  // namespace

