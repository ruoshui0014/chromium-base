// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// base::RunLoop 任务案例。
//
// 一个线程要跑任务，需要两样东西：
//   * 一个消息泵 + 当前线程的任务队列 —— 由 base::SingleThreadTaskExecutor 提供；
//   * 一个 base::RunLoop —— 它把「运行消息泵」和「退出条件」绑定在一起。
//
// 本文件演示 5 种最常用的组合：
//   1. PostTask + QuitClosure()：异步任务完成后退出循环；
//   2. PostDelayedTask + QuitWhenIdleClosure()：队列排空后退出（定时任务场景）；
//   3. 嵌套 RunLoop（Type::kNestableTasksAllowed）：在任务内部同步等待异步结果；
//   4. RepeatingTimer：周期任务，条件满足时在任务里 Quit()；
//   5. RunUntilIdle()：只排空队列、不进入阻塞循环（适合"现在就把活干完"）。
//
// 构建与运行（在仓库根目录）：
//   xmake f -m release --runtimes=MD -y
//   xmake build base_run_loop_demo
//   xmake run base_run_loop_demo
//
// 也可以作为独立工程构建（-P . 表示用当前目录的 xmake.lua，而不是上层仓库的）：
//   cd examples/run_loop
//   xmake f -P . -m release --runtimes=MD -y
//   xmake -P .
//   xmake run -P .

#include <iostream>
#include <string>
#include <utility>

#include "base/at_exit.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/run_loop.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/single_thread_task_executor.h"
#include "base/time/time.h"
#include "base/timer/elapsed_timer.h"
#include "base/timer/timer.h"

namespace {

base::ElapsedTimer g_elapsed;

// 所有输出都带上相对时间，方便观察任务的实际执行顺序。
void Log(const std::string& tag, const std::string& message) {
  std::cout << "[" << g_elapsed.Elapsed().InMilliseconds() << " ms] " << tag
            << ": " << message << std::endl;
}

// 把 RepeatingClosure 适配成 OnceClosure，避免依赖回调类型的隐式转换。
base::OnceClosure OnceFromRepeating(base::RepeatingClosure closure) {
  return base::BindOnce(
      [](base::RepeatingClosure closure) { std::move(closure).Run(); },
      std::move(closure));
}

// ---------------------------------------------------------------------------
// 案例 1：最基础的用法 —— 任务跑完调用 QuitClosure() 退出循环。
// ---------------------------------------------------------------------------
void DemoQuitClosure() {
  Log("case1", "PostTask 投递任务，Run() 进入消息循环");

  base::RunLoop run_loop;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::RepeatingClosure quit) {
            Log("case1", "任务执行中，IsRunningOnCurrentThread() = " +
                             std::string(base::RunLoop::IsRunningOnCurrentThread()
                                             ? "true"
                                             : "false"));
            Log("case1", "任务完成，调用 QuitClosure()");
            std::move(quit).Run();
          },
          run_loop.QuitClosure()));

  run_loop.Run();
  Log("case1", "Run() 返回，循环已退出");
}

// ---------------------------------------------------------------------------
// 案例 2：延时任务 + QuitWhenIdle() —— 队列里没有待执行任务时自动退出。
//         这是"等所有定时任务跑完再收尾"的常见写法。
// ---------------------------------------------------------------------------
void DemoDelayedTasks() {
  Log("case2", "投递 3 个延时任务，并用 QuitWhenIdleClosure 在排空后退出");

  base::RunLoop run_loop;
  auto task_runner = base::SequencedTaskRunner::GetCurrentDefault();
  for (int i = 1; i <= 3; ++i) {
    task_runner->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&Log, "case2",
                       "延时任务 " + std::to_string(i) + "（延迟 " +
                           std::to_string(20 * i) + " ms）"),
        base::Milliseconds(20 * i));
  }
  // 100ms 之后再检查空闲；此时上面的任务都已经执行完。
  task_runner->PostDelayedTask(FROM_HERE,
                               OnceFromRepeating(run_loop.QuitWhenIdleClosure()),
                               base::Milliseconds(100));

  run_loop.Run();
  Log("case2", "队列已排空，Run() 返回");
}

// ---------------------------------------------------------------------------
// 案例 3：嵌套 RunLoop —— 在一个任务内部"同步等待"另一个异步操作。
//         要点是 Type::kNestableTasksAllowed，否则嵌套的 Run() 不会派发任务，
//         会一直卡住。
// ---------------------------------------------------------------------------
int g_async_result = 0;

void StartAsyncWork(base::RepeatingClosure on_done) {
  // 用延时任务模拟一个 30ms 的异步操作。
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::RepeatingClosure done) {
            g_async_result = 42;
            Log("case3", "异步操作完成（此时 IsNestedOnCurrentThread() = " +
                             std::string(base::RunLoop::IsNestedOnCurrentThread()
                                             ? "true"
                                             : "false") +
                             "），唤醒嵌套循环");
            std::move(done).Run();
          },
          std::move(on_done)),
      base::Milliseconds(30));
}

void DemoNestedRunLoop() {
  Log("case3", "外层任务里再开一个嵌套 RunLoop");

  base::RunLoop outer;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce([] {
        base::RunLoop nested(base::RunLoop::Type::kNestableTasksAllowed);
        StartAsyncWork(nested.QuitClosure());

        Log("case3", "嵌套 Run() 阻塞等待异步结果...");
        nested.Run();  // 没有 kNestableTasksAllowed 这里会死等
        Log("case3",
            "拿到结果: " + std::to_string(g_async_result) + "，" +
                "IsNestedOnCurrentThread() = " +
                (base::RunLoop::IsNestedOnCurrentThread() ? "true" : "false"));
      }));

  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, OnceFromRepeating(outer.QuitWhenIdleClosure()),
      base::Milliseconds(150));
  outer.Run();
  Log("case3", "外层循环退出");
}

// ---------------------------------------------------------------------------
// 案例 4：周期任务 —— RepeatingTimer 每 40ms 触发一次，第 3 次后停止并退出。
// ---------------------------------------------------------------------------
void DemoTimer() {
  Log("case4", "启动 40ms 周期定时器，第 3 次触发后退出");

  base::RunLoop run_loop;
  base::RepeatingTimer timer;
  int ticks = 0;
  timer.Start(FROM_HERE, base::Milliseconds(40),
              base::BindRepeating(
                  [](base::RepeatingTimer* timer, int* ticks,
                     base::RepeatingClosure quit) {
                    ++(*ticks);
                    Log("case4", "第 " + std::to_string(*ticks) + " 次触发");
                    if (*ticks == 3) {
                      timer->Stop();
                      std::move(quit).Run();
                    }
                  },
                  &timer, &ticks, run_loop.QuitClosure()));

  run_loop.Run();
  Log("case4", "定时器已停止");
}

// ---------------------------------------------------------------------------
// 案例 5：RunUntilIdle() —— 不进入阻塞循环，只把当前就绪的任务执行完。
// ---------------------------------------------------------------------------
void DemoRunUntilIdle() {
  Log("case5", "投递 3 个任务，然后 RunUntilIdle() 立即排空");

  auto task_runner = base::SequencedTaskRunner::GetCurrentDefault();
  for (int i = 1; i <= 3; ++i) {
    task_runner->PostTask(FROM_HERE, base::BindOnce(&Log, "case5",
                                                    "任务 " + std::to_string(i)));
  }

  base::RunLoop run_loop;
  run_loop.RunUntilIdle();
  Log("case5", "队列已排空（RunUntilIdle 不阻塞）");
}

}  // namespace

int main() {
  // AtExitManager 必须在其他 base 对象之前构造、之后析构。
  base::AtExitManager at_exit_manager;

  // 为当前线程准备消息泵和默认任务队列；RunLoop / GetCurrentDefault() 都依赖它。
  base::SingleThreadTaskExecutor executor;

  Log("main", "SingleThreadTaskExecutor 就绪");
  DemoQuitClosure();
  DemoDelayedTasks();
  DemoNestedRunLoop();
  DemoTimer();
  DemoRunUntilIdle();
  Log("main", "全部案例完成");
  return 0;
}
