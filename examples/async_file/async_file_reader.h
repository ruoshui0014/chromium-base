// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef EXAMPLES_ASYNC_FILE_ASYNC_FILE_READER_H_
#define EXAMPLES_ASYNC_FILE_ASYNC_FILE_READER_H_

#include <memory>
#include <string>

#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/files/file_proxy.h"
#include "base/functional/callback.h"
#include "base/memory/ref_counted.h"
#include "base/memory/scoped_refptr.h"

namespace examples {

// 用 base::FileProxy 实现的整文件异步读取。
//
// 线程模型：
//   * 所有真正的文件操作（open/read/info）都由 base::FileProxy 投递到
//     ThreadPool 的 MayBlock 序列上执行，不占用调用线程；
//   * 每个操作的回调通过 TaskRunner::PostTaskAndReply 回到调用 Start() 的
//     序列（示例里是跑 RunLoop 的主线程），所以回调里可以直接操作 UI/状态。
//
// 用法（见 main.cc）：
//   auto reader = AsyncFileReader::Create(path, 256 * 1024);
//   reader->Start(progress_cb, done_cb);
//   run_loop.Run();   // done_cb 里 Quit()
//
// 生命周期：内部用 RefCountedThreadSafe，每个异步回调都持有 self 引用，
// 因此即使调用方提前丢掉 scoped_refptr，读取也会安全完成。
class AsyncFileReader : public base::RefCountedThreadSafe<AsyncFileReader> {
 public:
  // (已读字节数, 文件总字节数)
  using ProgressCallback =
      base::RepeatingCallback<void(int64_t bytes_read, int64_t total_bytes)>;
  // (错误码, 文件内容, 分块数量)
  using DoneCallback = base::OnceCallback<void(base::File::Error error,
                                               std::string contents,
                                               int chunk_count)>;

  // |chunk_size| 是每次 Read 的字节数，建议对齐 64KB～1MB。
  static scoped_refptr<AsyncFileReader> Create(base::FilePath path,
                                               int chunk_size);

  // 开始读取；两个回调都在调用 Start() 的序列上执行。
  void Start(ProgressCallback progress, DoneCallback done);

 private:
  friend class base::RefCountedThreadSafe<AsyncFileReader>;

  AsyncFileReader(base::FilePath path, int chunk_size);
  ~AsyncFileReader();

  void OnOpened(base::File::Error error);
  void OnGotInfo(base::File::Error error, const base::File::Info& info);
  void ReadNextChunk();
  void OnChunkRead(base::File::Error error, base::span<const char> data);
  void Finish(base::File::Error error);

  const base::FilePath path_;
  const int chunk_size_;

  // FileProxy 不是线程安全的，也不是 refcounted：由本对象独占持有。
  std::unique_ptr<base::FileProxy> proxy_;

  std::string contents_;
  int64_t offset_ = 0;
  int64_t total_bytes_ = 0;
  int chunk_count_ = 0;

  ProgressCallback progress_;
  DoneCallback done_;
};

}  // namespace examples

#endif  // EXAMPLES_ASYNC_FILE_ASYNC_FILE_READER_H_
