// Copyright 2024 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Tests for base/files (Linux and Windows code paths are both compiled into the
// library; this exercises the Windows ones).

#include <optional>
#include <string>
#include <vector>

#include "base/files/file.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace {

TEST(FilePathTest, BasicOperations) {
  const base::FilePath path(FILE_PATH_LITERAL("C:\\dir\\sub\\file.tar.gz"));
  EXPECT_EQ(FILE_PATH_LITERAL("file.tar.gz"), path.BaseName().value());
  // Extension() returns everything after the first dot in the base name;
  // FinalExtension() returns the last one.
  EXPECT_EQ(FILE_PATH_LITERAL(".tar.gz"), path.Extension());
  EXPECT_EQ(FILE_PATH_LITERAL(".gz"), path.FinalExtension());
  EXPECT_EQ(FILE_PATH_LITERAL("C:\\dir\\sub"), path.DirName().value());
  EXPECT_TRUE(path.IsAbsolute());
  EXPECT_FALSE(path.ReferencesParent());

  base::FilePath appended = path.DirName().Append(FILE_PATH_LITERAL("x.txt"));
  EXPECT_EQ(FILE_PATH_LITERAL("C:\\dir\\sub\\x.txt"), appended.value());
}

TEST(FilePathTest, Utf8RoundTrip) {
  const std::string utf8 = "\xe6\xb5\x8b\xe8\xaf\x95/test.txt";  // 娴嬭瘯
  const base::FilePath path = base::FilePath::FromUTF8Unsafe(utf8);
  EXPECT_EQ(utf8, path.AsUTF8Unsafe());
  EXPECT_EQ(FILE_PATH_LITERAL("test.txt"), path.BaseName().value());
}

TEST(FilePathTest, NormalizePathSeparators) {
  base::FilePath path(FILE_PATH_LITERAL("a/b\\c"));
  path = path.NormalizePathSeparators();
  EXPECT_EQ(FILE_PATH_LITERAL("a\\b\\c"), path.value());
}

TEST(FilesTest, TempDirAndFileIo) {
  base::ScopedTempDir temp_dir;
  ASSERT_TRUE(temp_dir.CreateUniqueTempDir());
  const base::FilePath file_path =
      temp_dir.GetPath().Append(FILE_PATH_LITERAL("data.txt"));

  const std::string contents = "hello base";
  ASSERT_TRUE(base::WriteFile(file_path, contents));
  EXPECT_TRUE(base::PathExists(file_path));

  std::string read_back;
  ASSERT_TRUE(base::ReadFileToString(file_path, &read_back));
  EXPECT_EQ(contents, read_back);

  const std::optional<int64_t> size = base::GetFileSize(file_path);
  ASSERT_TRUE(size.has_value());
  EXPECT_EQ(static_cast<int64_t>(contents.size()), *size);

  // Scoped so that the file handle is closed before DeleteFile below: Windows
  // cannot delete a file that still has an open handle.
  {
    base::File file(file_path, base::File::FLAG_OPEN | base::File::FLAG_READ);
    ASSERT_TRUE(file.IsValid());
    base::File::Info info;
    ASSERT_TRUE(file.GetInfo(&info));
    EXPECT_EQ(static_cast<int64_t>(contents.size()), info.size);
    EXPECT_FALSE(info.is_directory);

    std::vector<char> buffer(contents.size());
    ASSERT_EQ(
        static_cast<int>(contents.size()),
        file.ReadAtCurrentPos(buffer.data(), static_cast<int>(buffer.size())));
    EXPECT_EQ(contents, std::string(buffer.data(), buffer.size()));
  }

  EXPECT_TRUE(base::DeleteFile(file_path));
  EXPECT_FALSE(base::PathExists(file_path));
}

TEST(FilesTest, FileWriteSeekRead) {
  base::ScopedTempDir temp_dir;
  ASSERT_TRUE(temp_dir.CreateUniqueTempDir());
  const base::FilePath path =
      temp_dir.GetPath().Append(FILE_PATH_LITERAL("rw.bin"));

  base::File file(path, base::File::FLAG_CREATE_ALWAYS | base::File::FLAG_READ |
                            base::File::FLAG_WRITE);
  ASSERT_TRUE(file.IsValid());
  const char payload[] = "0123456789";
  ASSERT_EQ(10, file.WriteAtCurrentPos(payload, 10));
  EXPECT_EQ(10, file.GetLength());

  ASSERT_TRUE(file.Seek(base::File::FROM_BEGIN, 4));
  char buf[3] = {};
  ASSERT_EQ(3, file.ReadAtCurrentPos(buf, 3));
  EXPECT_EQ("456", std::string(buf, 3));

  ASSERT_TRUE(file.Seek(base::File::FROM_END, -1));
  char last = 0;
  ASSERT_EQ(1, file.ReadAtCurrentPos(&last, 1));
  EXPECT_EQ('9', last);
}

TEST(FilesTest, FileEnumerator) {
  base::ScopedTempDir temp_dir;
  ASSERT_TRUE(temp_dir.CreateUniqueTempDir());
  ASSERT_TRUE(base::WriteFile(
      temp_dir.GetPath().Append(FILE_PATH_LITERAL("one.txt")), "1"));
  ASSERT_TRUE(base::WriteFile(
      temp_dir.GetPath().Append(FILE_PATH_LITERAL("two.txt")), "22"));

  base::FileEnumerator enumerator(temp_dir.GetPath(), /*recursive=*/false,
                                  base::FileEnumerator::FILES);
  int count = 0;
  int64_t total_size = 0;
  for (base::FilePath name = enumerator.Next(); !name.empty();
       name = enumerator.Next()) {
    ++count;
    total_size += enumerator.GetInfo().GetSize();
  }
  EXPECT_EQ(2, count);
  EXPECT_EQ(3, total_size);
}

TEST(FilesTest, DirectoryOperations) {
  base::ScopedTempDir temp_dir;
  ASSERT_TRUE(temp_dir.CreateUniqueTempDir());
  const base::FilePath nested =
      temp_dir.GetPath().Append(FILE_PATH_LITERAL("a\\b"));
  ASSERT_TRUE(base::CreateDirectory(nested));
  EXPECT_TRUE(base::DirectoryExists(nested));
  EXPECT_TRUE(base::DirectoryExists(temp_dir.GetPath()));
  EXPECT_FALSE(base::DirectoryExists(
      temp_dir.GetPath().Append(FILE_PATH_LITERAL("missing"))));
}

}  // namespace



