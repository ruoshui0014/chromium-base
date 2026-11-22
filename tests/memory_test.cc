// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Tests for base/memory: refcounting, weak pointers, raw_ptr, spans and shared
// memory (the Windows platform implementations).

#include <cstring>
#include <string>

#include "base/containers/span.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/read_only_shared_memory_region.h"
#include "base/memory/ref_counted.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/unsafe_shared_memory_region.h"
#include "base/memory/weak_ptr.h"
#include "base/memory/writable_shared_memory_region.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace {

class RefCountedObject : public base::RefCounted<RefCountedObject> {
 public:
  explicit RefCountedObject(int value) : value_(value) {}
  int value() const { return value_; }

 private:
  friend class base::RefCounted<RefCountedObject>;
  ~RefCountedObject() = default;

  int value_;
};

class WeakOwner {
 public:
  WeakOwner() : weak_factory_(this) {}

  base::WeakPtr<WeakOwner> GetWeakPtr() { return weak_factory_.GetWeakPtr(); }

 private:
  base::WeakPtrFactory<WeakOwner> weak_factory_{this};
};

TEST(MemoryTest, RefCounted) {
  scoped_refptr<RefCountedObject> object =
      base::MakeRefCounted<RefCountedObject>(7);
  EXPECT_EQ(7, object->value());
  EXPECT_TRUE(object->HasOneRef());

  scoped_refptr<RefCountedObject> copy = object;
  EXPECT_FALSE(object->HasOneRef());
  copy = nullptr;
  EXPECT_TRUE(object->HasOneRef());
}

TEST(MemoryTest, WeakPtr) {
  auto owner = std::make_unique<WeakOwner>();
  base::WeakPtr<WeakOwner> weak = owner->GetWeakPtr();
  EXPECT_TRUE(weak);
  owner.reset();
  EXPECT_FALSE(weak);
  EXPECT_EQ(nullptr, weak.get());
}

TEST(MemoryTest, RawPtr) {
  int value = 5;
  base::raw_ptr<int> ptr = &value;
  EXPECT_EQ(5, *ptr);
  *ptr = 6;
  EXPECT_EQ(6, value);
  EXPECT_TRUE(ptr);
  ptr = nullptr;
  EXPECT_FALSE(ptr);

  base::raw_ref<int> ref(value);
  *ref += 1;
  EXPECT_EQ(7, value);
}

TEST(MemoryTest, Span) {
  int data[] = {1, 2, 3, 4};
  base::span<int> span(data);
  EXPECT_EQ(4u, span.size());
  EXPECT_EQ(1, span.front());
  EXPECT_EQ(4, span.back());
  EXPECT_EQ(2, span[1]);

  base::span<int> sub = span.subspan(size_t{1}, size_t{2});
  ASSERT_EQ(2u, sub.size());
  EXPECT_EQ(2, sub[0]);
}

TEST(MemoryTest, UnsafeSharedMemory) {
  base::UnsafeSharedMemoryRegion region =
      base::UnsafeSharedMemoryRegion::Create(4096);
  ASSERT_TRUE(region.IsValid());
  EXPECT_EQ(4096u, region.GetSize());

  base::WritableSharedMemoryMapping mapping = region.Map();
  ASSERT_TRUE(mapping.IsValid());
  const char message[] = "shared memory";
  std::memcpy(mapping.memory(), message, sizeof(message));

  base::UnsafeSharedMemoryRegion duplicate = region.Duplicate();
  ASSERT_TRUE(duplicate.IsValid());
  base::WritableSharedMemoryMapping read_mapping = duplicate.Map();
  ASSERT_TRUE(read_mapping.IsValid());
  EXPECT_EQ(0, std::memcmp(read_mapping.memory(), message, sizeof(message)));
}

TEST(MemoryTest, ReadOnlySharedMemory) {
  base::WritableSharedMemoryRegion writable =
      base::WritableSharedMemoryRegion::Create(128);
  ASSERT_TRUE(writable.IsValid());

  base::WritableSharedMemoryMapping writable_mapping = writable.Map();
  ASSERT_TRUE(writable_mapping.IsValid());
  static constexpr char kData[] = "read-only";
  std::memcpy(writable_mapping.memory(), kData, sizeof(kData));

  base::ReadOnlySharedMemoryRegion read_only =
      base::WritableSharedMemoryRegion::ConvertToReadOnly(std::move(writable));
  ASSERT_TRUE(read_only.IsValid());

  base::ReadOnlySharedMemoryMapping mapping = read_only.Map();
  ASSERT_TRUE(mapping.IsValid());
  EXPECT_EQ(std::string(kData),
            std::string(static_cast<const char*>(mapping.memory())));
}

}  // namespace





