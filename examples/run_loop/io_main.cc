// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// RunLoop 如何处理 I/O（Windows）。
//
// 先说结论：RunLoop 本身不碰 I/O，它只做两件事——跑消息泵、判断何时退出。
// I/O 的接入点有两个：
//
//   A. 消息泵本身就是 I/O 完成端口（Windows 上是 MessagePumpForIO，基于 IOCP）
//      * 线程用 MessagePumpType::IO 创建：base::SingleThreadTaskExecutor
//      * 把句柄注册进完成端口：base::IOWatcher::Get()->RegisterIOHandler(...)
//      * 发起 overlapped I/O（ReadFile / WSARecv / AcceptEx / ...），把
//        IOContext::GetOverlapped() 传进去
//      * 完成时消息泵在跑 RunLoop 的线程上回调 IOHandler::OnIOCompleted()
//      * 回调里通常投递一个任务（例如 run_loop.QuitClosure()）继续后续逻辑
//
//   B. 普通文件这类"阻塞更简单"的 I/O 丢给线程池，RunLoop 只等结果
//      * base::ThreadPool::PostTaskAndReplyWithResult(..., MayBlock(), ...)
//      * 回调里再 Quit() 退出 RunLoop
//
// 本文件三个案例：
//   1. IOCP 异步读文件；
//   2. IOCP 异步 recv 一个回环 TCP 连接；
//   3. 线程池执行阻塞读 + RunLoop 等待结果。
//
// 构建运行（仓库根目录）：
//   xmake f -m release --runtimes=MD -y
//   xmake build base_io_demo
//   xmake run base_io_demo

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <fstream>
#include <iostream>
#include <string>
#include <utility>

#include "base/at_exit.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/message_loop/io_watcher.h"
#include "base/message_loop/message_pump_type.h"
#include "base/message_loop/message_pump_win.h"
#include "base/run_loop.h"
#include "base/task/single_thread_task_executor.h"
#include "base/task/thread_pool.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/timer/elapsed_timer.h"

namespace {

base::ElapsedTimer g_elapsed;

void Log(const std::string& tag, const std::string& message) {
  std::cout << "[" << g_elapsed.Elapsed().InMilliseconds() << " ms] " << tag
            << ": " << message << std::endl;
}

std::wstring TempFilePath() {
  wchar_t temp_dir[MAX_PATH] = {};
  ::GetTempPathW(MAX_PATH, temp_dir);
  return std::wstring(temp_dir) + L"chromium_base_run_loop_io.txt";
}

// 造一个内容固定的临时文件，返回是否成功。
bool WriteTempFile(const std::wstring& path, const std::string& contents) {
  HANDLE writer = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                                CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (writer == INVALID_HANDLE_VALUE) {
    return false;
  }
  DWORD written = 0;
  const bool ok =
      ::WriteFile(writer, contents.data(), static_cast<DWORD>(contents.size()),
                  &written, nullptr) != 0;
  ::CloseHandle(writer);
  return ok && written == contents.size();
}

// ---------------------------------------------------------------------------
// 案例 1：IOCP 异步读文件。
//
// 关键点：文件句柄必须用 FILE_FLAG_OVERLAPPED 打开；ReadFile 的
// lpNumberOfBytesRead 传 nullptr，OVERLAPPED 用 IOContext 提供的那个，
// 完成通知就会带着同一个 OVERLAPPED 回到 OnIOCompleted()。
// ---------------------------------------------------------------------------
struct FileReadState {
  base::MessagePumpForIO::IOContext context;
  char buffer[128] = {};
  DWORD bytes_read = 0;
  DWORD error = 0;
  base::RepeatingClosure on_done;
};

class FileReadHandler : public base::MessagePumpForIO::IOHandler {
 public:
  explicit FileReadHandler(FileReadState* state)
      : IOHandler(FROM_HERE), state_(state) {}

  void OnIOCompleted(base::MessagePumpForIO::IOContext* context,
                     DWORD bytes_transferred,
                     DWORD error) override {
    state_->bytes_read = bytes_transferred;
    state_->error = error;
    Log("io-file", "完成端口回调：bytes=" + std::to_string(bytes_transferred) +
                       " error=" + std::to_string(error));
    // 在 I/O 回调里不要跑嵌套循环，投递任务让 RunLoop 在下一轮处理即可。
    state_->on_done.Run();
  }

 private:
  FileReadState* state_;
};

void DemoAsyncFileRead() {
  const std::wstring path = TempFilePath();
  const std::string payload = "hello from IOCP";

  if (!WriteTempFile(path, payload)) {
    Log("io-file", "创建临时文件失败");
    return;
  }

  HANDLE file = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED,
                              nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    Log("io-file", "以 OVERLAPPED 方式打开文件失败");
    return;
  }

  base::RunLoop run_loop;
  FileReadState state;
  state.on_done = run_loop.QuitClosure();
  FileReadHandler handler(&state);

  // 把句柄挂到当前 IO 线程的完成端口。
  if (!base::IOWatcher::Get()->RegisterIOHandler(file, &handler)) {
    Log("io-file", "RegisterIOHandler 失败（当前线程不是 I/O 线程？）");
    ::CloseHandle(file);
    return;
  }

  Log("io-file", "发起 ReadFile(OVERLAPPED)，RunLoop 等待完成");
  if (!::ReadFile(file, state.buffer, sizeof(state.buffer) - 1, nullptr,
                  state.context.GetOverlapped())) {
    const DWORD last_error = ::GetLastError();
    if (last_error != ERROR_IO_PENDING) {
      Log("io-file", "ReadFile 失败，error=" + std::to_string(last_error));
      ::CloseHandle(file);
      return;
    }
  }

  run_loop.Run();  // 消息泵等 IOCP 完成包

  ::CloseHandle(file);
  ::DeleteFileW(path.c_str());
  Log("io-file", "读到: " + std::string(state.buffer, state.bytes_read));
}

// ---------------------------------------------------------------------------
// 案例 2：IOCP 异步 recv 一个回环 TCP 连接。
//
// socket 同样可以挂到完成端口；WSARecv 的 lpOverlapped 用 IOContext 的，
// 完成时 OnIOCompleted 里 DWORD error 是 WSA 错误码。
// ---------------------------------------------------------------------------
struct SocketReadState {
  base::MessagePumpForIO::IOContext context;
  WSABUF wsabuf = {};
  char buffer[128] = {};
  DWORD bytes_read = 0;
  DWORD error = 0;
  base::RepeatingClosure on_done;
};

class SocketReadHandler : public base::MessagePumpForIO::IOHandler {
 public:
  explicit SocketReadHandler(SocketReadState* state)
      : IOHandler(FROM_HERE), state_(state) {}

  void OnIOCompleted(base::MessagePumpForIO::IOContext* context,
                     DWORD bytes_transferred,
                     DWORD error) override {
    state_->bytes_read = bytes_transferred;
    state_->error = error;
    Log("io-socket",
        "完成端口回调：bytes=" + std::to_string(bytes_transferred) +
            " error=" + std::to_string(error));
    state_->on_done.Run();
  }

 private:
  SocketReadState* state_;
};

void DemoAsyncSocketRead() {
  WSADATA wsa_data = {};
  if (::WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
    Log("io-socket", "WSAStartup 失败");
    return;
  }

  SOCKET listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  sockaddr_in address = {};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = 0;  // 让系统分配端口
  ::bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address));
  ::listen(listener, 1);

  int address_length = sizeof(address);
  ::getsockname(listener, reinterpret_cast<sockaddr*>(&address),
                &address_length);

  SOCKET client = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  ::connect(client, reinterpret_cast<sockaddr*>(&address), sizeof(address));
  SOCKET server = ::accept(listener, nullptr, nullptr);
  ::closesocket(listener);

  if (server == INVALID_SOCKET) {
    Log("io-socket", "accept 失败");
    ::closesocket(client);
    ::WSACleanup();
    return;
  }

  base::RunLoop run_loop;
  SocketReadState state;
  state.wsabuf.buf = state.buffer;
  state.wsabuf.len = sizeof(state.buffer) - 1;
  state.on_done = run_loop.QuitClosure();
  SocketReadHandler handler(&state);

  if (!base::IOWatcher::Get()->RegisterIOHandler(
          reinterpret_cast<HANDLE>(server), &handler)) {
    Log("io-socket", "RegisterIOHandler 失败");
    ::closesocket(server);
    ::closesocket(client);
    ::WSACleanup();
    return;
  }

  DWORD flags = 0;
  Log("io-socket", "发起 WSARecv(OVERLAPPED)，客户端随后 send");
  const int recv_result =
      ::WSARecv(server, &state.wsabuf, 1, nullptr, &flags,
                state.context.GetOverlapped(), nullptr);
  if (recv_result == SOCKET_ERROR && ::WSAGetLastError() != WSA_IO_PENDING) {
    Log("io-socket", "WSARecv 失败，error=" +
                         std::to_string(::WSAGetLastError()));
  }
  ::send(client, "ping from socket", 16, 0);

  run_loop.Run();

  ::closesocket(server);
  ::closesocket(client);
  ::WSACleanup();
  Log("io-socket", "收到: " + std::string(state.buffer, state.bytes_read));
}

// ---------------------------------------------------------------------------
// 案例 3：阻塞 I/O 交给线程池，RunLoop 只等结果。
//
// 普通文件读用 IOCP 需要 FILE_FLAG_OVERLAPPED，且要自己管缓冲区生命周期；
// base 里更常见的做法是 MayBlock() 任务 + RunLoop 等待。
// ---------------------------------------------------------------------------
std::string ReadFileBlocking(const std::wstring& path) {
  std::ifstream stream(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(stream),
                     std::istreambuf_iterator<char>());
}

void DemoBlockingIoOnThreadPool() {
  // 案例 1 的临时文件已经被删掉，这里单独造一个。
  const std::wstring path =
      std::wstring(TempFilePath()) + L".pool";
  if (!WriteTempFile(path, "read by a thread pool worker")) {
    Log("io-pool", "创建临时文件失败");
    return;
  }

  Log("io-pool", "PostTaskAndReplyWithResult(MayBlock) 读文件");

  base::RunLoop run_loop;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ReadFileBlocking, path),
      base::BindOnce(
          [](base::RepeatingClosure quit, std::string contents) {
            Log("io-pool", contents.empty()
                               ? std::string("读到空内容（文件不存在？）")
                               : "线程池读完: " + contents);
            std::move(quit).Run();
          },
          run_loop.QuitClosure()));

  run_loop.Run();
  ::DeleteFileW(path.c_str());
  Log("io-pool", "RunLoop 拿到结果并退出");
}

}  // namespace

int main() {
  base::AtExitManager at_exit_manager;
  base::ThreadPoolInstance::CreateAndStartWithDefaultParams("run-loop-io-demo");

  {
    // MessagePumpType::IO：Windows 上创建 MessagePumpForIO（IOCP 驱动），
    // 这也是 IOWatcher::Get() 能返回有效指针的前提。
    base::SingleThreadTaskExecutor executor(base::MessagePumpType::IO);
    Log("main", "IO 线程就绪（MessagePumpForIO / IOCP）");

    DemoAsyncFileRead();
    DemoAsyncSocketRead();
    DemoBlockingIoOnThreadPool();
  }

  base::ThreadPoolInstance::Get()->Shutdown();
  Log("main", "全部 I/O 案例完成");
  return 0;
}
