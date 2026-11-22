// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Tests for base/json and base/values.  This also covers the C++ JSON reader
// that replaces upstream's Rust serde_json_lenient bridge.

#include <string>

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace {

TEST(JsonTest, ReadDict) {
  std::optional<base::Value::Dict> dict = base::JSONReader::ReadDict(
      R"({"name": "base", "count": 3, "ok": true,
          "list": [1, 2.5, null], "nested": {"x": "y"}})");
  ASSERT_TRUE(dict);

  EXPECT_EQ("base", *dict->FindString("name"));
  EXPECT_EQ(3, *dict->FindInt("count"));
  EXPECT_TRUE(*dict->FindBool("ok"));

  const base::Value::List* list = dict->FindList("list");
  ASSERT_TRUE(list);
  ASSERT_EQ(3u, list->size());
  EXPECT_EQ(1, (*list)[0].GetInt());
  EXPECT_DOUBLE_EQ(2.5, (*list)[1].GetDouble());
  EXPECT_TRUE((*list)[2].is_none());

  const base::Value::Dict* nested = dict->FindDict("nested");
  ASSERT_TRUE(nested);
  EXPECT_EQ("y", *nested->FindString("x"));
}

TEST(JsonTest, ReadList) {
  std::optional<base::Value::List> list =
      base::JSONReader::ReadList(R"([1, "two", false])");
  ASSERT_TRUE(list);
  ASSERT_EQ(3u, list->size());
  EXPECT_EQ(1, (*list)[0].GetInt());
  EXPECT_EQ("two", (*list)[1].GetString());
}

TEST(JsonTest, InvalidJson) {
  EXPECT_FALSE(base::JSONReader::Read("{"));
  EXPECT_FALSE(base::JSONReader::Read("{"));

  base::JSONReader::Result result =
      base::JSONReader::ReadAndReturnValueWithError("{ \"a\": }");
  ASSERT_FALSE(result.has_value());
  const base::JSONReader::Error& error = result.error();
  EXPECT_FALSE(error.message.empty());
  EXPECT_GT(error.line, 0);
  EXPECT_GT(error.column, 0);
}

TEST(JsonTest, ChromiumExtensions) {
  // JSON_PARSE_CHROMIUM_EXTENSIONS enables comments, newlines and \x escapes,
  // but not trailing commas.
  std::optional<base::Value> value = base::JSONReader::Read(
      R"({"a": 1, /* comment */ "b": [2, 3]})");
  ASSERT_TRUE(value);
  EXPECT_EQ(1, *value->GetDict().FindInt("a"));

  // Strict parsing rejects the same input.
  EXPECT_FALSE(base::JSONReader::Read(R"({"a": 1, /* comment */ "b": 2})",
                                      base::JSON_PARSE_RFC));

  // Trailing commas need JSON_ALLOW_TRAILING_COMMAS explicitly.
  EXPECT_FALSE(base::JSONReader::Read(R"({"a": 1,})"));
  EXPECT_TRUE(base::JSONReader::Read(
      R"({"a": 1,})",
      base::JSON_PARSE_CHROMIUM_EXTENSIONS | base::JSON_ALLOW_TRAILING_COMMAS));
}

TEST(JsonTest, Writer) {
  base::Value::Dict dict;
  dict.Set("a", 1);
  dict.Set("b", "two");
  base::Value::List list;
  list.Append(true);
  dict.Set("c", std::move(list));

  std::string json;
  ASSERT_TRUE(base::JSONWriter::Write(dict, &json));
  EXPECT_EQ(R"({"a":1,"b":"two","c":[true]})", json);

  std::string pretty;
  ASSERT_TRUE(base::JSONWriter::WriteWithOptions(
      dict, base::JSONWriter::OPTIONS_PRETTY_PRINT, &pretty));
  EXPECT_NE(std::string::npos, pretty.find('\n'));
}

TEST(JsonTest, RoundTrip) {
  base::Value::Dict original;
  original.Set("int", 42);
  original.Set("double", 0.5);
  original.Set("string", "v");
  base::Value::List arr;
  arr.Append(1);
  arr.Append("x");
  original.Set("arr", std::move(arr));

  std::string json;
  ASSERT_TRUE(base::JSONWriter::Write(original, &json));
  std::optional<base::Value> parsed = base::JSONReader::Read(json);
  ASSERT_TRUE(parsed);
  EXPECT_EQ(original, parsed->GetDict());
}

TEST(ValuesTest, DictAndList) {
  base::Value::Dict dict;
  dict.Set("a", 1);
  dict.Set("b", 2);
  EXPECT_EQ(2u, dict.size());
  EXPECT_TRUE(dict.contains("a"));

  base::Value::Dict copy = dict.Clone();
  copy.Set("a", 3);
  EXPECT_EQ(1, *dict.FindInt("a"));
  EXPECT_EQ(3, *copy.FindInt("a"));

  dict.Remove("b");
  EXPECT_EQ(1u, dict.size());

  base::Value::List list;
  list.Append(1);
  list.Append("two");
  list.Append(base::Value::Dict().Set("k", "v"));
  ASSERT_EQ(3u, list.size());
  EXPECT_TRUE(list[2].is_dict());
}

TEST(ValuesTest, SerializationWithBinary) {
  base::Value::Dict dict;
  dict.Set("bin", base::Value(base::Value::BlobStorage{1, 2, 3}));

  // Binary values are not representable in JSON: writing fails unless the
  // caller opts into dropping them.
  std::string json;
  EXPECT_FALSE(base::JSONWriter::Write(dict, &json));

  ASSERT_TRUE(base::JSONWriter::WriteWithOptions(
      dict, base::JSONWriter::OPTIONS_OMIT_BINARY_VALUES, &json));
  EXPECT_EQ("{}", json);
}

}  // namespace

