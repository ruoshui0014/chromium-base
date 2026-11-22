// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Entry point for the standalone //base test suite.
//
// Chromium's base_unittests run under base::TestSuite, which lives in
// base/test/ (not part of this trimmed repository).  This main() provides the
// same minimum global state: AtExitManager, FieldTrialList, FeatureList and a
// TaskEnvironment's thread pool.

#include <memory>

#include "base/at_exit.h"
#include "base/command_line.h"
#include "base/feature_list.h"
#include "base/metrics/field_trial.h"
#include "base/task/single_thread_task_executor.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "testing/gtest/include/gtest/gtest.h"

int main(int argc, char** argv) {
  base::AtExitManager at_exit_manager;
  base::CommandLine::Init(argc, argv);

  // FeatureList requires a FieldTrialList to be alive.
  base::FieldTrialList field_trial_list;
  base::FeatureList::SetInstance(std::make_unique<base::FeatureList>());

  testing::InitGoogleTest(&argc, argv);

  base::ThreadPoolInstance::CreateAndStartWithDefaultParams("base_tests");

  // Chromium's base_unittests run under base::TestSuite, which installs a
  // TaskEnvironment: the test thread gets a default task runner and a message
  // pump.  RunLoop / SequencedTaskRunner::GetCurrentDefault() rely on that.
  auto main_thread_executor = std::make_unique<base::SingleThreadTaskExecutor>();

  const int result = RUN_ALL_TESTS();

  main_thread_executor.reset();
  // Shut the pool down while the AtExitManager is still alive.
  base::ThreadPoolInstance::Get()->Shutdown();
  return result;
}
