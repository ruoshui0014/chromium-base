#!/usr/bin/env python3
"""Portability patches for MSVC (and later MinGW) support.

These are applied on top of the extracted Chromium sources.  Every replacement
is documented with why it is needed; they are also recorded in
tools/extract_from_chromium.py (POST_PROCESS_REPLACEMENTS) so that re-running the
extraction reproduces the same tree.
"""

from __future__ import annotations

import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent


def replace(path: Path, old: str, new: str, *, required: bool = True) -> bool:
    text = path.read_text(encoding="utf-8")
    if new in text:
        return False
    if old not in text:
        if required:
            raise SystemExit(f"anchor not found in {path.relative_to(REPO)}:\n{old[:200]}")
        return False
    path.write_text(text.replace(old, new, 1), encoding="utf-8")
    print(f"patched {path.relative_to(REPO)}")
    return True


def patch_check() -> None:
    # MSVC has no __builtin_unreachable().
    replace(
        REPO / "base" / "check.cc",
        """void RawCheckFailure(const char* message) {
  RawLog(LOGGING_FATAL, message);
  __builtin_unreachable();
}""",
        """void RawCheckFailure(const char* message) {
  RawLog(LOGGING_FATAL, message);
#if defined(_MSC_VER) && !defined(__clang__)
  __assume(0);
#else
  __builtin_unreachable();
#endif
}""",
    )


def patch_values() -> None:
    # `&Value::GetString` (and friends) name an overload set; MSVC cannot deduce
    # R from it.  Spell the const overload explicitly.
    path = REPO / "base" / "values.cc"
    replace(
        path,
        """bool ListValue::contains(std::string_view val) const {
  return contains(val, &Value::is_string, &Value::GetString);
}

bool ListValue::contains(const char* val) const {
  return contains(std::string_view(val), &Value::is_string, &Value::GetString);
}

bool ListValue::contains(const BlobStorage& val) const {
  return contains(val, &Value::is_blob, &Value::GetBlob);
}

bool ListValue::contains(const DictValue& val) const {
  return contains(val, &Value::is_dict, &Value::GetDict);
}

bool ListValue::contains(const ListValue& val) const {
  return contains(val, &Value::is_list, &Value::GetList);
}""",
        """// The getters below have const and non-const overloads, so the member
// function pointer must be resolved explicitly (MSVC cannot deduce R from an
// overload set).
bool ListValue::contains(std::string_view val) const {
  return contains(val, &Value::is_string,
                  static_cast<const std::string& (Value::*)() const>(
                      &Value::GetString));
}

bool ListValue::contains(const char* val) const {
  return contains(
      std::string_view(val), &Value::is_string,
      static_cast<const std::string& (Value::*)() const>(&Value::GetString));
}

bool ListValue::contains(const BlobStorage& val) const {
  return contains(val, &Value::is_blob,
                  static_cast<const BlobStorage& (Value::*)() const>(
                      &Value::GetBlob));
}

bool ListValue::contains(const DictValue& val) const {
  return contains(val, &Value::is_dict,
                  static_cast<const Value::Dict& (Value::*)() const>(
                      &Value::GetDict));
}

bool ListValue::contains(const ListValue& val) const {
  return contains(val, &Value::is_list,
                  static_cast<const Value::List& (Value::*)() const>(
                      &Value::GetList));
}""",
    )


def patch_logging() -> None:
    # MSVC rejects preprocessor directives inside macro arguments (C2059).
    replace(
        REPO / "base" / "logging.cc",
        """    const char* slash = UNSAFE_TODO(strrchr(file,
#if BUILDFLAG(IS_WIN)
                                            '\\\\'
#else
                                            '/'
#endif  // BUILDFLAG(IS_WIN)
                                            ));""",
        """#if BUILDFLAG(IS_WIN)
    const char* slash = UNSAFE_TODO(strrchr(file, '\\\\'));
#else
    const char* slash = UNSAFE_TODO(strrchr(file, '/'));
#endif  // BUILDFLAG(IS_WIN)""",
    )
    replace(
        REPO / "base" / "logging.cc",
        """  CHECK(InitLogging({.logging_dest = logging_destination_,
                     .log_file_path = log_file_name_,
#if BUILDFLAG(IS_CHROMEOS)
                     .log_format = log_format_
#endif
  })) << "~ScopedLoggingSettings() failed to restore settings.";""",
        """  LoggingSettings restore_settings;
  restore_settings.logging_dest = logging_destination_;
  restore_settings.log_file_path = log_file_name_;
#if BUILDFLAG(IS_CHROMEOS)
  restore_settings.log_format = log_format_;
#endif
  CHECK(InitLogging(restore_settings))
      << "~ScopedLoggingSettings() failed to restore settings.";""",
    )


def patch_window_proc() -> None:
    # MSVC only accepts the calling convention inside the declarator parens.
    replace(
        REPO / "base" / "win" / "wrapped_window_proc.h",
        "using WinProcExceptionFilter = int __cdecl (*)(EXCEPTION_POINTERS* info);",
        "using WinProcExceptionFilter = int(__cdecl*)(EXCEPTION_POINTERS* info);",
    )


def patch_substring_matcher() -> None:
    # `class ... { } __attribute__((packed));` has no MSVC spelling; use the
    # pragma equivalent around the class.
    path = REPO / "base" / "substring_set_matcher" / "substring_set_matcher.h"
    replace(
        path,
        "class alignas(AhoCorasickEdge) AhoCorasickNode {",
        """#if defined(_MSC_VER) && !defined(__clang__)
// MSVC has no __attribute__((packed)); use the pragma equivalent.
#pragma pack(push, 1)
#endif
class alignas(AhoCorasickEdge) AhoCorasickNode {""",
    )
    replace(
        path,
        """  } __attribute__((packed));""",
        """#if defined(_MSC_VER) && !defined(__clang__)
  };
#pragma pack(pop)
#else
  } __attribute__((packed));
#endif""",
    )


def patch_invalid_access() -> None:
    path = REPO / "base" / "debug" / "invalid_access_win.cc"
    replace(
        path,
        """// Function that can be jumped midway into safely.
__attribute__((naked)) int nop_sled() {
  asm("nop\\n"
      "nop\\n"
      "ret\\n");
}""",
        """// MSVC cannot mix SEH (__try/__except) with functions that need C++ object
// unwinding (C2712).  The handlers below only document "this must never be
// caught", so they are compiled out there.
#if defined(_MSC_VER) && !defined(__clang__)
#define BASE_INVALID_ACCESS_TRY
#define BASE_INVALID_ACCESS_HANDLER
#else
#define BASE_INVALID_ACCESS_TRY __try
#define BASE_INVALID_ACCESS_HANDLER \\
  __except (EXCEPTION_EXECUTE_HANDLER) { NOTREACHED(); }
#endif

// Function that can be jumped midway into safely.
#if defined(_MSC_VER) && !defined(__clang__)
// MSVC x64 has neither inline assembly nor naked functions.  The sled only
// exists to be jumped into mid-function by TerminateWithControlFlowViolation();
// a plain body is enough for the indirect call (CFG checks the call itself).
static int nop_sled() {
  return 0;
}
#else
__attribute__((naked)) int nop_sled() {
  asm("nop\\n"
      "nop\\n"
      "ret\\n");
}
#endif""",
    )
    replace(
        path,
        """void TerminateWithHeapCorruption() {
  __try {""",
        """void TerminateWithHeapCorruption() {
  BASE_INVALID_ACCESS_TRY {""",
    )
    replace(
        path,
        """    HeapFree(heap, 0, addr);
    HeapDestroy(heap);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    // Heap corruption exception should never be caught.
    NOTREACHED();
  }
  // Should never reach here.
  abort();""",
        """    HeapFree(heap, 0, addr);
    HeapDestroy(heap);
  } BASE_INVALID_ACCESS_HANDLER
  // Should never reach here.
  abort();""",
    )
    replace(
        path,
        """  __try {
    // Generates a STATUS_STACK_BUFFER_OVERRUN exception if CFG triggers.
    IndirectCall(&func);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    // CFG fast fail should never be caught.
    NOTREACHED();
  }""",
        """  BASE_INVALID_ACCESS_TRY {
    // Generates a STATUS_STACK_BUFFER_OVERRUN exception if CFG triggers.
    IndirectCall(&func);
  } BASE_INVALID_ACCESS_HANDLER""",
    )


def patch_location() -> None:
    # The file name check assumed clang-cl; plain MSVC also passes backslash
    # paths, MinGW/GCC builds use forward slashes (see base.lua).
    replace(
        REPO / "base" / "location.cc",
        """#if defined(__clang__) && defined(_MSC_VER)
  constexpr char stripped[] = "base\\\\location.cc";
#else
  constexpr char stripped[] = "base/location.cc";
#endif""",
        """#if defined(_MSC_VER)
  constexpr char stripped[] = "base\\\\location.cc";
#else
  constexpr char stripped[] = "base/location.cc";
#endif""",
    )
    replace(
        REPO / "base" / "location.cc",
        """#if defined(__clang__) && defined(_MSC_VER)
static_assert(StrEndsWith(__FILE__, kStrippedPrefixLength, "base\\\\location.cc"),
              "The file name does not match the expected prefix format.");
#else
static_assert(StrEndsWith(__FILE__, kStrippedPrefixLength, "base/location.cc"),
              "The file name does not match the expected prefix format.");
#endif""",
        """#if defined(_MSC_VER)
static_assert(StrEndsWith(__FILE__, kStrippedPrefixLength, "base\\\\location.cc"),
              "The file name does not match the expected prefix format.");
#else
static_assert(StrEndsWith(__FILE__, kStrippedPrefixLength, "base/location.cc"),
              "The file name does not match the expected prefix format.");
#endif""",
    )


def patch_cpu_frequency() -> None:
    # GCC-style inline asm is not available in MSVC; use an equivalent volatile
    # add loop (the result is a heuristic frequency estimate anyway).
    replace(
        REPO / "base" / "power_monitor" / "cpu_frequency_utils.cc",
        """  for (int i = 0; i < kAmountOfIterations; ++i) {
    __asm__ __volatile__(
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        :
        :
        : "eax");
  }""",
        """#if defined(_MSC_VER) && !defined(__clang__)
  // MSVC has no GCC-style inline asm; a volatile dependency chain produces the
  // same shape of work (ten dependent adds per iteration).
  volatile int eax = 0;
  for (int i = 0; i < kAmountOfIterations; ++i) {
    for (int j = 0; j < kAmountOfInstructions; ++j) {
      eax = eax + eax;
    }
  }
#else
  for (int i = 0; i < kAmountOfIterations; ++i) {
    __asm__ __volatile__(
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        "addl  %%eax, %%eax\\n"
        :
        :
        : "eax");
  }
#endif""",
    )


def patch_task_features() -> None:
    # Preprocessor directives cannot appear inside macro arguments in MSVC.
    replace(
        REPO / "base" / "task" / "task_features.cc",
        """BASE_FEATURE(kRunTasksByBatches,
             "RunTasksByBatches",
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_CHROMEOS) || BUILDFLAG(IS_WIN)
             FEATURE_ENABLED_BY_DEFAULT);
#else
             FEATURE_DISABLED_BY_DEFAULT);
#endif""",
        """#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_CHROMEOS) || BUILDFLAG(IS_WIN)
BASE_FEATURE(kRunTasksByBatches,
             "RunTasksByBatches",
             FEATURE_ENABLED_BY_DEFAULT);
#else
BASE_FEATURE(kRunTasksByBatches,
             "RunTasksByBatches",
             FEATURE_DISABLED_BY_DEFAULT);
#endif""",
    )


def patch_lru_cache() -> None:
    # `__attribute__((annotate(...)))` is a clang plugin marker; hide it from
    # other compilers.
    path = REPO / "base" / "containers" / "lru_cache.h"
    replace(
        path,
        """  // TODO(crbug.com/40069408): Remove annotation once crbug.com/1472363 is
  // fixed.
  __attribute__((annotate("blink_gc_plugin_ignore"))) KeyIndex index_;""",
        """  // TODO(crbug.com/40069408): Remove annotation once crbug.com/1472363 is
  // fixed.  The annotation is only understood by the blink GC clang plugin.
#if defined(__clang__)
#define LRU_CACHE_GC_ANNOTATION \\
  __attribute__((annotate("blink_gc_plugin_ignore")))
#else
#define LRU_CACHE_GC_ANNOTATION
#endif
  LRU_CACHE_GC_ANNOTATION KeyIndex index_;""",
    )


def patch_handle_hooks() -> None:
    # C2712: MSVC cannot use SEH in a function that also needs C++ unwinding
    # (the std::unique_ptr); move the guarded call into a helper.
    path = REPO / "base" / "debug" / "handle_hooks_win.cc"
    replace(
        path,
        """// Performs an IAT interception.
std::unique_ptr<base::win::IATPatchFunction> IATPatch(HMODULE module,
                                                      const char* function_name,
                                                      void* new_function,
                                                      void** old_function) {
  if (!module) {
    return nullptr;
  }

  auto patch = std::make_unique<base::win::IATPatchFunction>();
  __try {
    // There is no guarantee that |module| is still loaded at this point.
    if (patch->PatchFromModule(module, "kernel32.dll", function_name,
                               new_function)) {
      return nullptr;
    }
  } __except ((GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ||
               GetExceptionCode() == EXCEPTION_GUARD_PAGE ||
               GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR)
                  ? EXCEPTION_EXECUTE_HANDLER
                  : EXCEPTION_CONTINUE_SEARCH) {
    // Leak the patch.
    std::ignore = patch.release();
    return nullptr;
  }
""",
        """// C2712: MSVC cannot use SEH in a function that needs C++ unwinding, so the
// guarded call lives in this helper.  Returns true when the patch was applied.
bool TryPatchFromModule(base::win::IATPatchFunction* patch,
                        HMODULE module,
                        const char* function_name,
                        void* new_function) {
  __try {
    // There is no guarantee that |module| is still loaded at this point.
    return !patch->PatchFromModule(module, "kernel32.dll", function_name,
                                   new_function);
  } __except ((GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ||
               GetExceptionCode() == EXCEPTION_GUARD_PAGE ||
               GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR)
                  ? EXCEPTION_EXECUTE_HANDLER
                  : EXCEPTION_CONTINUE_SEARCH) {
    return false;
  }
}

// Performs an IAT interception.
std::unique_ptr<base::win::IATPatchFunction> IATPatch(HMODULE module,
                                                      const char* function_name,
                                                      void* new_function,
                                                      void** old_function) {
  if (!module) {
    return nullptr;
  }

  auto patch = std::make_unique<base::win::IATPatchFunction>();
  if (!TryPatchFromModule(patch.get(), module, function_name, new_function)) {
    // Leak the patch.
    std::ignore = patch.release();
    return nullptr;
  }
""",
    )


def patch_hang_watcher() -> None:
    # Preprocessor directives cannot appear inside macro arguments in MSVC.
    replace(
        REPO / "base" / "threading" / "hang_watcher.cc",
        """BASE_FEATURE(kEnableHangWatcher,
             "EnableHangWatcher",
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC) || BUILDFLAG(IS_CHROMEOS) || \\
    BUILDFLAG(IS_LINUX)
             FEATURE_ENABLED_BY_DEFAULT
#else
             FEATURE_DISABLED_BY_DEFAULT
#endif
);""",
        """#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC) || BUILDFLAG(IS_CHROMEOS) || \\
    BUILDFLAG(IS_LINUX)
BASE_FEATURE(kEnableHangWatcher,
             "EnableHangWatcher",
             FEATURE_ENABLED_BY_DEFAULT);
#else
BASE_FEATURE(kEnableHangWatcher,
             "EnableHangWatcher",
             FEATURE_DISABLED_BY_DEFAULT);
#endif""",
    )


def patch_values_comparison() -> None:
    # MSVC cannot default a non-member comparison operator (C2610).
    replace(
        REPO / "base" / "values.cc",
        """// This can't be declared in the header because of a circular dependency between
// ListValue::operator<=> and Value::operator<=>.
std::partial_ordering operator<=>(const ListValue& lhs,
                                  const ListValue& rhs) = default;""",
        """// This can't be declared in the header because of a circular dependency between
// ListValue::operator<=> and Value::operator<=>.
#if defined(_MSC_VER) && !defined(__clang__)
// MSVC cannot default a non-member comparison operator (C2610), so spell out
// what the defaulted version does.
std::partial_ordering operator<=>(const ListValue& lhs, const ListValue& rhs) {
  return std::lexicographical_compare_three_way(
      lhs.storage_.begin(), lhs.storage_.end(), rhs.storage_.begin(),
      rhs.storage_.end());
}
#else
std::partial_ordering operator<=>(const ListValue& lhs,
                                  const ListValue& rhs) = default;
#endif""",
    )


def patch_windows_types() -> None:
    # MinGW GCC has no `__int64` keyword; use long long there.
    replace(
        REPO / "base" / "win" / "windows_types.h",
        """typedef __int64 LONGLONG;
typedef unsigned __int64 ULONGLONG;""",
        """#if defined(_MSC_VER) || defined(__clang__)
typedef __int64 LONGLONG;
typedef unsigned __int64 ULONGLONG;
#else
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG;
#endif""",
    )


def patch_missing_includes() -> None:
    # libstdc++ does not include these transitively (libc++/MSVC STL do).
    replace(
        REPO / "base" / "memory" / "safety_checks.h",
        """#include <new>
#include <type_traits>""",
        """#include <cstdint>
#include <new>
#include <type_traits>""",
    )
    replace(
        REPO / "base" / "strings" / "string_number_conversions_win.h",
        """#include <string_view>""",
        """#include <cstdint>
#include <string_view>""",
    )


def patch_seh_sites() -> None:
    # GCC has no SEH (__try/__except).  where the guard cannot be dropped
    # entirely (clang-cl and MSVC support it) compile the call without it.
    replace(
        REPO / "base" / "win" / "wrapped_window_proc.h",
        """  LRESULT rv = 0;
  __try {
    rv = proc(hwnd, message, wparam, lparam);
  } __except (CallExceptionFilter(GetExceptionInformation())) {
  }
  return rv;""",
        """  LRESULT rv = 0;
#if defined(_MSC_VER) || defined(__clang__)
  __try {
    rv = proc(hwnd, message, wparam, lparam);
  } __except (CallExceptionFilter(GetExceptionInformation())) {
  }
#else
  rv = proc(hwnd, message, wparam, lparam);
#endif
  return rv;""",
    )
    replace(
        REPO / "base" / "threading" / "platform_thread_win.cc",
        """  __try {
    RaiseException(kVCThreadNameException, 0, sizeof(info) / sizeof(ULONG_PTR),
                   reinterpret_cast<ULONG_PTR*>(&info));
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }""",
        """#if defined(_MSC_VER) || defined(__clang__)
  __try {
    RaiseException(kVCThreadNameException, 0, sizeof(info) / sizeof(ULONG_PTR),
                   reinterpret_cast<ULONG_PTR*>(&info));
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
#else
  RaiseException(kVCThreadNameException, 0, sizeof(info) / sizeof(ULONG_PTR),
                 reinterpret_cast<ULONG_PTR*>(&info));
#endif""",
    )
    # debug/invalid_access_win.cc: only clang supports the SEH form used there.
    replace(
        REPO / "base" / "debug" / "invalid_access_win.cc",
        """#if defined(_MSC_VER) && !defined(__clang__)
#define BASE_INVALID_ACCESS_TRY
#define BASE_INVALID_ACCESS_HANDLER
#else""",
        """#if !defined(__clang__)
#define BASE_INVALID_ACCESS_TRY
#define BASE_INVALID_ACCESS_HANDLER
#else""",
    )


def patch_aligned_memory() -> None:
    # MinGW provides _aligned_malloc/_aligned_free like MSVC.
    replace(
        REPO / "base" / "memory" / "aligned_memory.cc",
        """#if defined(COMPILER_MSVC)
  ptr = _aligned_malloc(size, alignment);""",
        """#if defined(_MSC_VER) || defined(__MINGW32__)
  ptr = _aligned_malloc(size, alignment);""",
    )


def patch_windows_version() -> None:
    # _MSC_FULL_VER is only defined by MSVC-compatible compilers.
    replace(
        REPO / "base" / "win" / "windows_version.cc",
        """#if !defined(__clang__) && _MSC_FULL_VER < 191125507
#error VS 2017 Update 3.2 or higher is required
#endif""",
        """#if defined(_MSC_VER) && !defined(__clang__) && _MSC_FULL_VER < 191125507
#error VS 2017 Update 3.2 or higher is required
#endif""",
    )


def patch_scoped_variant() -> None:
    # MinGW declares VariantCopy(VARIANTARG*, const VARIANTARG*).
    replace(
        REPO / "base" / "win" / "scoped_variant.cc",
        """  ::VariantCopy(&ret, &var_);""",
        """  ::VariantCopy(&ret, const_cast<VARIANT*>(&var_));""",
    )


def main() -> int:
    patch_check()
    patch_values()
    patch_logging()
    patch_window_proc()
    patch_substring_matcher()
    patch_invalid_access()
    patch_location()
    patch_cpu_frequency()
    patch_task_features()
    patch_lru_cache()
    patch_handle_hooks()
    patch_hang_watcher()
    patch_values_comparison()
    patch_windows_types()
    patch_missing_includes()
    patch_seh_sites()
    patch_aligned_memory()
    patch_windows_version()
    patch_scoped_variant()
    return 0


if __name__ == "__main__":
    sys.exit(main())
