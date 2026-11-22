// Copyright 2012 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Trimmed variant of //base/json/json_reader.cc for the standalone build.
//
// Upstream (Chromium 120) routes JSONReader through a Rust
// (serde_json_lenient) implementation when the kUseRustJsonParser feature is
// enabled, and only keeps the C++ JSONParser path for NaCl.  Rust is not part
// of this trimmed repository, so the C++ parser is used unconditionally.  The
// public API and the parse results are identical to upstream's C++ path.

#include "base/json/json_reader.h"

#include <string_view>
#include <utility>

#include "base/json/json_parser.h"
#include "base/types/expected.h"
#include "base/values.h"

namespace base {

// static
std::optional<Value> JSONReader::Read(std::string_view json,
                                      int options,
                                      size_t max_depth) {
  internal::JSONParser parser(options, max_depth);
  return parser.Parse(json);
}

// static
std::optional<Value::Dict> JSONReader::ReadDict(std::string_view json,
                                                int options,
                                                size_t max_depth) {
  std::optional<Value> value = Read(json, options, max_depth);
  if (!value || !value->is_dict()) {
    return std::nullopt;
  }
  return std::move(*value).TakeDict();
}

// static
std::optional<Value::List> JSONReader::ReadList(std::string_view json,
                                                int options,
                                                size_t max_depth) {
  std::optional<Value> value = Read(json, options, max_depth);
  if (!value || !value->is_list()) {
    return std::nullopt;
  }
  return std::move(*value).TakeList();
}

// static
JSONReader::Result JSONReader::ReadAndReturnValueWithError(
    std::string_view json,
    int options) {
  internal::JSONParser parser(options);
  std::optional<Value> value = parser.Parse(json);
  if (!value) {
    Error error;
    error.message = parser.GetErrorMessage();
    error.line = parser.error_line();
    error.column = parser.error_column();
    return base::unexpected(std::move(error));
  }
  return std::move(*value);
}

// static
bool JSONReader::UsingRust() {
  // The Rust parser is not part of the standalone //base.
  return false;
}

}  // namespace base
