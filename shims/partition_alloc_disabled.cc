// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Linker stubs for the PartitionAlloc build of //base.
//
// This repository builds //base with use_partition_alloc = false (see
// tools/gen_config.py), so base/allocator/** and the partition_alloc library
// itself are not compiled.  Two pieces of //base still reference the allocator
// at link time:
//
//   base/memory/shared_memory_security_policy.cc  partition_alloc::
//                                                     ReleaseReservation()
//   base/threading/thread_local_storage.cc        PoissonAllocationSampler::
//                                                     ScopedMuteThreadSamples
//
// Both are quota bookkeeping for the allocator; with no PartitionAlloc there is
// no reservation to release and no sampling to mute.

#include "base/sampling_heap_profiler/poisson_allocation_sampler.h"
#include "partition_alloc/page_allocator.h"

namespace partition_alloc {

bool ReleaseReservation() {
  // Nothing was reserved in the first place.
  return true;
}

}  // namespace partition_alloc

namespace base {

PoissonAllocationSampler::ScopedMuteThreadSamples::ScopedMuteThreadSamples() =
    default;

PoissonAllocationSampler::ScopedMuteThreadSamples::~ScopedMuteThreadSamples() =
    default;

// static
bool PoissonAllocationSampler::ScopedMuteThreadSamples::IsMuted() {
  return false;
}

}  // namespace base
