// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Tests for base/task: thread pool, task runners, RunLoop and timers.

#include <atomic>
#include <string>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/memory/scoped_refptr.h"
#include "base/run_loop.h"
#include "base/synchronization/waitable_event.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/single_thread_task_executor.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace {

TEST(TaskTest, ThreadPoolPostTask) {
  base::WaitableEvent done(base::WaitableEvent::ResetPolicy::MANUAL,
                           base::WaitableEvent::InitialState::NOT_SIGNALED);
  std::atomic<int> value{0};

  base::ThreadPool::PostTask(
      FROM_HERE, {base::MayBlock()},
      base::BindOnce(
          [](std::atomic<int>* out, base::WaitableEvent* event) {
            out->store(42);
            event->Signal();
          },
          &value, &done));

  ASSERT_TRUE(done.TimedWait(base::Seconds(10)));
  EXPECT_EQ(42, value.load());
}

TEST(TaskTest, ThreadPoolDelayedTask) {
  base::WaitableEvent done(base::WaitableEvent::ResetPolicy::MANUAL,
                           base::WaitableEvent::InitialState::NOT_SIGNALED);
  const base::TimeTicks start = base::TimeTicks::Now();

  base::ThreadPool::PostDelayedTask(
      FROM_HERE, {base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          [](base::WaitableEvent* event) { event->Signal(); }, &done),
      base::Milliseconds(50));

  ASSERT_TRUE(done.TimedWait(base::Seconds(10)));
  EXPECT_GE(base::TimeTicks::Now() - start, base::Milliseconds(50));
}

TEST(TaskTest, RunLoopQuitFromTask) {
  base::RunLoop run_loop;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, run_loop.QuitClosure());
  run_loop.Run();
}

TEST(TaskTest, RunLoopWithTimer) {
  base::RunLoop run_loop;
  base::OneShotTimer timer;
  timer.Start(FROM_HERE, base::Milliseconds(10), run_loop.QuitClosure());
  run_loop.Run();
  EXPECT_FALSE(timer.IsRunning());
}

TEST(TaskTest, ThreadPoolFlush) {
  std::atomic<int> ran{0};
  for (int i = 0; i < 10; ++i) {
    base::ThreadPool::PostTask(
        FROM_HERE, {base::MayBlock()},
        base::BindOnce([](std::atomic<int>* counter) { ++(*counter); }, &ran));
  }
  base::ThreadPoolInstance::Get()->FlushForTesting();
  EXPECT_EQ(10, ran.load());
}

TEST(TaskTest, CurrentThreadTaskRunnerIsSequenced) {
  scoped_refptr<base::SequencedTaskRunner> runner =
      base::SequencedTaskRunner::GetCurrentDefault();
  EXPECT_TRUE(runner);
  EXPECT_EQ(base::SingleThreadTaskRunner::GetCurrentDefault(), runner);
}

}  // namespace
