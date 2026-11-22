// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Tests for base/time and base/timer.

#include <string>

#include "base/strings/string_number_conversions.h"
#include "base/threading/platform_thread.h"
#include "base/time/time.h"
#include "base/time/time_delta_from_string.h"
#include "base/timer/elapsed_timer.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace {

TEST(TimeTest, DeltaArithmetic) {
  const base::TimeDelta delta = base::Milliseconds(1500);
  EXPECT_EQ(1, delta.InSeconds());
  EXPECT_EQ(1500, delta.InMilliseconds());
  EXPECT_DOUBLE_EQ(1.5, delta.InSecondsF());
  EXPECT_EQ(base::Seconds(2) - base::Milliseconds(500), delta);
  EXPECT_TRUE(base::Seconds(1) < delta);
}

TEST(TimeTest, NowAndEpoch) {
  const base::Time now = base::Time::Now();
  EXPECT_GT(now, base::Time());
  EXPECT_GT(now.ToTimeT(), 1600000000);

  // 2001-09-09T01:46:40Z is unix time 1000000000.
  const base::Time known = base::Time::FromTimeT(1000000000);
  EXPECT_EQ(1000000000, known.ToTimeT());
  EXPECT_EQ(known, base::Time::UnixEpoch() + base::Seconds(1000000000));
}

TEST(TimeTest, TimeTicksAndSleep) {
  const base::TimeTicks start = base::TimeTicks::Now();
  base::PlatformThread::Sleep(base::Milliseconds(5));
  const base::TimeDelta elapsed = base::TimeTicks::Now() - start;
  EXPECT_GE(elapsed, base::Milliseconds(5));

  const base::TimeTicks now = base::TimeTicks::Now();
  EXPECT_FALSE(now.is_null());
  EXPECT_TRUE(base::TimeTicks() < now);
}

TEST(TimeTest, ElapsedTimer) {
  base::ElapsedTimer timer;
  base::PlatformThread::Sleep(base::Milliseconds(10));
  const base::TimeDelta elapsed = timer.Elapsed();
  EXPECT_GE(elapsed, base::Milliseconds(10));
}

TEST(TimeTest, DeltaFromString) {
  // base/time/time_delta_from_string.cc parses Go-style durations.
  const std::optional<base::TimeDelta> delta =
      base::TimeDeltaFromString("1.5s");
  ASSERT_TRUE(delta.has_value());
  EXPECT_EQ(base::Milliseconds(1500), *delta);
}

TEST(TimeTest, ExplodedRoundTrip) {
  const base::Time time = base::Time::FromTimeT(86400 * 365 + 366 * 86400);
  base::Time::Exploded exploded;
  time.UTCExplode(&exploded);
  base::Time round_tripped;
  ASSERT_TRUE(base::Time::FromUTCExploded(exploded, &round_tripped));
  EXPECT_EQ(round_tripped, time);
}

}  // namespace

