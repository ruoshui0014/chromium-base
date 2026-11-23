// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Minimal "another project" that consumes the chromium_base library through
// xmake (see xmake.lua next to this file).  It deliberately touches several
// subsystems so that a broken integration (missing headers, wrong C++ standard,
// missing transitive packages, runtime mismatch) fails loudly.

#include <cstdio>
#include <string>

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
  std::printf("chromium_base consumer (xmake)\n");

  // base/strings
  Check(base::StrCat({std::string_view("base"), std::string_view("-consumer")}) ==
            "base-consumer",
        "StrCat");
  int value = 0;
  Check(base::StringToInt("123", &value) && value == 123, "StringToInt");

  // base/base64
  Check(base::Base64Encode("hello") == "aGVsbG8=", "Base64Encode");

  // base/json + base/values
  std::optional<base::Value::Dict> dict =
      base::JSONReader::ReadDict(R"({"name": "base", "count": 3})");
  Check(dict.has_value() && dict->FindInt("count").value_or(0) == 3,
        "JSONReader");

  // base/hash (BoringSSL through the xmake-repo package)
  Check(base::MD5String("abc") == "900150983cd24fb0d6963f7d28e17f72", "MD5");

  // base/files
  const base::FilePath path(FILE_PATH_LITERAL("C:\\dir\\file.txt"));
  Check(path.BaseName().value() == FILE_PATH_LITERAL("file.txt"), "FilePath");

  // base/time
  Check(base::Time::Now() > base::Time::UnixEpoch(), "Time");

  if (g_failures == 0) {
    std::printf("consumer: PASSED\n");
    return 0;
  }
  std::printf("consumer: FAILED (%d checks)\n", g_failures);
  return 1;
}
