// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "examples/async_file/async_file_reader.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"

namespace examples {

namespace {

// FileProxy 的阻塞操作全部跑在这个 runner 上（线程池，允许阻塞）。
scoped_refptr<base::SequencedTaskRunner> IoTaskRunner() {
  return base::ThreadPool::CreateSequencedTaskRunner(
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE});
}

}  // namespace

// static
scoped_refptr<AsyncFileReader> AsyncFileReader::Create(base::FilePath path,
                                                       int chunk_size) {
  return base::WrapRefCounted(
      new AsyncFileReader(std::move(path), chunk_size));
}

AsyncFileReader::AsyncFileReader(base::FilePath path, int chunk_size)
    : path_(std::move(path)), chunk_size_(chunk_size) {}

AsyncFileReader::~AsyncFileReader() = default;

void AsyncFileReader::Start(ProgressCallback progress, DoneCallback done) {
  progress_ = std::move(progress);
  done_ = std::move(done);

  proxy_ = std::make_unique<base::FileProxy>(IoTaskRunner().get());
  proxy_->CreateOrOpen(
      path_, base::File::FLAG_OPEN | base::File::FLAG_READ,
      base::BindOnce(&AsyncFileReader::OnOpened, base::WrapRefCounted(this)));
}

void AsyncFileReader::OnOpened(base::File::Error error) {
  if (error != base::File::FILE_OK) {
    Finish(error);
    return;
  }
  // 先拿文件大小，进度回调和最终结果都用得上。
  proxy_->GetInfo(base::BindOnce(&AsyncFileReader::OnGotInfo,
                                 base::WrapRefCounted(this)));
}

void AsyncFileReader::OnGotInfo(base::File::Error error,
                                const base::File::Info& info) {
  if (error != base::File::FILE_OK) {
    Finish(error);
    return;
  }
  total_bytes_ = info.size;
  if (total_bytes_ == 0) {  // 空文件：不用发起 Read。
    Finish(base::File::FILE_OK);
    return;
  }
  contents_.reserve(static_cast<size_t>(info.size));
  ReadNextChunk();
}

void AsyncFileReader::ReadNextChunk() {
  if (!proxy_->Read(offset_, chunk_size_,
                    base::BindOnce(&AsyncFileReader::OnChunkRead,
                                   base::WrapRefCounted(this)))) {
    Finish(base::File::FILE_ERROR_FAILED);
  }
}

void AsyncFileReader::OnChunkRead(base::File::Error error,
                                  base::span<const char> data) {
  if (error != base::File::FILE_OK) {
    Finish(error);
    return;
  }

  contents_.append(data.data(), data.size());
  offset_ += static_cast<int64_t>(data.size());
  ++chunk_count_;

  if (progress_) {
    progress_.Run(offset_, total_bytes_);
  }

  if (offset_ == total_bytes_) {
    // 已知文件大小，读到长度就结束，不再多发一次 Read 探测 EOF。
    Finish(base::File::FILE_OK);
    return;
  }
  if (data.size() < static_cast<size_t>(chunk_size_)) {
    // 文件在读取过程中被截断了。
    Finish(base::File::FILE_ERROR_FAILED);
    return;
  }

  ReadNextChunk();
}

void AsyncFileReader::Finish(base::File::Error error) {
  // 移动出去，避免回调里重入时再次触发。
  DoneCallback done = std::move(done_);
  std::string contents = std::move(contents_);
  progress_ = ProgressCallback();

  if (done) {
    std::move(done).Run(error, std::move(contents), chunk_count_);
  }
}

}  // namespace examples
