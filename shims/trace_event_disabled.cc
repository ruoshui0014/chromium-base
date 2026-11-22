// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// No-op implementations of the two trace_event entry points that //base calls
// unconditionally even when BUILDFLAG(ENABLE_BASE_TRACING) is 0.
//
// In Chromium they live in base/trace_event/{histogram_scope,
// heap_profiler_allocation_context_tracker}.cc, which are compiled only when
// base tracing (perfetto) is enabled.  Their callers are not guarded by the
// buildflag:
//
//   base/metrics/histogram_base.cc      HistogramScope::GetFlowId()
//   base/threading/thread_id_name_manager.cc
//                                       AllocationContextTracker::
//                                           SetCurrentThreadName()
//
// Both are pure instrumentation: with tracing disabled the flow id is absent
// (std::nullopt) and the heap profiler does not track thread names.

#include <cstdint>
#include <optional>

#include "base/trace_event/heap_profiler_allocation_context_tracker.h"
#include "base/trace_event/histogram_scope.h"

namespace base::trace_event {

// static
std::optional<uint64_t> HistogramScope::GetFlowId() {
  return std::nullopt;
}

// static
void AllocationContextTracker::SetCurrentThreadName(const char* /*name*/) {}

}  // namespace base::trace_event
