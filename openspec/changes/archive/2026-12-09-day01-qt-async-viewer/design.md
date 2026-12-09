# Design

## Context

见 `proposal.md` 的 Why 与环境约束（Windows 11 + VS 2022 MSVC 14.44 + CMake + Qt 6.8.3）。目标是用极简 5 组文件跑通 Qt 事件循环、线程归属、跨线程信号槽与 Model/View 分层，避免过度工程化。

## Goals / Non-Goals

**Goals:**
- 以纯 C++ 代码构建最小 Qt Widgets 界面，零 `.ui` 生成文件黑盒。
- 严格遵守 `QWidget` 线程封闭与 `QThread` + `Worker Object` 归属纪律。
- 在状态栏附带一个轻量 UI 事件循环抖动观测指标（如主线程 50 ms `QTimer` 实测最大/当前回调偏差），让高频刷新对比有量化数据支撑。

**Non-Goals:**
- 不封装通用线程池、任务调度框架或锁队列（直接使用 Qt 信号槽事件队列）。
- 不做跨会话持久化或无限内存增长优化（仅在需要时提示演示规模上限）。

## Decisions

### 1. 后台线程模型：`QThread` + `Worker`（`moveToThread`）
- **决策**：`MainWindow` 持有 `QThread` 成员对象（作为线程载体，运行默认 `exec()`），独立构造无 `parent` 的 `Worker` 并 `moveToThread(workerThread_)`；`Worker` 内用子线程拥有的 `QTimer`（以 `this` 为 parent，确保随 `Worker` 同线程归属）周期触发模拟任务。
- **替代方案**：继承 `QThread` 重写 `run()` 写 `while` 循环。未采用原因是容易误把槽函数写在 `QThread` 子类上导致主线程执行，且不便体验 Qt 事件驱动的跨线程信号路由。

### 2. 跨线程通信与自定义类型：`QueuedConnection` + 值传递 `TaskRecord`
- **决策**：定义轻量 POD/结构体 `TaskRecord`（`id`、`durationMs`、`status`、`workerThreadId`、`timestamp`），声明 `Q_DECLARE_METATYPE(TaskRecord)`，在 `main()` 中 `qRegisterMetaType<TaskRecord>()`。`MainWindow` ↔ `Worker` 之间信号槽自动走 `Qt::QueuedConnection` 值拷贝传递，全程免手写互斥锁。
- **对比**：类似 `mymuduo` 的 `EventLoop::queueInLoop` 值捕获投递任务。

### 3. 数据展示层：`QAbstractTableModel` + `QTableView`
- **决策**：自定义 `TaskTableModel` 在主线程持有 `std::vector<TaskRecord>`，实现 `rowCount`/`columnCount`/`data`/`headerData`，提供 `appendRecord(TaskRecord)` 与 `appendBatch(std::vector<TaskRecord>)`（单次 `beginInsertRows(QModelIndex(), first, last)` 批量通知视图）及 `clear()`（`beginResetModel`/`endResetModel`）。
- **替代方案**：`QTableWidget`。未采用原因是单元格与数据强耦合，高频插入场景下难以清晰观察 Model/View 批量更新优势。

### 4. 高频批量刷新对照机制
- **决策**：在 `MainWindow`（主线程）保留一个暂存 `std::vector<TaskRecord> pendingBatch_` 与一个 50 ms `QTimer`。即时模式下收到信号直接 `model_->appendRecord()`；批量模式下先推入 `pendingBatch_`，由 `QTimer` 定时一次性 `model_->appendBatch()` 提交并统计每秒 Model 更新次数与 UI 定时器抖动（max lag ms）。

### 5. 优雅退出顺序（对象生命周期边界）
- **决策**：在 `MainWindow::closeEvent()`（以及析构兜底）中：
  1. 用 `std::atomic<bool> stopFlag_` 立刻通知 `Worker` 退出当前单次模拟循环（避免阻塞等完长任务）；
  2. 用 `QMetaObject::invokeMethod(worker_, &Worker::stop, Qt::QueuedConnection)` 停掉子线程 `QTimer`；
  3. 调 `workerThread_->quit()`，再调 `workerThread_->wait()` 同步等待子线程事件循环彻底结束；
  4. 预先连接 `workerThread_->finished` → `worker_->deleteLater()`，在 `quit()` 前确保对象安全销毁。

## Risks / Trade-offs

- [高频 1 ms 模拟任务导致跨线程事件队列积压] → 模拟任务用轻量计算/短耗时，且批量模式仅减少视图重绘次数、不吞掉积压信号；实验中将实测记录该现象，作为 Qt 信号队列无界背压的观察点。
- [Windows 直接运行 exe 找不到 Qt6 DLL] → 通过 CMake 构建后附带运行命令（临时前置 `D:\App\Runtime\Qt\6.8.3\msvc2022_64\bin` 到 `PATH` 或调用 `windeployqt`），不污染系统全局 `PATH`。
