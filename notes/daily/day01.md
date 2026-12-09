# Day 1 学习与实验记录：Qt 客户端开发

- **日期**：2026-12-08（收尾整理于 2026-12-09）
- **探索方向**：Qt 桌面客户端与专业桌面软件
- **投入环境**：Windows 11 x64 + VS 2022 Community (MSVC 14.44) + CMake 4.2.0 + Qt 6.8.3 (`Qt6::Widgets`) + Qt Creator 21.0.0

---

## 1. 新认识的技术概念（含精简记忆钩子）

- **Qt Widgets / `QApplication` / `QMainWindow` / `QWidget`**：桌面展示层基座；`QApplication::exec()` 驱动主线程 GUI 事件循环，所有 `QWidget` 仅允许在主线程访问。
- **`QObject` 对象树**（包工头带徒弟）：子控件挂在父对象名下，父析构自动 `delete` 子对象；已被对象树托管的指针不再用 `std::unique_ptr` 管理。
- **MOC 元对象系统**（编译前的代写秘书）：CMake 开启 `CMAKE_AUTOMOC ON` 后，编译前由 `moc` 扫描 `Q_OBJECT` 头文件生成 `moc_*.cpp`，补齐信号槽分发所需的元信息。
- **信号与槽 & `DirectConnection` / `QueuedConnection`**（解耦对讲机）：默认 `AutoConnection` 在发射瞬间比较当前线程与接收者线程归属——同线程直调，跨线程值拷贝入队并唤醒接收者事件循环。
- **线程归属（Thread Affinity）& `QThread` + `Worker` 模式**：`QThread` 本体归属主线程（工棚管理牌），业务放无 `parent` 的 `Worker`（进棚干活的工人）再 `moveToThread()`；若带 `parent`，`moveToThread()` 会直接拒绝移动并静默留在主线程。
- **Model/View 架构（`QAbstractTableModel` + `QTableView`）**（仓库账本 + 展示橱窗）：Model 存数据并在增行前后发 `beginInsertRows()`/`endInsertRows()` 通知，View 只按屏幕可视区域按需拉取单元格绘制。

---

## 2. Demo 目标、结构与核心数据流

- **工程目录**：`day01-qt/`
- **文件组成**：
  - `CMakeLists.txt`：C++17、`CMAKE_AUTOMOC ON`、`Qt6::Widgets`、MSVC `/W4 /utf-8`、`windeployqt` 自动部署 DLL。
  - `TaskRecord.h`：跨线程值传递结构体（任务 ID、耗时、状态、工作线程 ID、时间戳）及 `Q_DECLARE_METATYPE`。
  - `Worker.h/.cpp`：无 `parent` 移入 `QThread`，子线程 `QTimer` 周期模拟任务，带 `std::atomic<bool>` 即时停机标记。
  - `TaskTableModel.h/.cpp`：继承 `QAbstractTableModel`，支持单条 `appendRecord()`、批量 `appendBatch()` 与 `clear()`。
  - `MainWindow.h/.cpp` + `main.cpp`：Start/Stop/Clear 控件、间隔调节、刷新模式切换（逐条 vs 50 ms 批量）、自动滚底、50 ms UI 心跳抖动观测及 `closeEvent()` 优雅停线程。
- **核心数据流**：
  ```text
  MainWindow (主线程 0xbd14)
    ├─ 点击 Start ──(QueuedConnection)──► Worker (子线程 0x3a2c, QTimer 驱动)
    │                                         │
    │  ◄────(QueuedConnection: TaskRecord)────┘
    ├─ Immediate 模式：直接 model_->appendRecord() + scrollToBottom()
    └─ Batch50ms 模式：暂存 pendingBatch_ ──(50ms QTimer)──► model_->appendBatch()
  ```

---

## 3. 已完成功能

- [x] 纯 C++ 代码搭建 Qt 6.8.3 + CMake + MSVC 2022 桌面程序（零警告编译）。
- [x] `QThread` + `Worker` 后台异步任务执行与动态间隔调节。
- [x] `QAbstractTableModel` + `QTableView` 增量表格展示与 Clear 清空。
- [x] 逐条即时刷新 vs 50 ms 定时批量刷新模式实时切换，附带状态栏实时吞吐、Model 更新频率与主线程心跳最大延迟观测。
- [x] 运行中直接关闭窗口时的线程安全退出与 `Worker` 销毁验证。

---

## 4. 实验环境、变量与实际结果

- **实测环境**：Qt Creator 21.0.0，`Desktop_Qt_6_8_3_MSVC2022_64bit_Debug` 构建配置。

### 实验 A：线程隔离、交互响应与优雅退出
- **结果**：
  - 主线程 ID：`0xbd14`；`Worker` 在主线程 `0xbd14` 构造，经 `moveToThread()` 后，`start()`、`stop()` 以及关窗后的 `~Worker()` 均稳定执行在子线程 `0x3a2c`。
  - 任务运行期间拖动窗口、启停切换正常；运行中直接关闭窗口输出 `[Worker] destroyed (~Worker) on thread = 0x3a2c`、`[MainWindow] workerThread exited cleanly`、`rc = 0`，无崩溃及悬挂线程警告。

### 实验 B：逐条即时刷新 vs 50 ms 批量刷新对比

| 任务间隔 | 刷新模式 | 实测产率 (`records/s`) | Model 更新 (`modelUpdates/s`) | UI 心跳最大延迟 (`uiMaxLag`) | 现象结论 |
|---|---|---:|---:|---:|---|
| `20 ms` | `Immediate` | 35–43 | 35–43 | 28 → 83 ms | 已有轻微爬升趋势 |
| `20 ms` | `Batch50ms` | 35–40 | 18–20 | 19–46 ms | 平稳无爬升 |
| `15 ms` | `Batch50ms` | 64–69 | 17–21 | 23–46 ms | 总行数破 1000 仍平稳 |
| `10 ms` | `Immediate` | 61–96（Stop 后飙至 **123**） | 61–123 | `55 → 168 → 307 → 537 → 643 → 832 → 1033 →` **`1363 ms`** | **主线程过饱和、队列堆积导致延迟雪崩** |
| `10 ms` | `Batch50ms` | 92–105 | **14–21**（约降 5×） | **20–52 ms** | 总行数至 `1261` 仍保持零积压 |

- **实验原因分析**：
  1. `Debug` 构建关闭优化且开启调试校验，10 ms（100 Hz）下 `Immediate` 每次触发 `beginInsertRows + scrollToBottom + statusBar 重绘` 使到达率超过主线程服务率，进入过饱和。
  2. Qt `QueuedConnection` 底层是**无界事件队列、无背压**——Stop 之后主线程反而吐出 `123 条/s` 证实队列中已大量积压事件，并将 50 ms 心跳定时器饿死达 1.36 秒。
  3. `Batch50ms` 把每条固定 UI 通知开销合并为每秒 ~18 次，显著抬高主线程消费上限，消除了队列堆积。*(注：切换 Release 会抬高绝对饱和频率，但过饱和雪崩与攒批收益的机制规律不变。)*

---

## 5. 遇到的问题与解决方法

1. **Windows 控制台日志重定向不可见**：管道执行时 Qt `qInfo()` 默认输出到 `OutputDebugString` → 自动化测试时设 `QT_FORCE_STDERR_LOGGING=1`，Qt Creator 内直接可见。
2. **MSVC 中文字符串与 DLL 部署**：通过 `/utf-8` 消除源码编码乱码，通过 `POST_BUILD` 调用 `windeployqt --no-compiler-runtime` 自动部署运行期 DLL 且消除了 `VCINSTALLDIR` 警告。
3. **`closeEvent` 中 `quit()` 与排队的 `stop()` 竞态**：`QThread::quit()` 可能在排队的 `stop()` 执行前直接退出事件循环 → 通过 `std::atomic<bool>` 立即打断任务循环 + `finished -> deleteLater()` 在子线程销毁 `Worker`（连带销毁其子 `QTimer`）兜底，保证关闭安全。

---

## 6. 与已有知识体系的关联

- **对应 `mymuduo`**：Qt `QApplication::exec()` ↔ `EventLoop::loop()`；`QueuedConnection` ↔ `pendingFunctors_ + wakeupFd`；`QWidget` 主线程封闭 ↔ `Channel` 仅在所属 loop 修改；`QPointer` ↔ `weak_ptr`；`deleteLater()` ↔ 避免事件处理栈中直接析构对象。
- **对应《服务器并发模型与选型》**：实验 B 亲眼复现了“无界队列过饱和导致延迟线性发散”以及“批处理摊薄固定开销、换取吞吐与稳定延迟”的排队论规律。

---

## 7. 尚未理解的问题

- 对象树、MOC 生成代码细节、信号槽底层连接表与 Model/View 完整契约仍处于初识阶段（尚未脱手独立手写）。
- 尚未亲手体验 Qt Designer 拖拽 `.ui` 控件、调布局大小及右键绑定槽函数的可视化界面开发流程。

---

## 8. 真实兴趣与学习难度感受（如实记录）

- **重要认知警示**：以往手搓 `Netlib` / `Tiny_KV` 习惯把所有细节全部弄懂才安心，今天切身感受到面对工业级大型框架（大量自有机制 + 海量定制类与 API）不可能全部弄懂再动手，必须转为“吃透核心不变量 + API 按需查文档”。
- **学习门槛感受**：Qt 定制类和 API 数量庞大，F1 离线文档为全英文且信息密度高，初上手检索略显麻烦、有点无从下手。
- **兴趣度暂态评估**：今天采用纯 C++ 代码构建 UI，尚未体验手动拖拽控件与调整界面布局的流程，因此对桌面 UI 交互开发本身的趣味度暂未形成定论（对底层跨线程事件循环与高频队列过饱和分析有明确熟悉感，但对庞大 GUI API 体系本身无明显兴奋感）。

---

## 9. 后续若深耕该方向需补充的知识

- Qt Designer (`.ui` / `uic`) 与 QML / Qt Quick 声明式界面。
- 复杂 Model/View（代理 `QStyledItemDelegate`、代理过滤排序 `QSortFilterProxyModel`）及有界环形缓冲 / 丢帧背压设计。
- 图形渲染管线：`QPainter`、`QGraphicsView`、OpenGL / Vulkan 集成（专业工业软件核心壁垒）。
- 大型客户端工程分层、崩溃转储分析（Dump / PDB）与性能剖析（VS Profiler / Tracy）。
