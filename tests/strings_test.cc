// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Tests for base/strings, base/base64* and the number/UTF conversions.

#include <string>
#include <string_view>
#include <vector>

#include "base/base64.h"
#include "base/base64url.h"
#include "base/containers/contains.h"
#include "base/containers/span.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace {

TEST(StringsTest, StrCat) {
  EXPECT_EQ("abc", base::StrCat({std::string_view("a"), std::string_view("b"),
                                 std::string_view("c")}));
  EXPECT_EQ("a-1", base::StrCat({std::string_view("a-"),
                                 std::string_view(base::NumberToString(1))}));
}

TEST(StringsTest, StringPrintf) {
  // Chromium 120 implements base::StringPrintf on top of absl::StrFormat, so
  // the format string must be a compile time constant.
  EXPECT_EQ("42", base::StringPrintf("%d", 42));
  EXPECT_EQ("x=1.5", base::StringPrintf("x=%s", "1.5"));
}

TEST(StringsTest, NumberConversions) {
  int i = 0;
  EXPECT_TRUE(base::StringToInt("123", &i));
  EXPECT_EQ(123, i);
  EXPECT_FALSE(base::StringToInt("12x", &i));

  EXPECT_EQ("123", base::NumberToString(123));
  EXPECT_EQ("-7", base::NumberToString(-7));

  double d = 0;
  EXPECT_TRUE(base::StringToDouble("3.25", &d));
  EXPECT_DOUBLE_EQ(3.25, d);
  // double-conversion is what produces this representation.
  EXPECT_EQ("3.25", base::NumberToString(3.25));
  // NumberToString(double) is implemented with double-conversion.\n  EXPECT_EQ("0.1", base::NumberToString(0.1));
}

TEST(StringsTest, StringSplit) {
  std::vector<std::string> parts = base::SplitString(
      "a,b,c", ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL);
  ASSERT_EQ(3u, parts.size());
  EXPECT_EQ("a", parts[0]);
  EXPECT_EQ("c", parts[2]);

  parts = base::SplitString("  a  b ", " ", base::TRIM_WHITESPACE,
                            base::SPLIT_WANT_NONEMPTY);
  ASSERT_EQ(2u, parts.size());
  EXPECT_EQ("a", parts[0]);
  EXPECT_EQ("b", parts[1]);
}

TEST(StringsTest, StringUtil) {
  EXPECT_TRUE(base::StartsWith("foobar", "foo"));
  EXPECT_TRUE(base::EndsWith("foobar", "bar"));
  EXPECT_EQ("FOO", base::ToUpperASCII("foo"));
  EXPECT_EQ("foo", base::ToLowerASCII("FOO"));
  EXPECT_EQ("abc", base::TrimWhitespaceASCII("  abc \t", base::TRIM_ALL));

}

TEST(StringsTest, UtfConversions) {
  EXPECT_EQ(L"h\u00e9llo", base::UTF8ToWide("h\xc3\xa9llo"));
  EXPECT_EQ("h\xc3\xa9llo", base::WideToUTF8(L"h\u00e9llo"));
  // U+1F600, outside the BMP.
  const std::string emoji = "\xf0\x9f\x98\x80";
  EXPECT_EQ(emoji, base::WideToUTF8(base::UTF8ToWide(emoji)));
}

TEST(StringsTest, Base64) {
  // Base64Encode(std::string_view) and the raw byte overload both exist.
  EXPECT_EQ("aGVsbG8=", base::Base64Encode("hello"));
  EXPECT_EQ("aGVsbG8=",
            base::Base64Encode(base::as_byte_span(std::string_view("hello"))));

  std::string decoded;
  ASSERT_TRUE(base::Base64Decode("aGVsbG8=", &decoded));
  EXPECT_EQ("hello", decoded);

  std::string url;
  base::Base64UrlEncode("hello?", base::Base64UrlEncodePolicy::INCLUDE_PADDING,
                        &url);
  EXPECT_EQ("aGVsbG8_", url);
  ASSERT_TRUE(base::Base64UrlDecode(url,
                                    base::Base64UrlDecodePolicy::REQUIRE_PADDING,
                                    &decoded));
  EXPECT_EQ("hello?", decoded);
}

TEST(StringsTest, ContainsAndJoin) {
  std::vector<std::string> v = {"a", "b"};
  EXPECT_TRUE(base::Contains(v, "a"));
  EXPECT_FALSE(base::Contains(v, "c"));
  EXPECT_EQ("a-b", base::JoinString(v, "-"));
  EXPECT_EQ(2u, std::string_view("hello").find("ll"));
}

}  // namespace






