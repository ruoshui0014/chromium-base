# chromium-base —— 从 Chromium 裁剪出的独立 base 源码库（xmake 构建）

本仓库把 **Chromium 120.0.6099.299** 的 `//base` 模块从完整的 Chromium 检出中裁剪出来，
做成一个可以独立编译、独立测试的 C++20 源码库，并把构建系统 **从 GN 换成 xmake**。

- 上游来源：`E:\src\chromium120.0.6099.299\src\base`（Chromium 120.0.6099.299）
- 目标平台：**Windows x64**（编译器必须是 clang-cl，上游 `base/BUILD.gn` 里明确
  `assert(!is_win || is_clang, "only clang-cl is supported on Windows")`）
- 构建产物：`chromium_base.lib`（静态库）+ `base_tests.exe` + `base_smoke.exe`
- 对外用法：`includes("base.lua")` + `add_deps("chromium_base")`，或生成 SDK 供
  CMake / pkg-config 使用（见「作为源码库被其他项目使用」）

## 当前状态（已验证）

| 项目 | 结果 |
| --- | --- |
| 第三方依赖 | ✅ 5 个来自 **xmake-repo**（abseil / zlib / double-conversion / BoringSSL / gtest），只有仓库里没有的 3 个才 vendored |
| `chromium_base.lib` 编译 + 归档 | ✅ 通过（408 个 base 翻译单元） |
| `base_tests.exe`（gtest） | ✅ 72 个用例，**71 通过 / 1 跳过**（跳过项为仅 Debug 生效的 ThreadChecker 检查） |
| `base_smoke.exe`（不依赖 googletest） | ✅ 通过 |
| 一键脚本 `build.ps1` | ✅ 配置 + 编译 + 运行全部测试 |
| 全量重建（删除 build/ 后） | ✅ 可复现 |
| **被其他工程消费** | ✅ 两种方式都验证通过：xmake 源码集成（`examples/xmake-consumer`）、SDK + CMake `find_package`（`examples/cmake-consumer`）；一键验证 `tools/verify_consumers.ps1` |
| **RunLoop 任务示例** | ✅ `examples/run_loop`：`base_run_loop_demo`（QuitClosure / 延时任务 / 嵌套 RunLoop / RepeatingTimer / RunUntilIdle）；`base_io_demo`（IOCP 异步文件读 + IOCP socket recv + 线程池阻塞 I/O）|
| **文件异步读取** | ✅ `examples/async_file`：`base_async_file_demo` 用 `base::FileProxy` + `ThreadPool` + `RunLoop` 分块异步读取 8MB 文件（进度/完成回调、MD5 校验、回调回到主线程）|
| **JSON 操作** | ✅ `examples/json`：`base_json_demo` 覆盖构造 / 序列化（紧凑+pretty）/ 解析与错误诊断 / 查询遍历 / 修改 / 文件读写 / `JSONValueConverter` 映射到结构体，共 7 组检查全部通过 |
| **多编译器** | ✅ **clang-cl / MSVC / MinGW gcc / MinGW clang** 四种都可构建；一键验证 `tools/verify_toolchains.ps1`（详见「多编译器支持」） |

## 多编译器支持

同一份源码、同一套 xmake 目标，支持四种 Windows 编译器（两种 ABI）：

| 编译器 | ABI | 配置命令 | 状况 |
| --- | --- | --- | --- |
| **clang-cl**（默认） | MSVC | `xmake f --toolchain=clang-cl --base_compiler=clang-cl` | ✅ 全部 412 TU + 全部测试通过 |
| **MSVC** `cl.exe` | MSVC | `xmake f --toolchain=msvc --base_compiler=msvc` | ✅ 全部 412 TU 构建通过（`chromium_base.lib` 归档成功） |
| **MinGW gcc** | GNU | `xmake f -p mingw --base_compiler=mingw` | ⚠️ 源码级 409/412（3 个 WinRT TU 见下）；xmake 依赖包受限制 |
| **MinGW clang** | GNU | 同上 + `--cc=clang --cxx=clang++` | ⚠️ 源码级 409/412，同上 |

源码级验证（`tools/probe_compile.py`，逐编译单元并行编译并汇总错误）：

```
$ python tools/probe_compile.py -f clang-cl   → 412 / 412 passed
$ python tools/probe_compile.py -f msvc       → 412 / 412 passed
$ python tools/probe_compile.py -f gcc        → 409 / 412 passed   (3 个 WinRT TU，见下)
$ python tools/probe_compile.py -f clang-gnu  → 409 / 412 passed   (同上)
```

xmake 构建（`tools/verify_toolchains.ps1`）：

```
$ .\tools\verify_toolchains.ps1 -Compilers clang-cl,msvc
=== summary ===
Compiler   Configure Build
--------   --------- -----
clang-cl   ok        ok
msvc       ok        ok
```

> **MinGW 的 xmake 构建现状**（两个独立问题，均非本库源码问题）：
>
> 1. **平台必须显式设为 mingw**：只给 `--toolchain=mingw` 时 xmake 的 platform 仍是
>    `windows`，xmake-repo 包的 CMake 构建会选到 `cl.exe`（这也是最初 abseil 安装日志里
>    出现 `cl: warning D9002` 的原因）。改用
>    `xmake f -p mingw --toolchain=mingw --base_compiler=mingw` 后，zlib、double-conversion
>    已能用 gcc 正常安装。
> 2. **abseil 20230802.1 被 mingw-w64 的 WinRT 头缺陷挡住**：其
>    `absl/time/internal/cctz/src/time_zone_lookup.cc` 用
>    `#if (defined(NTDDI_WIN10_NI) && NTDDI_VERSION >= NTDDI_WIN10_NI)` 判断是否启用 WinRT
>    取时区代码；mingw-w64 的 `sdkddkver.h` 正好定义了 `NTDDI_WIN10_NI`，于是
>    `#include <roapi.h>` 被打开，最终同样撞上
>    `windows.foundation.h` 里 `IReference<BYTE>` / `IReference<boolean>` 的重定义。
>    绕行：为 abseil 打一行 MinGW 补丁（禁用该 WinRT 分支），或先用 g++ 预构建
>    abseil/gtest 后用 `xmake f --pkg_searchdirs=...` 指向本地包；也可以直接使用
>    MSVC ABI 工具链（clang-cl / msvc），那里不涉及这些头文件。

一键构建全部工具链：

```powershell
.\tools\verify_toolchains.ps1                     # clang-cl + msvc + mingw
.\tools\verify_toolchains.ps1 -Compilers clang-cl,msvc
```

实现方式：

- **编译器族由 `--base_compiler=` 显式选择**（`base.lua` 里的 xmake option），因为它无法在
  被 include 的库文件里可靠地从 toolchain 推导出来；`build.ps1` 默认 clang-cl。
- 各族的编译选项/宏/链接在 `base.lua` 中分组：
  - MSVC ABI：`/std:c++20 /GR- /Zc:sizedDealloc- /bigobj /utf-8`；`cl.exe` 额外加
    `/Zc:preprocessor`（`//base` 的宏用 `__VA_OPT__`）和 `/Zc:__cplusplus`（PartitionAlloc
    检查 C++20）；clang-cl 额外加 `-fmsc-version=1934`。运行库（`/MD`、`/MT`）**不在库内
    写死**，跟随使用方工程（见下文「运行库」）。
  - GNU ABI：`-std=c++20 -fno-rtti -fms-extensions`，不链接 BoringSSL，改用
    `compat/openssl` + `compat/crypto_shim.cc`（Windows CNG 实现）。
- 为使上游代码在四种编译器下都能编译，`tools/patch_portability.py` 对源码打了约 20 处
  可移植性补丁（全部带注释说明），包括：
  - `__has_cpp_attribute(vendor::attr)` 在 MSVC 下的预处理错误（改为 `HAS_*_ATTRIBUTE` 包装宏）；
  - `//base` 宏参数里出现 `#if`（MSVC C2059）→ 语句外提；
  - `__attribute__((naked/packed/annotate))`、`__try/__except`、GCC 内联汇编、`__int64`、
    `_builtin_unreachable`、`VariantCopy/VariantCompare` 等编译器差异；
  - MSVC 的 `C2712`（SEH + C++ 对象）、非成员 `operator<=>= default`（C2610）、
    类内成员模板显式特化（GCC）等。
- `compat/` 放两类替身：
  - `compat/openssl/*`：BoringSSL 的最小替身声明（CNG 实现见 `compat/crypto_shim.cc`），
    MinGW 与 `--base_crypto=cng` 两种构建都使用；
  - `compat/mingw/*`：minGW 缺失的 `wrl/implements.h`（最小 RuntimeClass/Make 实现）、
    `atldef.h`、`mdmregistration.h`，只对 GNU ABI 构建可见（MSVC ABI 用系统自带）。

**MinGW 的已知限制**（mingw-w64 平台缺陷，不是本库缺失）：`base/win/vector.cc`、
`base/win/win_util.cc`、`base/win/winrt_storage_util.cc` 依赖 Windows Runtime ABI 头，
而 mingw-w64 的 `windows.foundation.h` 在 C++ 下会把 `IReference<BYTE>` 和
`IReference<boolean>` 当作同一特化而报重定义。这三个 TU 只在 GNU ABI 构建中被排除，
MSVC ABI 构建（clang-cl/cl）保持 100% 完整。若需要 MinGW 下也用这几个文件，需要修补
mingw-w64 的 WinRT 头（或改用 MSVC ABI 工具链）。

## 快速开始

环境要求：

- [xmake](https://xmake.io) ≥ 2.9（本机为 3.1.1）
- Visual Studio 2022（MSVC 14.4x 工具集 + Windows SDK 10.0.26100；xmake 的
  clang-cl 工具链会自动加载 VS 环境来提供 MSVC 头文件/库）
- **clang-cl**（Chromium 自带 LLVM，或任意 LLVM ≥ 17）。查找顺序：
  `-ClangDir` 参数 → `$env:BASE_LLVM_DIR` → `tools/llvm/bin` → Chromium 检出里的
  `third_party/llvm-build/Release+Asserts/bin` → `PATH`
- 首次构建需要网络：xmake 会从 xmake-repo 下载并构建上表里的 5 个依赖
  （之后走 xmake 包缓存，可离线构建）

```powershell
.\build.ps1                 # 配置 + 编译 + 运行测试
.\build.ps1 -Clean          # 先清理再全量重建
.\build.ps1 -Jobs 8         # 限制并行度
```

也可以直接用 xmake：

```powershell
# 先把 clang-cl 所在目录加入 PATH
$env:PATH = "$env:BASE_LLVM_DIR;$env:PATH"
xmake f -m release --runtimes=MD -y     # 首次会安装 xmake-repo 依赖
xmake build -j 16 chromium_base base_tests base_smoke
.\build\tests\base_tests.exe            # 或 xmake run base_tests
```

## 作为源码库被其他项目使用

库定义单独放在 [base.lua](base.lua)（不含 `set_project` 等工程级设置），因此
**可以直接被别的 xmake 工程 include**；同时 `tools/make_sdk.py` 能产出
自包含的 SDK 供 CMake / pkg-config 使用。两种方式都有可运行的示例工程：

```
examples/xmake-consumer/     # xmake 源码集成
examples/cmake-consumer/     # SDK + CMake find_package
examples/run_loop/           # base::RunLoop 任务案例（main.cc）+ I/O 案例（io_main.cc）
examples/async_file/         # base::FileProxy 异步读文件（可复用的 AsyncFileReader）
examples/json/               # base::Value / base/json 操作案例
tools/verify_consumers.ps1   # 一键构建并运行上面两个示例
```

### 方式一：xmake 源码集成（推荐）

```lua
-- 使用方 xmake.lua
set_toolchains("clang-cl")        -- //base 只能用 clang-cl 编译
set_languages("cxx20")            -- 至少 C++20；用 C++23 也没问题
add_rules("mode.release")

includes("<path>/chromium-base/base.lua")

target("app")
    set_kind("binary")
    add_files("main.cc")
    add_deps("chromium_base")     -- 头文件/宏/编译选项/依赖库/系统库全部传递
```

`add_deps("chromium_base")` 会传递：公开 include 目录（`base/`、`gen/`、
`build_config/`、partition_alloc 头）、公开宏（`NDEBUG`、`OFFICIAL_BUILD`、
`IS_RAW_PTR_IMPL`、Windows 配置宏）、公开编译选项（`/GR-`、
`/Zc:sizedDealloc-`、`/bigobj`、`/utf-8`）、5 个 xmake-repo 依赖包（含头文件与
链接库）以及 Windows 系统库。

使用方只需自己决定两件事：**clang-cl 工具链**和**运行库**。

**运行库（CRT）**：库不再写死 `/MD`，而是**跟随使用方工程**——因为最终二进制里
所有目标文件（本库、使用方、xmake-repo 预编译包）必须用同一个 CRT，混用会得到
`LNK2038: RuntimeLibrary mismatch`。因此：

* 使用方默认什么都不用写，库继承工程的运行库设置（xmake 默认值、`--runtimes=`
  或工程里的 `set_runtimes(...)`）。用 `/MT` 的工程（Node/V8 插件、mimalloc 等）
  直接保持 `/MT` 即可。
* 需要强制指定时用 `xmake f --base_runtimes=MD`（或 `MT`/`MTd`/`MDd`），但此时
  xmake-repo 包仍跟随工程，两者必须一致。

**C++ 标准**：库自身固定用 C++20 编译（`set_languages` 只作用在 `chromium_base`
目标上，不会改动使用方工程的标准），对外只要求「C++20 或更高」，不再向使用方
传递 `/std:c++20`，所以使用方用 C++23 构建时不会被降级。

**加密后端（BoringSSL）**：默认链接 xmake-repo 的 `boringssl` 包。如果使用方的
最终二进制里**已经有 BoringSSL**，必须改用库自带的 CNG 实现，否则每个符号都会
撞成 `LNK2005`：

```powershell
xmake f --base_crypto=cng -y      # 不链接 boringssl 包，改用 compat/crypto_shim.cc
```

典型场景是 Node 原生插件：`node.lib` 是 node.exe 的导入库，它的导出表里包含整套
OpenSSL/BoringSSL 符号（`SSL_*`、`ERR_*`、`MD5_*`、`SHA256_*`、`RAND_bytes`…），
再链一份 BoringSSL 就会出现「`SSL_get_error` 已经在 node.lib 中定义」。CNG 后端的
符号名都带 `chromium_base_` 前缀（见 `compat/openssl/base.h`），不会与使用方的
BoringSSL 冲突。

注意 CNG 模式下 `compat/` 是**私有** include 目录：使用方已经有 BoringSSL/OpenSSL
头（这正是选 CNG 的前提），若把 `compat/` 也加进使用方路径，`<openssl/base.h>`
会命中替身而 `<openssl/err.h>` 命中真 BoringSSL，两套头混用会编译失败
（`unknown type name 'CRYPTO_THREADID'` 之类）。MinGW 构建是唯一例外——它本来
就没有 BoringSSL，所以替身头对使用方公开。

**注意**：库是 release 配置产物，公开宏里带 `NDEBUG` + `OFFICIAL_BUILD`，因此
使用方的编译单元里 `DCHECK`/`ABSL_DCHECK`/`assert` 也会失效（这是为了让头文件内联
代码与库保持一致，必须如此）。用 C++20 及以上标准的 debug 工程可以使用本库，但
拿不到 Chromium 的调试断言。

### 方式二：SDK + CMake / pkg-config

```powershell
python tools/make_sdk.py          # 生成 sdk/（约 100 MB：库 + 依赖头/库 + CMake 配置）
```

`make_sdk.py` 会合并出完整、自包含的布局：

```
sdk/
  include/         base/ build/ partition_alloc/ testing/
                   absl/ openssl/ double-conversion/ gtest/ zlib.h
  lib/             chromium_base.lib + absl_*.lib + crypto/ssl + zlib + double-conversion
  lib/cmake/chromium-base/chromium-base-config.cmake   # find_package(chromium-base)
  lib/pkgconfig/chromium-base.pc                       # pkg-config
  SDK-README.md
```

CMake 使用方（//base 头文件会 `#error` 拒绝 MSVC，所以必须用 clang-cl，VS 生成器
下就是 `-T ClangCL`）：

```powershell
cmake -S app -B app/build -G "Visual Studio 17 2022" -A x64 -T ClangCL `
      -DCMAKE_PREFIX_PATH=<repo>\sdk
cmake --build app/build --config Release
```

```cmake
find_package(chromium-base CONFIG REQUIRED)
target_link_libraries(app PRIVATE chromium_base)   # 依赖自动传递
```

pkg-config 使用方：`PKG_CONFIG_PATH=<repo>/sdk/lib/pkgconfig`，
`pkg-config --cflags --libs chromium-base`。

一键验证两种消费方式：

```powershell
.\tools\verify_consumers.ps1
```

## 第三方依赖：先查 xmake-repo，有则用之

每个依赖都先用 `xrepo search <name>` / `xrepo info <name>` 在 xmake-repo 中查询，
存在的就直接作为 xmake 包使用，并把版本对齐 Chromium 120 所用的版本：

| 依赖 | xmake-repo | 使用方式 | 版本 | 说明 |
| --- | --- | --- | --- | --- |
| abseil | ✅ `abseil` | `add_requires` | **20230802.1** | Chromium 120 同期的 LTS；xmake-repo 提供该版本，直接 pin |
| zlib | ✅ `zlib` | `add_requires` | **v1.3.1** | `base/metrics/crc32.cc` 用 `crc32_z` |
| double-conversion | ✅ `double-conversion` | `add_requires` | **v3.3.0** | 替代 `base/third_party/double_conversion`（Chromium 的副本只是拆分了源文件） |
| BoringSSL | ✅ `boringssl` | `add_requires` | **2025.11.24** | 完整 BoringSSL（MD5/SHA-1/SHA-256/RAND/CRYPTO_memcmp）；`--base_crypto=cng` 时可换成自带的 CNG 替身（使用方已有 BoringSSL 时必需） |
| googletest | ✅ `gtest` | `add_requires` | **v1.14.0** | 仅测试用（`gmock=false`），Chromium 120 DEPS 固定的提交接近 v1.14 |
| modp_b64 | ❌ 无此包 | vendored | — | `third_party/modp_b64` |
| cityhash | ❌ 无此包 | vendored | 1.0.3 系 | `base/third_party/cityhash` |
| cityhash_v103 | ❌ 无此包 | vendored | v1.0.3 | `base::PersistentHash` **要求哈希值跨版本稳定**，必须用 Chromium 固定副本 |
| superfasthash | ❌ 无此包 | vendored | — | `base::Hash(std::string)` |
| nspr (prtime) | ❌ 无此包 | vendored | — | `base/third_party/nspr` 为 Chromium 裁剪副本 |
| icu_utf.h | — | vendored | 仅头文件 | ICU 无关的 UTF 辅助，非独立库 |

实现要点：

- 依赖声明在 [base.lua](base.lua) 顶部（`add_requires(...)`），target 用
  `add_packages(...)` 引入头文件与链接库。
- Chromium 的源码里写的是**树内路径**（如 `#include "third_party/abseil-cpp/absl/..."`），
  而 xmake 包提供的是标准路径。这个差异由
  [tools/extract_from_chromium.py](tools/extract_from_chromium.py) 的
  `INCLUDE_REWRITES` 自动重写（本次共 42 个文件），见下文「抽取脚本」。
- **运行库**：库不写死 CRT，跟随使用方工程（见「方式一：xmake 源码集成」里的
  「运行库（CRT）」）。本仓库自己的构建默认 `runtimes = MD`（`build.ps1` 传
  `--runtimes=MD`），因为 xmake-repo 的包跟随工程运行库；把整个工程切到 `/MT`
  （Chromium 官方的选择）同样可用，但库、使用方和包必须一致，否则 `LNK2038`。
- `base/gtest_prod_util.h` 会被 `base/time/time.h` 等公开头文件包含，所以 `base`
  target 也需要 gtest 的头文件（只编译期，不链接）。

## 目录结构

```
base/           裁剪后的 Chromium //base 源码（408 个 .cc + 全部头文件）
  third_party/  base 自带、xmake-repo 没有的第三方代码：
                cityhash / cityhash_v103 / superfasthash / nspr / icu_utf（仅头文件）
base.lua        可被其他 xmake 工程 include 的库定义（target chromium_base +
                公开接口 + xmake-repo 依赖），不含工程级设置
build/          xmake 构建输出目录（不提交；Chromium 原来的 build/ 头文件
                已挪到 build_config/，避免与输出目录冲突）
build_config/   Chromium 的 build/build_config.h 与 build/buildflag.h
examples/       消费本库的示例工程：xmake-consumer / cmake-consumer / run_loop / async_file / json
gen/            GN 原本在构建时生成的头文件（*_buildflags.h 等），
                由 tools/gen_config.py 生成
sdk/            tools/make_sdk.py 生成的 SDK（不提交）：合并后的 include/、lib/、
                CMake 配置与 pkg-config 文件
shims/          裁剪后仍被引用的少量符号的替代实现（tracing / partition_alloc）
testing/        Chromium 的 gtest/gmock 转发头（已改为 include xmake 包的 gtest）
tests/          测试：googletest 用例 + 无依赖冒烟测试
third_party/
  modp_b64/     base64 依赖（xmake-repo 没有此包）
tools/          抽取/生成/SDK/诊断脚本
xmake.lua       工程文件（替换 base/BUILD.gn 的 5472 行），include base.lua
build.ps1       一键构建 + 测试
LICENSE.chromium 上游 Chromium 的 BSD-3 许可证
```

## 裁剪说明（与上游 `base/BUILD.gn` 的差异）

裁剪目标：保留 Windows 上真正会编译的那部分 `//base`，去掉需要重量级
Chromium 基础设施（perfetto、PartitionAlloc、ICU、Rust、libc++）的子系统，
并且**尽量不改上游源码**——优先通过构建开关 + 替身实现来解决。

| 子系统 | 处理方式 | 原因 / 影响 |
| --- | --- | --- |
| 翻译单元清单 | 直接取自 GN 产物 `out/clang_x64_release/obj/base/base.ninja`（Windows x64 official release，去重后 407 个 TU：406 个 `.cc` + `superfasthash.c`），见 `tools/base_sources_win_x64_release.txt` | 与上游编译集合一致，不是手工挑的 |
| `enable_base_tracing = false` | 去掉 `base/trace_event/**`、`base/tracing/**`，改用上游的 `trace_event/trace_event_stub.cc` + `shims/trace_event_disabled.cc` | 该开关对应上游 GN 的 else 分支；避免引入 perfetto/protobuf。`TRACE_EVENT` 宏编译为 no-op |
| `use_partition_alloc = false` | 去掉 `base/allocator/**`、`base/sampling_heap_profiler/**`；保留 partition_alloc **头文件**（`raw_ptr` 需要）并加 `shims/partition_alloc_disabled.cc` | 免去编译/链接整个 PartitionAlloc；`raw_ptr` 退化为 no-op 实现，`malloc` 由 CRT 提供 |
| BoringSSL | 使用 xmake-repo 的 `boringssl 2025.11.24` | 完整实现，安全更新有保障；`--base_crypto=cng` 时改用 `compat/crypto_shim.cc`（MinGW 一直如此） |
| zlib | 使用 xmake-repo 的 `zlib v1.3.1` | `crc32_z` 由真实 zlib 提供 |
| double-conversion | 使用 xmake-repo 的 `double-conversion v3.3.0` | 删除 `base/third_party/double_conversion`，include 改为 `<double-conversion/...>` |
| abseil | 使用 xmake-repo 的 `abseil 20230802.1` | 版本对齐 Chromium 120 |
| Rust JSON 解析器 | `base/json/json_reader.cc` 改为 C++ 实现（复用上游已有的 `internal::JSONParser` 回退路径） | 上游 120 默认走 Rust `serde_json_lenient`；该文件是唯一的 Rust 依赖点，替换后行为与原 C++ 路径一致 |
| Rust 日志桥 | `gen/base/logging/rust_logger.rs.h` 提供 `init_rust_log_crate()` 的 no-op 内联实现 | `base/logging.cc` 无条件调用它；没有 Rust 代码时无需初始化 |
| ICU / i18n | 未包含（`//base:i18n` 是独立 GN target） | `//base:base` 本身不依赖 ICU，只依赖 `base/third_party/icu/icu_utf.h`（纯头文件，已保留） |
| libc++ | 使用 MSVC STL + `/MD` | Chromium 官方用自带 libc++，但 libc++ 需要额外编译/打包库；base 的公开接口与 STL 实现无关 |
| 平台代码 | 只编译 Windows 分支（`_win.cc`、`win/**`） | 抽取自 Windows x64 的 GN 目标；android/apple/fuchsia/posix 源文件未纳入 |
| `base/test/`、fuzzer、perftests | 未包含 | 它们是独立的 GN target；测试模块由 `tests/` 用 googletest 重写 |

### 完整性核查

和上游 `//base` 全量相比，本库是**一个具体构建配置的闭包**，不是全量：

| 范围 | 上游 `//base` | 本库 | 说明 |
| --- | --- | --- | --- |
| `.cc` | 1614 | 407 | 缺 1207 个：测试/fuzzer/perftest 717、其它平台 260、PartitionAlloc 100、tracing 33、i18n 21、profiler 8、sampling heap profiler 4、其它 64 |
| `.h` | 1236 | 1224 | 只缺 12 个，全部是 `third_party/double_conversion/**`（改用 xmake-repo 的包） |
| Windows 专有 `.cc` | — | 缺 3 个 | `win/dllmain.cc`（base 作为 DLL 时用）、`win/dispatch_stub.cc`（`base::win::test` 测试桩）、`win/scoped_handle_test_dll.cc`（测试 DLL），都不影响静态库 API |

"其它 64" 里主要是：double-conversion 源码（已换成包）、Linux/macOS 专用实现（`*_freebsd.cc`、
`*_openbsd.cc`、`*_chromeos.cc`、`*_kqueue.cc`、`*_epoll.cc`、`*_inotify.cc`、`*_fsevents.cc`、
`message_pump_glib.cc`、`symbolize/`、`xdg_user_dirs/`）、测试辅助（`timer/mock_timer.cc`、
`task/.../test_task_factory.cc` 等）、Rust 桥（`logging/rust_log_integration.cc`）、ICU 时间
（`time/time_exploded_icu.cc`）以及 `version_info/`（依赖 Chromium 生成的版本头）。

随时可以复核这些数字：

```powershell
python tools/base_completeness.py --upstream E:\src\chromium120.0.6099.299\src
```

带上默认的 `--manifest tools/base_sources_win_x64_release.txt` 时，它还会核对“磁盘上的每个 `.cc`
是否都在编译清单里”：当前磁盘 407 个 `.cc`、清单 406 个 `.cc` + 1 个 `.c`，唯一差集是
`json/json_reader.cc`（本库手写的 C++ 解析版，由 xmake 的 `base/**/*.cc` 通配自动编译）。

如果确实需要更全的抽取：换一份带 tracing / PartitionAlloc / debug 配置的 GN 产物重新跑
`tools/extract_from_chromium.py`，或按需从上游补 `i18n/`、`win/dllmain.cc` 等子系统。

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
| `//base:base`（component/static_library） | `target("chromium_base")` (`static`, 产物 `chromium_base.lib`) | `base/*.cc` + `base/**/*.cc` + shims；定义在 `base.lua` |
| `//third_party/abseil-cpp:absl` | **xmake-repo `abseil` 包** | 不再 vendored/自建 target |
| `//third_party/boringssl` | **xmake-repo `boringssl` 包**（或 `--base_crypto=cng` → `compat/crypto_shim.cc`） | CNG 替身只在 MinGW / 使用方已有 BoringSSL 时使用 |
| `//third_party/zlib` | **xmake-repo `zlib` 包** | 只用到 `crc32_z` |
| `//base/third_party/double_conversion` | **xmake-repo `double-conversion` 包** | `static_library("double_conversion")` → package |
| `//testing/gtest`、`//testing/gmock` | **xmake-repo `gtest` 包** | `gmock=false` |
| `//base:base_unittests` | `target("base_tests")` | `tests/*.cc` + gtest 包 |
| `//base:base_static` | 并入 `target("chromium_base")` | `base_switches.cc` 等 |
| `//base/third_party/{cityhash,cityhash_v103,superfasthash,nspr}` | 并入 `target("chromium_base")` | xmake-repo 没有对应包 |
| `//third_party/modp_b64` | 并入 `target("chromium_base")` | xmake-repo 没有对应包 |
| GN `buildflag_header` 目标 | `gen/**/*buildflags.h` | 由 `tools/gen_config.py` 生成 |
| `build/config/compiler:*` 等编译参数 | `BASE_CXXFLAGS` / `BASE_DEFINES` | 逐条对照 `base.ninja` 手写，去掉 LTO/PGO/clang 插件/`-Werror` |

编译参数来源：`out/clang_x64_release/obj/base/base.ninja` 里 `//base:base` 目标级别的
`defines` / `include_dirs` / `cflags` / `cflags_cc`，以及 `toolchain.ninja` 里的
`clang-cl` 命令行（MSVC 头文件与 Windows SDK 的 `-imsvc` 路径由 xmake 的 clang-cl
工具链自动提供）。

`BASE_CXXFLAGS` 里**刻意保留**了影响语义的开关（`/GR-`、`/Zc:twoPhase`、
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
| `tools/extract_from_chromium.py` | 从 Chromium 检出重新抽取源码：TU 清单来源、裁剪规则、额外依赖、**第三方 include 前缀重写**（指向 xmake-repo 包）、本地补丁 |
| `tools/snapshot_buildflags.py` | 从 GN 的 `gen/` 快照出 `tools/buildflags.py`（迁移用，一次性） |
| `tools/gen_config.py` | 生成 `gen/`（可重复执行） |
| `tools/make_sdk.py` | 生成自包含 SDK（合并 include、打包依赖库、写 CMake/pkg-config 配置） |
| `tools/verify_consumers.ps1` | 一键验证两种消费方式（xmake 源码集成 + SDK/CMake），含构建与运行 |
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
| `tests/crypto_hash_test.cc` | MD5/SHA-1/SHA-256 标准向量（验证 BoringSSL 包）、base::Hash、RandUint64/RandBytes |
| `tests/misc_test.cc` | Version、UUID、CommandLine、Environment、SysInfo、StackTrace、NativeLibrary、ObserverList、CheckedNumeric、Pickle、Token、Process、Histogram/FieldTrial、ScopedHandle、Location |
| `tests/smoke/smoke.cc` | 不依赖 googletest 的冒烟测试（字符串/文件/时间/MD5） |

## 已知限制

- 只支持 Windows x64 + clang-cl；POSIX 分支未纳入（源文件缺失，需重新抽取）。
- 只有 Release 配置；`mode.debug` 规则虽然存在，但 debug 下 `DCHECK` 相关的
  行为未验证。
- 无 tracing/PartitionAlloc/ICU/Rust，见上面「行为差异」。
- 首次构建需要网络下载 xmake-repo 包；离线构建要求这些包已在 xmake 包缓存中
  （`~/.xmake/packages`），或用 `xmake g --pkg_searchdirs` 指向预下载目录。
- 本仓库构建默认用 `/MD`（动态 CRT），但不是硬约束：库跟随使用方工程的运行库
  （`/MT` 也可，例如 Node/V8 插件工程）。最终二进制里所有目标文件必须同 CRT。
- 消费方约束：必须是 clang-cl（Chromium 头文件对 MSVC 直接 `#error`）、C++20 或
  更高、与库一致的运行库。xmake 方式下宏/选项/链接库由 `chromium_base` 自动传递；
  SDK 方式下由 `chromium-base-config.cmake` 传递。
- 未包含 `base/test/`（`TestSuite`、`TaskEnvironment` 等）；测试入口在
  `tests/test_main.cc` 中自建等价的最小全局状态。
- `chromium_base.lib` 约 71 MB（含 `/Z7` 调试信息）；SDK 约 100 MB（含 abseil /
  BoringSSL 等依赖的头文件与静态库）。
