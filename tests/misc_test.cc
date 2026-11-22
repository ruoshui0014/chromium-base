// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Assorted tests: version, uuid, command line, environment, sys_info,
// stack traces, native libraries, observer lists, numerics, pickles, metrics,
// process info and the win/ helpers.

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>

#include "base/command_line.h"
#include "base/debug/stack_trace.h"
#include "base/environment.h"
#include "base/files/file_path.h"
#include "base/location.h"
#include "base/metrics/field_trial.h"
#include "base/metrics/histogram.h"
#include "base/metrics/statistics_recorder.h"
#include "base/native_library.h"
#include "base/no_destructor.h"
#include <limits>

#include "base/numerics/safe_conversions.h"
#include "base/numerics/safe_math.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/pickle.h"
#include "base/process/process.h"
#include "base/process/process_handle.h"
#include "base/system/sys_info.h"
#include "base/token.h"
#include "base/unguessable_token.h"
#include "base/uuid.h"
#include "base/version.h"
#include "base/win/scoped_handle.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace {

TEST(MiscTest, Version) {
  const base::Version version("1.2.3.4");
  ASSERT_TRUE(version.IsValid());
  ASSERT_EQ(4u, version.components().size());
  EXPECT_EQ(1u, version.components()[0]);
  EXPECT_EQ("1.2.3.4", version.GetString());
  EXPECT_EQ(0, version.CompareTo(base::Version("1.2.3.4")));
  EXPECT_LT(version.CompareTo(base::Version("1.2.4")), 0);
  EXPECT_FALSE(base::Version("not a version").IsValid());
}

TEST(MiscTest, Uuid) {
  const base::Uuid uuid = base::Uuid::GenerateRandomV4();
  ASSERT_TRUE(uuid.is_valid());
  const std::string& text = uuid.AsLowercaseString();
  EXPECT_EQ(36u, text.size());

  const base::Uuid parsed = base::Uuid::ParseLowercase(text);
  ASSERT_TRUE(parsed.is_valid());
  EXPECT_EQ(text, parsed.AsLowercaseString());
  EXPECT_NE(uuid, base::Uuid::GenerateRandomV4());
  EXPECT_FALSE(base::Uuid::ParseLowercase("nope").is_valid());
}

TEST(MiscTest, CommandLine) {
  base::CommandLine command_line(base::FilePath(FILE_PATH_LITERAL("prog.exe")));
  command_line.AppendSwitch("foo");
  command_line.AppendSwitchASCII("bar", "baz");
  command_line.AppendArg("positional");

  EXPECT_TRUE(command_line.HasSwitch("foo"));
  EXPECT_EQ("baz", command_line.GetSwitchValueASCII("bar"));
  EXPECT_FALSE(command_line.HasSwitch("missing"));
  ASSERT_EQ(1u, command_line.GetArgs().size());
  EXPECT_EQ(FILE_PATH_LITERAL("positional"), command_line.GetArgs()[0]);

  // Round trip through a command line string vector.
  const base::CommandLine parsed{base::CommandLine::StringVector{
      FILE_PATH_LITERAL("prog.exe"), FILE_PATH_LITERAL("--foo"),
      FILE_PATH_LITERAL("--bar=baz"), FILE_PATH_LITERAL("positional")}};
  EXPECT_TRUE(parsed.HasSwitch("foo"));
  EXPECT_EQ("baz", parsed.GetSwitchValueASCII("bar"));
}

TEST(MiscTest, Environment) {
  std::unique_ptr<base::Environment> env = base::Environment::Create();
  ASSERT_TRUE(env);

  const char kName[] = "BASE_STANDALONE_TEST_VARIABLE";
  env->UnSetVar(kName);
  EXPECT_FALSE(env->HasVar(kName));

  ASSERT_TRUE(env->SetVar(kName, "value"));
  EXPECT_TRUE(env->HasVar(kName));
  const std::optional<std::string> value = env->GetVar(kName);
  ASSERT_TRUE(value.has_value());
  EXPECT_EQ("value", *value);

  ASSERT_TRUE(env->UnSetVar(kName));
  EXPECT_FALSE(env->HasVar(kName));
}

TEST(MiscTest, SysInfo) {
  EXPECT_GT(base::SysInfo::NumberOfProcessors(), 0);
  EXPECT_GT(base::SysInfo::AmountOfPhysicalMemoryMB(), 0);
  EXPECT_FALSE(base::SysInfo::OperatingSystemName().empty());
  EXPECT_FALSE(base::SysInfo::OperatingSystemArchitecture().empty());
  EXPECT_GT(base::SysInfo::VMAllocationGranularity(), 0u);
}

TEST(MiscTest, StackTrace) {
  base::debug::StackTrace trace;
  // Symbolization may fail without a PDB, but this must not crash.
  const std::string text = trace.ToString();
  EXPECT_FALSE(text.empty());
}

TEST(MiscTest, NativeLibrary) {
  base::NativeLibraryLoadError error;
  base::NativeLibrary library = base::LoadNativeLibrary(
      base::FilePath(FILE_PATH_LITERAL("kernel32.dll")), &error);
  ASSERT_TRUE(library) << error.ToString();

  void* symbol =
      base::GetFunctionPointerFromNativeLibrary(library, "GetCurrentProcessId");
  EXPECT_TRUE(symbol);
  base::UnloadNativeLibrary(library);
}

class TestObserver : public base::CheckedObserver {
 public:
  void OnEvent(int value) { last_value = value; }
  int last_value = 0;
};

TEST(MiscTest, ObserverList) {
  base::ObserverList<TestObserver> observers;
  TestObserver first;
  TestObserver second;
  observers.AddObserver(&first);
  observers.AddObserver(&second);

  observers.Notify(&TestObserver::OnEvent, 42);
  EXPECT_EQ(42, first.last_value);
  EXPECT_EQ(42, second.last_value);

  observers.RemoveObserver(&first);
  observers.Notify(&TestObserver::OnEvent, 7);
  EXPECT_EQ(7, second.last_value);
}

TEST(MiscTest, Numerics) {
  EXPECT_EQ(5, std::clamp(3, 5, 10));
  EXPECT_EQ(10, std::clamp(11, 5, 10));

  base::CheckedNumeric<int> checked = 10;
  checked += 5;
  EXPECT_EQ(15, checked.ValueOrDie());

  checked *= std::numeric_limits<int>::max();
  EXPECT_FALSE(checked.IsValid());
}

TEST(MiscTest, Pickle) {
  base::Pickle pickle(256);
  pickle.WriteInt(42);
  pickle.WriteString("hello");
  pickle.WriteBool(true);

  base::PickleIterator iterator(pickle);
  int int_value = 0;
  std::string string_value;
  bool bool_value = false;
  ASSERT_TRUE(iterator.ReadInt(&int_value));
  ASSERT_TRUE(iterator.ReadString(&string_value));
  ASSERT_TRUE(iterator.ReadBool(&bool_value));
  EXPECT_EQ(42, int_value);
  EXPECT_EQ("hello", string_value);
  EXPECT_TRUE(bool_value);
}

TEST(MiscTest, Tokens) {
  const base::Token token = base::Token::CreateRandom();
  EXPECT_FALSE(token.is_zero());

  const std::optional<base::Token> parsed =
      base::Token::FromString(token.ToString());
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(token, *parsed);
  EXPECT_NE(token, base::Token::CreateRandom());

  const base::UnguessableToken unguessable = base::UnguessableToken::Create();
  EXPECT_FALSE(unguessable.is_empty());
  EXPECT_NE(unguessable, base::UnguessableToken::Create());
}

TEST(MiscTest, Process) {
  const base::Process current = base::Process::Current();
  ASSERT_TRUE(current.IsValid());
  EXPECT_EQ(base::GetCurrentProcId(), current.Pid());
  EXPECT_GE(current.Pid(), 0);
}

TEST(MiscTest, NoDestructor) {
  static base::NoDestructor<std::string> value("persistent");
  EXPECT_EQ("persistent", *value);
  EXPECT_EQ(value.get(), value.get());
}

TEST(MiscTest, Metrics) {
  base::HistogramBase* histogram = base::Histogram::FactoryGet(
      "BaseStandaloneTest.Histogram", 1, 100, 10,
      base::HistogramBase::kUmaTargetedHistogramFlag);
  ASSERT_TRUE(histogram);
  histogram->Add(42);
  histogram->Add(43);

  base::HistogramBase* found =
      base::StatisticsRecorder::FindHistogram("BaseStandaloneTest.Histogram");
  ASSERT_TRUE(found);
  EXPECT_EQ(2, found->SnapshotSamples()->TotalCount());

  base::FieldTrial* trial =
      base::FieldTrialList::CreateFieldTrial("BaseStandaloneTrial", "GroupA");
  ASSERT_TRUE(trial);
  EXPECT_EQ("GroupA", trial->group_name());
  EXPECT_EQ(trial, base::FieldTrialList::Find("BaseStandaloneTrial"));
}

TEST(MiscTest, WindowsHandles) {
  base::win::ScopedHandle handle(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
  ASSERT_TRUE(handle.is_valid());
  EXPECT_NE(nullptr, handle.Get());

  base::win::ScopedHandle empty;
  EXPECT_FALSE(empty.is_valid());
  empty.Set(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
  EXPECT_TRUE(empty.is_valid());
}

TEST(MiscTest, Location) {
  const base::Location location = base::Location::Current();
  ASSERT_NE(nullptr, location.file_name());
  EXPECT_GT(std::strlen(location.file_name()), 0u);
  EXPECT_GT(location.line_number(), 0);
  // FROM_HERE and __LINE__ are evaluated on the same line.
  EXPECT_EQ(__LINE__, FROM_HERE.line_number());
}

}  // namespace








