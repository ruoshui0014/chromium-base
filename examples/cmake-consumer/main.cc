// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Minimal CMake consumer of the installed chromium-base SDK (produced by
// tools/make_sdk.py).  It relies only on the exported CMake package, so it
// exercises the include layout, the public compile definitions/options and the
// bundled dependency libraries.

#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

#include "base/base64.h"
#include "base/files/file_path.h"
#include "base/hash/md5.h"
#include "base/json/json_reader.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "base/values.h"

namespace {

int g_failures = 0;

void Check(bool condition, const char* what) {
  if (!condition) {
    std::printf("FAIL: %s\n", what);
    ++g_failures;
  }
}

}  // namespace

int main() {
  std::printf("chromium_base consumer (cmake)\n");

  Check(base::StrCat({std::string_view("base"), std::string_view("-cmake")}) ==
            "base-cmake",
        "StrCat");
  int value = 0;
  Check(base::StringToInt("42", &value) && value == 42, "StringToInt");
  Check(base::Base64Encode("hello") == "aGVsbG8=", "Base64Encode");
  Check(base::MD5String("abc") == "900150983cd24fb0d6963f7d28e17f72", "MD5");

  std::optional<base::Value::Dict> dict =
      base::JSONReader::ReadDict(R"({"answer": 42})");
  Check(dict.has_value() && dict->FindInt("answer").value_or(0) == 42,
        "JSONReader");

  const base::FilePath path(FILE_PATH_LITERAL("C:\\dir\\file.txt"));
  Check(path.BaseName().value() == FILE_PATH_LITERAL("file.txt"), "FilePath");
  Check(base::Time::Now() > base::Time::UnixEpoch(), "Time");

  if (g_failures == 0) {
    std::printf("consumer: PASSED\n");
    return 0;
  }
  std::printf("consumer: FAILED (%d checks)\n", g_failures);
  return 1;
}
