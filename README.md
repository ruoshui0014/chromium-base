# chromium-base —— 从 Chromium 裁剪出的独立 base 源码库（xmake 构建）

本仓库把 **Chromium 120.0.6099.299** 的 `//base` 模块从完整的 Chromium 检出中裁剪出来，
做成一个可以独立编译、独立测试的 C++20 源码库，并把构建系统 **从 GN 换成 xmake**。

- 上游来源：`E:\src\chromium120.0.6099.299\src\base`（Chromium 120.0.6099.299）
- 目标平台：**Windows x64**（编译器必须是 clang-cl，上游 `base/BUILD.gn` 里明确
  `assert(!is_win || is_clang, "only clang-cl is supported on Windows")`）
- 构建产物：`base.lib`（静态库）+ `absl.lib` + `base_tests.exe` + `base_smoke.exe`

## 当前状态（已验证）

| 项目 | 结果 |
| --- | --- |
| `base.lib` 编译 + 归档 | ✅ 通过（416 个 base 翻译单元 + abseil + 5 个 shim/替换实现） |
| `base_tests.exe`（googletest） | ✅ 72 个用例，**71 通过 / 1 跳过**（跳过项为仅 Debug 生效的 ThreadChecker 检查） |
| `base_smoke.exe`（不依赖 googletest） | ✅ 通过 |
| 一键脚本 `build.ps1` | ✅ 配置 + 编译 + 运行全部测试 |
| 全量重建（删除 build/ 后） | ✅ 可复现 |

## 快速开始

环境要求：

- [xmake](https://xmake.io) ≥ 2.9（本机为 3.1.1）
- Visual Studio 2022（MSVC 14.4x 工具集 + Windows SDK 10.0.26100；xmake 的
  clang-cl 工具链会自动加载 VS 环境来提供 MSVC 头文件/库）
- **clang-cl**（Chromium 自带 LLVM，或任意 LLVM ≥ 17）。查找顺序：
  `-ClangDir` 参数 → `$env:BASE_LLVM_DIR` → `tools/llvm/bin` → Chromium 检出里的
  `third_party/llvm-build/Release+Asserts/bin` → `PATH`

```powershell
.\build.ps1                 # 配置 + 编译 + 运行测试
.\build.ps1 -Clean          # 先清理再全量重建
.\build.ps1 -Jobs 8         # 限制并行度
```

也可以直接用 xmake：

```powershell
# 先把 clang-cl 所在目录加入 PATH
$env:PATH = "$env:BASE_LLVM_DIR;$env:PATH"
xmake f -m release -y
xmake build -j 16 base base_tests base_smoke
xmake run base_tests          # 或 .\build\tests\base_tests.exe
```

## 目录结构

```
base/           裁剪后的 Chromium //base 源码（416 个 .cc + 全部头文件）
  third_party/  base 自带的第三方代码：double_conversion / cityhash /
                cityhash_v103 / superfasthash / nspr / icu_utf（仅头文件）
build/          xmake 构建输出目录（不提交；注意 Chromium 原来的 build/ 头文件
                已挪到 build_config/，避免与输出目录冲突）
build_config/   Chromium 的 build/build_config.h 与 build/buildflag.h
gen/            GN 原本在构建时生成的头文件（*_buildflags.h 等），
                由 tools/gen_config.py 生成
shims/          裁剪后仍被引用的少量符号的替代实现（tracing / partition_alloc）
testing/        Chromium 的 gtest/gmock 转发头（test_only）
tests/          测试：googletest 用例 + 无依赖冒烟测试
third_party/
  abseil-cpp/   absl（//base 的容器/字符串依赖）
  boringssl/    BoringSSL 的**极简替身**（4 个头 + CNG 实现），非完整 BoringSSL
  googletest/   googletest/src（Chromium DEPS 固定版本，用于测试）
  modp_b64/     base64 依赖
  zlib/         zlib 的**极简替身**（只实现 crc32_z）
tools/          抽取/生成/诊断脚本
xmake.lua       构建脚本（替换 base/BUILD.gn 的 5472 行）
build.ps1       一键构建 + 测试
LICENSE.chromium 上游 Chromium 的 BSD-3 许可证
```

## 裁剪说明（与上游 `base/BUILD.gn` 的差异）

裁剪目标：保留 Windows 上真正会编译的那部分 `//base`，去掉需要重量级
Chromium 基础设施（perfetto、PartitionAlloc、ICU、Rust、libc++）的子系统，
并且**尽量不改上游源码**——优先通过构建开关 + 替身实现来解决。

| 子系统 | 处理方式 | 原因 / 影响 |
| --- | --- | --- |
| 翻译单元清单 | 直接取自 GN 产物 `out/clang_x64_release/obj/base/base.ninja`（Windows x64 official release 的 448 个 TU），见 `tools/base_sources_win_x64_release.txt` | 与上游编译集合一致，不是手工挑的 |
| `enable_base_tracing = false` | 去掉 `base/trace_event/**`、`base/tracing/**`，改用上游的 `trace_event/trace_event_stub.cc` + `shims/trace_event_disabled.cc` | 该开关对应上游 GN 的 else 分支；避免引入 perfetto/protobuf。`TRACE_EVENT` 宏编译为 no-op |
| `use_partition_alloc = false` | 去掉 `base/allocator/**`、`base/sampling_heap_profiler/**`；保留 partition_alloc **头文件**（`raw_ptr` 需要）并加 `shims/partition_alloc_disabled.cc` | 免去编译/链接整个 PartitionAlloc；`raw_ptr` 退化为 no-op 实现，`malloc` 由 CRT 提供 |
| BoringSSL | 用 4 个兼容头 + Windows CNG（bcrypt）实现 MD5 / SHA-1 / SHA-256 / RAND_bytes / CRYPTO_memcmp | 完整 BoringSSL 有 135 MB，base 只用到 5 个函数；`tests/crypto_hash_test.cc` 用标准测试向量验证 |
| zlib | 只实现 `crc32_z`（`base/metrics/crc32.cc` 唯一用到的符号） | 避免为一张 CRC 表引入整个 zlib |
| Rust JSON 解析器 | `base/json/json_reader.cc` 改为 C++ 实现（复用上游已有的 `internal::JSONParser` 回退路径） | 上游 120 默认走 Rust `serde_json_lenient`；该文件是唯一的 Rust 依赖点，替换后行为与原 C++ 路径一致 |
| Rust 日志桥 | `gen/base/logging/rust_logger.rs.h` 提供 `init_rust_log_crate()` 的 no-op 内联实现 | `base/logging.cc` 无条件调用它；没有 Rust 代码时无需初始化 |
| ICU / i18n | 未包含（`//base:i18n` 是独立 GN target） | `//base:base` 本身不依赖 ICU，只依赖 `base/third_party/icu/icu_utf.h`（纯头文件，已保留） |
| libc++ | 使用 MSVC STL + `/MT` | Chromium 官方用自带 libc++，但 libc++ 需要额外编译/打包库；base 的公开接口与 STL 实现无关 |
| 平台代码 | 只编译 Windows 分支（`_win.cc`、`win/**`） | 抽取自 Windows x64 的 GN 目标；android/apple/fuchsia/posix 源文件未纳入 |
| `base/test/`、fuzzer、perftests | 未包含 | 它们是独立的 GN target；测试模块由 `tests/` 用 googletest 重写 |

裁剪带来的**行为差异**（都已文档化，并尽量用测试覆盖）：

1. 没有 trace event / heap profiler：`TRACE_EVENT*` 为空操作，
   `HistogramScope::GetFlowId()` 返回 `std::nullopt`，线程名不再进 heap profiler。
   （对应函数见 `shims/trace_event_disabled.cc`）
2. 没有 PartitionAlloc：`raw_ptr` 不做事（不检测悬垂指针），`PartitionAllocSupport` 相关
   代码不参与编译；`partition_alloc::ReleaseReservation()` 为空实现。
3. 没有 ICU 的 `//base:i18n`（如 `base::i18n::StringComparator`），但字符串/UTF-8
   转换（`base/strings/utf_*`）不受影响。
4. Release-only 配置（`NDEBUG` + `OFFICIAL_BUILD`）：`DCHECK`、`ThreadChecker`、
   `SequenceChecker` 的检查在运行时失效（与 Chromium release 行为一致）。

## GN → xmake 映射

| GN | xmake | 说明 |
| --- | --- | --- |
| `//base:base`（component/static_library） | `target("base")` (`static`) | `base/*.cc` + `base/**/*.cc` + shims |
| `//third_party/abseil-cpp:absl` | `target("absl")` | 全部非测试 TU |
| `//base:base_unittests` | `target("base_tests")` | `tests/*.cc` + gtest |
| `//testing/gtest`、`//testing/gmock` | `target("gtest")` | `gtest-all.cc` + `gmock-all.cc` |
| `//base:base_static` | 并入 `target("base")` | `base_switches.cc` 等 |
| `//base/third_party/*` | 并入 `target("base")` | double_conversion、cityhash、superfasthash、nspr |
| GN `buildflag_header` 目标 | `gen/**/*buildflags.h` | 由 `tools/gen_config.py` 生成 |
| `build/config/compiler:*` 等编译参数 | `BASE_CXXFLAGS` / `BASE_DEFINES` | 逐条对照 `base.ninja` 手写，去掉 LTO/PGO/clang 插件/`-Werror` |

编译参数来源：`out/clang_x64_release/obj/base/base.ninja` 里 `//base:base` 目标级别的
`defines` / `include_dirs` / `cflags` / `cflags_cc`，以及 `toolchain.ninja` 里的
`clang-cl` 命令行（MSVC 头文件与 Windows SDK 的 `-imsvc` 路径由 xmake 的 clang-cl
工具链自动提供）。

`BASE_CXXFLAGS` 里**刻意保留**了影响语义的开关（`/GR-`、`/Zc:twoPhase`、`/MT`、
`-fno-delete-null-pointer-checks`、`-fmsc-version=1934` 等），**刻意去掉**了只服务于
Chromium CI 的东西：`-flto=thin`、`-fprofile-use`(PGO)、`find-bad-constructs`/
`raw-ptr-plugin`/`unsafe-buffers` 插件、`/WX`、`/guard:cf`、libc++ 相关宏。

## 生成文件（gen/）

Chromium 的 `//base` 无法脱离这些 GN 生成头编译：

- `gen/base/*_buildflags.h`、`gen/build/*_buildflags.h`、
  `gen/build/config/compiler/compiler_buildflags.h`、
  `gen/base/allocator/partition_allocator/src/partition_alloc/buildflags.h`
- `gen/base/check_version_internal.h`（`base/check.cc` 需要，值为 120/121）
- `gen/base/generated_build_date.h`
- `gen/base/logging/rust_logger.rs.h`（Rust 日志桥的替代）

`tools/buildflags.py` 是 **GN 生成值的快照**（`tools/snapshot_buildflags.py` 产生），
`tools/gen_config.py` 在其上应用本仓库的裁剪开关（`OVERRIDES`）后写出 `gen/`。
重新生成：

```powershell
python tools/gen_config.py
```

## 工具脚本

| 脚本 | 作用 |
| --- | --- |
| `tools/extract_from_chromium.py` | 从 Chromium 检出重新抽取源码（包含 TU 清单的来源、裁剪规则、额外依赖） |
| `tools/snapshot_buildflags.py` | 从 GN 的 `gen/` 快照出 `tools/buildflags.py`（迁移用，一次性） |
| `tools/gen_config.py` | 生成 `gen/`（可重复执行） |
| `tools/probe_compile.py` | 并行编译全部 TU 并汇总**所有**错误（xmake 遇错即停，排错时很有用） |

## 测试

| 测试文件 | 覆盖范围 |
| --- | --- |
| `tests/strings_test.cc` | StrCat、StringPrintf(absl)、数字/UTF 转换、Split、Base64/Base64Url、Contains/Join |
| `tests/files_test.cc` | FilePath 语义、ScopedTempDir、读写/Seek、FileEnumerator、目录操作 |
| `tests/time_test.cc` | TimeDelta、Time/TimeTicks、Sleep、ElapsedTimer、Go 风格 duration 解析、Explode 往返 |
| `tests/json_values_test.cc` | JSONReader（dict/list/错误行号）、Chromium 扩展、JSONWriter、Value 深拷贝 |
| `tests/task_test.cc` | ThreadPool 投递/延时/Flush、RunLoop、Timer、当前线程 TaskRunner |
| `tests/threading_sync_test.cc` | WaitableEvent（手动/自动复位、跨线程）、Lock+CondVar、Thread、ThreadChecker、SequenceChecker、SimpleThread |
| `tests/memory_test.cc` | RefCounted/scoped_refptr、WeakPtr、raw_ptr/raw_ref、span、Unsafe/ReadOnly 共享内存 |
| `tests/crypto_hash_test.cc` | MD5/SHA-1/SHA-256 标准向量（验证 CNG 替身）、base::Hash、RandUint64/RandBytes |
| `tests/misc_test.cc` | Version、UUID、CommandLine、Environment、SysInfo、StackTrace、NativeLibrary、ObserverList、CheckedNumeric、Pickle、Token、Process、Histogram/FieldTrial、ScopedHandle、Location |
| `tests/smoke/smoke.cc` | 不依赖 googletest 的冒烟测试（字符串/文件/时间/MD5） |

## 已知限制

- 只支持 Windows x64 + clang-cl；POSIX 分支未纳入（源文件缺失，需重新抽取）。
- 只有 Release 配置；`mode.debug` 规则虽然存在，但 debug 下 `DCHECK` 相关的
  行为未验证。
- 无 tracing/PartitionAlloc/ICU/Rust，见上面「行为差异」。
- 未包含 `base/test/`（`TestSuite`、`TaskEnvironment` 等）；测试入口在
  `tests/test_main.cc` 中自建等价的最小全局状态。
- `base.lib` 约 78 MB、`absl.lib` 约 31 MB（含 `/Z7` 调试信息）。
