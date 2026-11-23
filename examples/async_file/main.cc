// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// 用 base 库实现文件异步读取。
//
// 组成部分（全部来自 base）：
//   * base::FileProxy        —— 把 open/read/info 投递到线程池执行
//   * base::ThreadPool        —— 提供 MayBlock 的任务序列（默认参数启动）
//   * base::SingleThreadTaskExecutor + base::RunLoop —— 主线程等待完成
//   * base::MD5Sum            —— 校验读到的内容
//
// 运行：
//   xmake f -m release --runtimes=MD -y
//   xmake build base_async_file_demo
//   xmake run base_async_file_demo

#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "base/at_exit.h"
#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/hash/md5.h"
#include "base/run_loop.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/single_thread_task_executor.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/timer/elapsed_timer.h"
#include "examples/async_file/async_file_reader.h"

namespace {

constexpr int64_t kFileSize = 8 * 1024 * 1024;  // 8 MB
constexpr int kChunkSize = 256 * 1024;          // 每次异步读 256 KB

// 确定性的文件内容，方便校验。
std::vector<uint8_t> MakePattern(int64_t size) {
  std::vector<uint8_t> data(static_cast<size_t>(size));
  for (int64_t i = 0; i < size; ++i) {
    data[static_cast<size_t>(i)] = static_cast<uint8_t>((i * 31 + 7) % 251);
  }
  return data;
}

std::string Md5Base16(base::span<const uint8_t> data) {
  base::MD5Digest digest;
  base::MD5Sum(data, &digest);
  return base::MD5DigestToBase16(digest);
}

bool WriteFileSync(const base::FilePath& path, base::span<const uint8_t> data) {
  base::File file(path, base::File::FLAG_CREATE_ALWAYS | base::File::FLAG_WRITE);
  if (!file.IsValid()) {
    return false;
  }
  return file.WriteAtCurrentPos(data) == data.size();
}

}  // namespace

int main() {
  base::AtExitManager at_exit_manager;
  base::ThreadPoolInstance::CreateAndStartWithDefaultParams(
      "async-file-demo");

  {
    // 主线程只需要一个默认消息泵：异步回调都会投递回这个序列。
    base::SingleThreadTaskExecutor executor;

    base::FilePath temp_dir;
    if (!base::GetTempDir(&temp_dir)) {
      std::cout << "GetTempDir failed" << std::endl;
      return 1;
    }
    const base::FilePath path =
        temp_dir.Append(FILE_PATH_LITERAL("chromium_base_async_file.bin"));

    const std::vector<uint8_t> pattern = MakePattern(kFileSize);
    if (!WriteFileSync(path, pattern)) {
      std::cout << "write test file failed" << std::endl;
      return 1;
    }
    const std::string expected_md5 = Md5Base16(pattern);
    std::cout << "测试文件: " << path.AsUTF8Unsafe() << " (" << kFileSize
              << " 字节), 期望 MD5=" << expected_md5 << std::endl;

    base::RunLoop run_loop;
    base::ElapsedTimer timer;
    bool callback_on_main_thread = false;

    auto reader = examples::AsyncFileReader::Create(path, kChunkSize);
    reader->Start(
        // 进度回调：每读完 2MB 打一行。
        base::BindRepeating(
            [](int64_t read, int64_t total) {
              if (read % (2 * 1024 * 1024) == 0 || read == total) {
                std::cout << "  进度: " << (read / 1024) << " / "
                          << (total / 1024) << " KB" << std::endl;
              }
            }),
        // 完成回调：校验内容并退出 RunLoop。
        base::BindOnce(
            [](int64_t expected_size, std::string expected_md5,
               base::ElapsedTimer* timer, bool* on_main_thread,
               base::RepeatingClosure quit, base::File::Error error,
               std::string contents, int chunks) {
              *on_main_thread =
                  base::SequencedTaskRunner::GetCurrentDefault()
                      ->RunsTasksInCurrentSequence();
              if (error != base::File::FILE_OK) {
                std::cout << "读取失败, error=" << static_cast<int>(error)
                          << std::endl;
                std::move(quit).Run();
                return;
              }
              const std::string actual_md5 = Md5Base16(base::as_byte_span(contents));
              const double seconds = timer->Elapsed().InSecondsF();
              std::cout << "读取完成: " << contents.size() << " 字节, " << chunks
                        << " 次异步 Read, 耗时 " << timer->Elapsed().InMilliseconds()
                        << " ms (" << (seconds > 0 ? contents.size() / seconds / 1e6 : 0)
                        << " MB/s)" << std::endl;
              std::cout << "  MD5=" << actual_md5
                        << (actual_md5 == expected_md5 ? " (与期望一致)"
                                                       : " (不匹配!)")
                        << std::endl;
              std::cout << "  大小校验: "
                        << (contents.size() == static_cast<size_t>(expected_size)
                                ? "通过"
                                : "失败")
                        << std::endl;
              std::cout << "  回调线程: "
                        << (*on_main_thread ? "主线程（RunLoop 所在序列）"
                                            : "非主线程!")
                        << std::endl;
              std::move(quit).Run();
            },
            kFileSize, expected_md5, &timer, &callback_on_main_thread,
            run_loop.QuitClosure()));

    std::cout << "开始异步读取（每次 " << (kChunkSize / 1024) << " KB）"
              << std::endl;
    run_loop.Run();

    base::DeleteFile(path);
  }

  base::ThreadPoolInstance::Get()->Shutdown();
  return 0;
}
