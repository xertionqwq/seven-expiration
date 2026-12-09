# Tasks

## 1. 工程骨架与最小窗口启动

- [x] 1.1 创建 `day01-qt/` 目录与 `CMakeLists.txt`（配置 C++17、`CMAKE_AUTOMOC ON`、`Qt6::Widgets`）及最小 `main.cpp`，验证 `CMake + VS 2022 MSVC + Qt 6.8.3` 编译通过且可弹出空主窗口
- [x] 1.2 定义 `TaskRecord.h`（含任务 ID、耗时、状态、工作线程 ID、时间戳及 `Q_DECLARE_METATYPE`）并在 `main.cpp` 完成元类型注册，验证编译无警告

## 2. 后台线程 Worker 与 Model/View 最小闭环

- [x] 2.1 实现 `Worker.h/.cpp`（无 parent、支持 `moveToThread()`、内部 `QTimer` 周期执行模拟任务、支持动态调整间隔与原子停止标记），验证跨线程发射信号时记录中的 `workerThreadId` 不同于主线程 ID
- [x] 2.2 实现 `TaskTableModel.h/.cpp`（继承 `QAbstractTableModel`，支持 `appendRecord`、`appendBatch`、`clear` 与标准表头），验证表格正确显示 5 列字段且清空后行数归零
- [x] 2.3 实现 `MainWindow.h/.cpp`（Start / Stop / Clear 按钮、任务间隔调节、刷新模式切换、`QTableView`、状态计数与 50 ms UI 心跳抖动观测、以及 `closeEvent` 线程优雅回收），验证运行中拖动/滚动流畅且关窗退出无报错或崩溃

## 3. 对比实验与当日复盘记录

- [x] 3.1 执行实验 A（验证线程 ID 隔离、UI 交互流畅性与运行中直接关闭窗口的线程安全退出）并在控制台/界面记录实测输出
- [x] 3.2 执行实验 B（将间隔调至高频如 1–2 ms，对比“逐条即时刷新”与“50 ms `QTimer` 批量刷新”下的每秒 Model 更新次数、UI 心跳最大延迟与滚动体感）并记录实测数据
- [x] 3.3 撰写 `notes/daily/day01.md`（覆盖概念、架构数据流、实测结果、问题排查、与 `mymuduo` 的关联与真实方向体感），更新 `PROGRESS.md` 并提交 Git

## Workflow follow-up

- Day 1 验收通过后，可按需运行 `openspec archive` 归档变更并同步主 spec。
