// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// 用 base 库操作 JSON 的完整案例（base/values.h + base/json/*）。
//
// 覆盖 7 个方面：
//   1. 构造：base::Value::Dict / base::Value::List（含嵌套）
//   2. 序列化：WriteJson / WriteJsonWithOptions(OPTIONS_PRETTY_PRINT)
//   3. 解析：JSONReader::Read / ReadDict / ReadAndReturnValueWithError
//   4. 查询与遍历：FindString / FindInt / FindDict / FindList / range-for
//   5. 修改：Set / Remove / Append（嵌套修改）
//   6. 文件读写：JSONFileValueSerializer / JSONFileValueDeserializer
//   7. 类型化映射：JSONValueConverter<Config> → 普通结构体
//
// 构建运行（仓库根目录）：
//   xmake f -m release --runtimes=MD -y
//   xmake build base_json_demo
//   xmake run base_json_demo

#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/json/json_file_value_serializer.h"
#include "base/json/json_reader.h"
#include "base/json/json_value_converter.h"
#include "base/json/json_writer.h"
#include "base/values.h"

namespace {

int g_failures = 0;

void Section(const std::string& title) {
  std::cout << "\n=== " << title << " ===" << std::endl;
}

void Check(bool condition, const std::string& what) {
  std::cout << (condition ? "  [ok]   " : "  [FAIL] ") << what << std::endl;
  if (!condition) {
    ++g_failures;
  }
}

// ---------------------------------------------------------------------------
// 1. 构造：等价于下面这段 JSON
//
// {
//   "app": "chromium-base-json-demo",
//   "version": 3,
//   "debug": false,
//   "ratio": 0.75,
//   "endpoints": ["https://api.example.com", "https://backup.example.com"],
//   "retry": { "max_attempts": 5, "backoff_ms": 250 }
// }
// ---------------------------------------------------------------------------
base::Value::Dict BuildConfig() {
  base::Value::Dict retry;
  retry.Set("max_attempts", 5);
  retry.Set("backoff_ms", 250);

  base::Value::List endpoints;
  endpoints.Append("https://api.example.com");
  endpoints.Append("https://backup.example.com");

  base::Value::Dict config;
  config.Set("app", "chromium-base-json-demo");
  config.Set("version", 3);
  config.Set("debug", false);
  config.Set("ratio", 0.75);
  config.Set("endpoints", std::move(endpoints));
  config.Set("retry", std::move(retry));
  return config;
}

// ---------------------------------------------------------------------------
// 7. 类型化映射用的结构体。
//    每个嵌套类型都要提供 RegisterJSONConverter 静态函数。
// ---------------------------------------------------------------------------
struct RetryPolicy {
  int max_attempts = 0;
  int backoff_ms = 0;

  static void RegisterJSONConverter(
      base::JSONValueConverter<RetryPolicy>* converter) {
    converter->RegisterIntField("max_attempts", &RetryPolicy::max_attempts);
    converter->RegisterIntField("backoff_ms", &RetryPolicy::backoff_ms);
  }
};

struct Config {
  std::string app;
  int version = 0;
  bool debug = false;
  double ratio = 0.0;
  // 注意：这个版本的 JSONValueConverter 对字符串数组使用 unique_ptr 元素。
  std::vector<std::unique_ptr<std::string>> endpoints;
  RetryPolicy retry;

  static void RegisterJSONConverter(
      base::JSONValueConverter<Config>* converter) {
    converter->RegisterStringField("app", &Config::app);
    converter->RegisterIntField("version", &Config::version);
    converter->RegisterBoolField("debug", &Config::debug);
    converter->RegisterDoubleField("ratio", &Config::ratio);
    converter->RegisterRepeatedString("endpoints", &Config::endpoints);
    converter->RegisterNestedField("retry", &Config::retry);
  }
};

}  // namespace

int main() {
  // -------------------------------------------------------------------------
  Section("1. 构造 base::Value");
  // -------------------------------------------------------------------------
  base::Value root(BuildConfig());
  Check(root.is_dict(), "根节点是 dict");
  Check(root.GetDict().size() == 6, "根节点有 6 个字段");

  // -------------------------------------------------------------------------
  Section("2. 序列化");
  // -------------------------------------------------------------------------
  std::optional<std::string> compact = base::WriteJson(root);
  Check(compact.has_value(), "WriteJson 成功");
  if (!compact) {
    return 1;
  }
  std::cout << "  紧凑: " << *compact << std::endl;

  std::optional<std::string> pretty = base::WriteJsonWithOptions(
      root, base::JSONWriter::OPTIONS_PRETTY_PRINT);
  Check(pretty.has_value(), "WriteJsonWithOptions(pretty) 成功");
  if (pretty) {
    std::cout << *pretty;
  }

  // -------------------------------------------------------------------------
  Section("3. 解析");
  // -------------------------------------------------------------------------
  std::optional<base::Value> parsed = base::JSONReader::Read(*compact);
  Check(parsed.has_value(), "JSONReader::Read 成功");
  Check(parsed && *parsed == root, "解析结果与原始 Value 相等（往返一致）");

  std::optional<base::Value::Dict> parsed_dict =
      base::JSONReader::ReadDict(*compact);
  Check(parsed_dict.has_value(), "JSONReader::ReadDict 成功");

  // 坏 JSON 的错误诊断（带行列号）。
  const std::string bad_json = R"({"a": 1, })";
  auto bad = base::JSONReader::ReadAndReturnValueWithError(bad_json);
  Check(!bad.has_value(), "坏 JSON 解析失败");
  if (!bad.has_value()) {
    std::cout << "  错误信息: " << bad.error().ToString() << std::endl;
  }

  if (!parsed) {
    return 1;
  }

  // -------------------------------------------------------------------------
  Section("4. 查询与遍历");
  // -------------------------------------------------------------------------
  const base::Value::Dict& dict = parsed->GetDict();
  const std::string* app = dict.FindString("app");
  Check(app && *app == "chromium-base-json-demo", "FindString(app)");

  std::optional<int> version = dict.FindInt("version");
  Check(version && *version == 3, "FindInt(version)");

  std::optional<bool> debug = dict.FindBool("debug");
  Check(debug && !*debug, "FindBool(debug)");

  std::optional<double> ratio = dict.FindDouble("ratio");
  Check(ratio && *ratio == 0.75, "FindDouble(ratio)");

  const base::Value::List* endpoints = dict.FindList("endpoints");
  Check(endpoints && endpoints->size() == 2, "FindList(endpoints) 有 2 个元素");
  if (endpoints) {
    for (const base::Value& item : *endpoints) {
      std::cout << "  endpoint: " << item.GetString() << std::endl;
    }
  }

  const base::Value::Dict* retry = dict.FindDict("retry");
  Check(retry && retry->FindInt("max_attempts").value_or(0) == 5,
        "FindDict(retry).max_attempts == 5");

  Check(dict.FindString("missing") == nullptr, "不存在的 key 返回 nullptr");

  // -------------------------------------------------------------------------
  Section("5. 修改");
  // -------------------------------------------------------------------------
  base::Value::Dict& mutable_dict = parsed->GetDict();
  mutable_dict.Set("version", 4);
  mutable_dict.FindList("endpoints")->Append("https://third.example.com");
  mutable_dict.FindDict("retry")->Set("max_attempts", 8);
  const bool removed = mutable_dict.Remove("debug");

  Check(mutable_dict.FindInt("version").value_or(0) == 4, "version 改成 4");
  Check(mutable_dict.FindList("endpoints")->size() == 3, "endpoints 追加到 3 个");
  Check(mutable_dict.FindDict("retry")->FindInt("max_attempts").value_or(0) == 8,
        "retry.max_attempts 改成 8");
  Check(removed && !mutable_dict.contains("debug"), "删除 debug 字段");

  std::optional<std::string> modified = base::WriteJson(*parsed);
  Check(modified.has_value(), "修改后重新序列化成功");
  if (modified) {
    std::cout << "  修改后: " << *modified << std::endl;
  }

  // -------------------------------------------------------------------------
  Section("6. 文件读写");
  // -------------------------------------------------------------------------
  base::FilePath temp_dir;
  if (!base::GetTempDir(&temp_dir)) {
    std::cout << "  [FAIL] GetTempDir" << std::endl;
    return 1;
  }
  const base::FilePath path =
      temp_dir.Append(FILE_PATH_LITERAL("chromium_base_json_demo.json"));

  JSONFileValueSerializer serializer(path);
  Check(serializer.Serialize(root), "JSONFileValueSerializer::Serialize");

  JSONFileValueDeserializer deserializer(path);
  int error_code = 0;
  std::string error_message;
  std::unique_ptr<base::Value> from_file =
      deserializer.Deserialize(&error_code, &error_message);
  Check(from_file != nullptr, "JSONFileValueDeserializer::Deserialize");
  if (!from_file) {
    std::cout << "  error " << error_code << ": " << error_message << std::endl;
  } else {
    Check(*from_file == root, "文件内容与内存中的 Value 相等");
  }
  Check(base::DeleteFile(path), "删除临时文件");

  // -------------------------------------------------------------------------
  Section("7. JSONValueConverter → 结构体");
  // -------------------------------------------------------------------------
  base::JSONValueConverter<Config> converter;
  Config config;
  Check(converter.Convert(root, &config), "converter.Convert 成功");
  Check(config.app == "chromium-base-json-demo", "app");
  Check(config.version == 3, "version");
  Check(!config.debug, "debug");
  Check(config.ratio == 0.75, "ratio");
  Check(config.endpoints.size() == 2 && config.endpoints[1] &&
            *config.endpoints[1] == "https://backup.example.com",
        "endpoints[1]");
  Check(config.retry.max_attempts == 5 && config.retry.backoff_ms == 250,
        "嵌套 retry 字段");

  // 反例：字段类型不对时 Convert 返回 false。
  base::Value::Dict wrong = BuildConfig();
  wrong.Set("version", "not-a-number");
  base::Value wrong_root(std::move(wrong));
  Config unused;
  Check(!converter.Convert(wrong_root, &unused), "类型不匹配时 Convert 失败");

  // -------------------------------------------------------------------------
  std::cout << (g_failures == 0 ? "\n全部检查通过" : "\n有检查失败")
            << " (failures=" << g_failures << ")" << std::endl;
  return g_failures == 0 ? 0 : 1;
}
