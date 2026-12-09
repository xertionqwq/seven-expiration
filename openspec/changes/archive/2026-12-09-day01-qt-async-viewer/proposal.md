# Proposal

## Why

Day 1 需要在 150 分钟实践预算内验证 Qt 桌面客户端的核心并发与界面解耦模式（事件循环、`QThread` + `Worker`、跨线程信号槽、`QAbstractTableModel` + `QTableView`），判断其与已有 Linux C++ 事件驱动认知的迁移程度及个人兴趣。

## What Changes

- 新增独立 CMake + Qt 6.8.3 (MSVC 2022) 最小桌面程序 `day01-qt/`。
- 实现后台工作线程 `Worker` 周期执行模拟任务，通过跨线程信号槽把任务记录（编号、耗时、状态、工作线程 ID、时间戳）投递到主线程。
- 实现自定义 `TaskTableModel` 驱动 `QTableView` 增量展示，提供 Start、Stop、Clear 按钮、状态统计及优雅退出的线程回收逻辑。
- 提供可切换的刷新模式（逐条刷新 vs `QTimer` 批量刷新）与任务频率调节，用于对比实验。

## Capabilities

### New Capabilities

- `qt-async-task-viewer`: Qt 异步任务执行、跨线程信号槽传递、Model/View 表格展示与线程生命周期管理。

### Modified Capabilities

## Non-Goals (Out of Scope)

- 不接入 QML、数据库持久化、图表库、网络通信或旧项目 `Netlib`/`Tiny_KV`。
- 不做界面美化、皮肤样式表、多窗口切换或复杂状态机封装。

## Impact

- 新增 `day01-qt/` 工程文件与 `notes/daily/day01.md` 实验记录。
- 依赖已验证的 Windows 11 + VS 2022 MSVC 14.44 + CMake + Qt 6.8.3 (`Qt6::Widgets`)。
