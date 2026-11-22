// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Tests for base/threading and base/synchronization on Windows.

#include <atomic>

#include "base/dcheck_is_on.h"
#include "base/functional/bind.h"
#include "base/synchronization/condition_variable.h"
#include "base/synchronization/lock.h"
#include "base/synchronization/waitable_event.h"
#include "base/threading/platform_thread.h"
#include "base/sequence_checker.h"
#include "base/threading/simple_thread.h"
#include "base/threading/thread.h"
#include "base/threading/thread_checker.h"
#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace {

TEST(SyncTest, WaitableEventManualReset) {
  base::WaitableEvent event(base::WaitableEvent::ResetPolicy::MANUAL,
                            base::WaitableEvent::InitialState::NOT_SIGNALED);
  EXPECT_FALSE(event.IsSignaled());

  event.Signal();
  EXPECT_TRUE(event.IsSignaled());
  EXPECT_TRUE(event.TimedWait(base::Milliseconds(10)));
  // Manual reset stays signaled.
  EXPECT_TRUE(event.TimedWait(base::Milliseconds(10)));

  event.Reset();
  EXPECT_FALSE(event.IsSignaled());
  EXPECT_FALSE(event.TimedWait(base::Milliseconds(1)));
}

TEST(SyncTest, WaitableEventCrossThread) {
  base::WaitableEvent event(base::WaitableEvent::ResetPolicy::AUTOMATIC,
                            base::WaitableEvent::InitialState::NOT_SIGNALED);
  base::Thread thread("signaller");
  ASSERT_TRUE(thread.Start());

  thread.task_runner()->PostTask(
      FROM_HERE, base::BindOnce(&base::WaitableEvent::Signal,
                                base::Unretained(&event)));
  EXPECT_TRUE(event.TimedWait(base::Seconds(10)));
  thread.Stop();
}

TEST(SyncTest, LockAndConditionVariable) {
  base::Lock lock;
  base::ConditionVariable cv(&lock);
  bool ready = false;
  std::atomic<int> observed{0};

  base::Thread thread("waiter");
  ASSERT_TRUE(thread.Start());
  thread.task_runner()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::Lock* lock, base::ConditionVariable* cv,
                        bool* ready, std::atomic<int>* observed) {
                       base::AutoLock auto_lock(*lock);
                       while (!*ready) {
                         cv->Wait();
                       }
                       observed->store(1);
                       cv->Signal();
                     },
                     &lock, &cv, &ready, &observed));

  {
    base::AutoLock auto_lock(lock);
    ready = true;
    cv.Signal();
  }
  {
    base::AutoLock auto_lock(lock);
    while (observed.load() == 0) {
      cv.TimedWait(base::Milliseconds(100));
    }
  }
  EXPECT_EQ(1, observed.load());
  thread.Stop();
}

TEST(SyncTest, ThreadTaskRunner) {
  base::Thread thread("worker");
  ASSERT_TRUE(thread.Start());
  EXPECT_TRUE(thread.task_runner());

  base::WaitableEvent done(base::WaitableEvent::ResetPolicy::MANUAL,
                           base::WaitableEvent::InitialState::NOT_SIGNALED);
  std::atomic<base::PlatformThreadId> worker_id{};

  thread.task_runner()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](std::atomic<base::PlatformThreadId>* id,
                        base::WaitableEvent* event) {
                       id->store(base::PlatformThread::CurrentId());
                       event->Signal();
                     },
                     &worker_id, &done));

  ASSERT_TRUE(done.TimedWait(base::Seconds(10)));
  EXPECT_NE(base::PlatformThread::CurrentId(), worker_id.load());
  thread.Stop();
}

TEST(SyncTest, ThreadChecker) {
  base::ThreadChecker checker;
  EXPECT_TRUE(checker.CalledOnValidThread());

  // ThreadChecker is a debug-only facility: in release builds it always
  // reports success, so the cross-thread assertion below only holds when
  // DCHECKs are enabled.
  if (!DCHECK_IS_ON()) {
    GTEST_SKIP() << "ThreadChecker is inert without DCHECKs";
  }

  base::Thread thread("checker");
  ASSERT_TRUE(thread.Start());
  base::WaitableEvent done(base::WaitableEvent::ResetPolicy::MANUAL,
                           base::WaitableEvent::InitialState::NOT_SIGNALED);
  std::atomic<bool> valid_on_other_thread{true};

  thread.task_runner()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::ThreadChecker* checker, std::atomic<bool>* valid,
             base::WaitableEvent* event) {
            valid->store(checker->CalledOnValidThread());
            event->Signal();
          },
          &checker, &valid_on_other_thread, &done));
  ASSERT_TRUE(done.TimedWait(base::Seconds(10)));
  EXPECT_FALSE(valid_on_other_thread.load());
  thread.Stop();
}

TEST(SyncTest, SequenceChecker) {
  base::SequenceChecker checker;
  EXPECT_TRUE(checker.CalledOnValidSequence());
  checker.DetachFromSequence();
  EXPECT_TRUE(checker.CalledOnValidSequence());
}

TEST(SyncTest, SimpleThread) {
  class Runner : public base::SimpleThread {
   public:
    Runner() : base::SimpleThread("simple") {}
    void Run() override { ++runs; }
    std::atomic<int> runs{0};
  };

  Runner runner;
  runner.Start();
  runner.Join();
  EXPECT_EQ(1, runner.runs.load());
}

TEST(SyncTest, PlatformThreadSelf) {
  const base::PlatformThreadId current = base::PlatformThread::CurrentId();
  EXPECT_TRUE(current == base::PlatformThread::CurrentId());
}

}  // namespace



