// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Dependency free smoke test for the standalone //base library.
//
// Unlike base_tests (googletest), this binary links nothing but //base and the
// C runtime, which makes it the quickest way to verify that a freshly built
// base.lib is usable.  It is also a minimal example of embedding //base.
//
// Exit code 0 means all checks passed.

#include <cstdio>
#include <string>

#include "base/base64.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/hash/md5.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"

namespace {

int g_failures = 0;

#define CHECK_THAT(condition)                                             \
  do {                                                                    \
    if (!(condition)) {                                                   \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);    \
      ++g_failures;                                                       \
    }                                                                     \
  } while (false)

void CheckStrings() {
  CHECK_THAT(base::StrCat({"base", "-", "smoke"}) == "base-smoke");
  CHECK_THAT(base::NumberToString(2024) == "2024");
  CHECK_THAT(base::UTF8ToWide("h\xc3\xa9llo") == L"h\u00e9llo");

  const std::string encoded = base::Base64Encode("hello");
  CHECK_THAT(encoded == "aGVsbG8=");
  std::string decoded;
  CHECK_THAT(base::Base64Decode(encoded, &decoded));
  CHECK_THAT(decoded == "hello");
}

void CheckFiles() {
  base::ScopedTempDir temp_dir;
  CHECK_THAT(temp_dir.CreateUniqueTempDir());

  const base::FilePath file_path =
      temp_dir.GetPath().Append(FILE_PATH_LITERAL("smoke.txt"));
  CHECK_THAT(base::WriteFile(file_path, "smoke test"));

  std::string contents;
  CHECK_THAT(base::ReadFileToString(file_path, &contents));
  CHECK_THAT(contents == "smoke test");
  CHECK_THAT(file_path.BaseName().value() == FILE_PATH_LITERAL("smoke.txt"));
}

void CheckTime() {
  const base::Time now = base::Time::Now();
  CHECK_THAT(now > base::Time());
  CHECK_THAT(base::TimeDelta(base::Milliseconds(1500)).InMilliseconds() == 1500);
  CHECK_THAT(base::Time::FromTimeT(1000000000).ToTimeT() == 1000000000);
}

void CheckCrypto() {
  // Validates the BoringSSL -> Windows CNG shim.
  CHECK_THAT(base::MD5String("abc") == "900150983cd24fb0d6963f7d28e17f72");
  CHECK_THAT(base::MD5String("") == "d41d8cd98f00b204e9800998ecf8427e");
}

}  // namespace

int main() {
  std::printf("base smoke test\n");
  CheckStrings();
  CheckFiles();
  CheckTime();
  CheckCrypto();

  if (g_failures == 0) {
    std::printf("base_smoke: PASSED\n");
    return 0;
  }
  std::printf("base_smoke: FAILED (%d checks)\n", g_failures);
  return 1;
}
