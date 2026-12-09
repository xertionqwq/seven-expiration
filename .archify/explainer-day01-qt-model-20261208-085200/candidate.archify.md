# Qt 异步任务与界面解耦：核心机制图解 {#day01-qt-model}

Qt 桌面程序的并发核心，是用**主线程 GUI 事件循环与子线程 `Worker` 事件循环做消息传递**，不依赖手写共享内存加锁。

- `QWidget` 控件非线程安全，只能在主线程修改，后台计算必须移出主线程。
- 跨线程信号槽自动走 `QueuedConnection`，把参数投递到接收方事件队列，类似 `mymuduo` 的 `queueInLoop`。
- `QAbstractTableModel` 将数据存储与表格绘制解耦，只重绘可视区域，便于对比逐条刷新与批量刷新。

@answer scope="Day 1 Qt 6.8.3 · Windows MSVC · 最小异步任务 Demo"
@meta locale=zh-CN

## 跨线程任务与界面更新如何流转？ {#qt-flow}

@sequence id=qt-msg-flow title="Qt 主线程与 Worker 子线程消息流"
| role frontend | 主线程（GUI） |
| role messagebus | Qt 事件循环队列 |
| role backend | 子线程（Worker） |
| role database | 数据模型（主线程） |
| actor ui | MainWindow | frontend |
| actor queue | QueuedConnection 队列 | messagebus |
| actor worker | Worker 对象 | backend |
| actor model | TaskTableModel | database |
| phase | 1. 启动后台任务 |
| ui | queue | 发射 startRequested 信号 |
| queue | worker | 子线程取出并调用 start() |
| phase | 2. 周期执行与回传 |
| worker | queue | 发射 taskCompleted(TaskRecord) | emphasis |
| queue | ui | 主线程事件循环分发记录 |
| ui | model | appendRecord() 触发局部重绘 | return |
| phase | 3. 停止与优雅退出 |
| ui | queue | 发 stopRequested 并调 quit() 与 wait() |
| queue | worker | 停 QTimer 并退出子线程循环 | return |

@steps id=qt-flow-steps
| step-ui | MainWindow | 留在主线程，负责按钮事件、状态计数和窗口关闭时的线程回收，绝不阻塞。 | qt-msg-flow | ui |
| step-queue | QueuedConnection 队列 | 发射端与接收端不在同一线程时自动生效，拷贝参数入队并唤醒目标事件循环。 | qt-msg-flow | queue |
| step-worker | Worker 对象 | 经 `moveToThread()` 移入子线程，用 `QTimer` 周期执行模拟任务并上报线程 ID 与耗时。 | qt-msg-flow | worker |
| step-model | TaskTableModel | 主线程持有记录数组，用 `beginInsertRows()` 和 `endInsertRows()` 通知 `QTableView` 增量绘制。 | qt-msg-flow | model |

## Qt 机制与 mymuduo 已有经验如何对应？ {#muduo-map}

两者都遵守单线程事件循环与消息传递纪律，差别在于 Qt 把跨线程入队和对象树生命周期封装进了元对象系统。

| 核心机制 | Qt 6 | mymuduo / C++ 对应 |
| --- | --- | --- |
| 事件循环 | `QApplication::exec()` 与子线程 `exec()` | `EventLoop::loop()` 分派事件 |
| 线程载体 | `QThread`（本体归属主线程） | `EventLoopThread` 包装子线程 |
| 跨线程投递 | `QueuedConnection` 入队唤醒 {good:免手写锁} | `pendingFunctors_` 加 `wakeupFd` |
| 线程封闭 | `QWidget` 仅主线程访问 {caution:越界易崩} | `Channel` 仅在所属 loop 改状态 |
| 弱观察引用 | `QPointer` 在对象销毁后置空 | `std::weak_ptr` 配合 `Channel::tie_` |
| 延迟析构 | `deleteLater()` 延后到循环安全点 | 避开事件回调栈中直接析构对象 |

## 对象树、线程归属与退出容易踩哪些坑？ {#pitfalls}

这三处错误在初写 Qt 多线程程序时最常见，Day 1 代码会刻意避开并设计验证点。

| 常见误区 | 实际后果 | 正确做法 |
| --- | --- | --- |
| 继承 `QThread` 并直接写槽函数 | 槽仍在主线程运行，卡死界面 {bad:阻塞 UI} | 独立写 `Worker`，调 `moveToThread()` {good:推荐} |
| `Worker` 构造时指定 `parent` | `moveToThread()` 失败，对象留在主线程 {bad:归属错位} | 不设 `parent`，连 `finished` 到 `deleteLater()` |
| 关窗时不等待子线程结束 | 析构 `QThread` 触发致命终止 {bad:直接崩溃} | `closeEvent()` 先停任务，再 `quit()` 与 `wait()` |

@callout level=warning title="扩展对比实验预告：逐条刷新 vs 批量刷新"
| 高频产生任务时，每条记录立刻触发 `beginInsertRows()` 会让主线程高频重绘，拖慢界面响应。 |
| 最小闭环跑通后，可切到高频模式，对比即时提交与 `QTimer` 定时批量提交的界面流畅度差异。 |

## Day 1 动手前的对齐清单 {#day1-checklist}

确认以下四点后，我们再按 OpenSpec 任务清单分步编写代码并跑实验。

- [ ] 区分 `QThread` 句柄归属（主线程）与 `Worker` 槽执行归属（子线程）。
- [ ] 明确跨线程传递 `TaskRecord` 需要值拷贝，`Q_DECLARE_METATYPE` 保证队列封装正确。
- [ ] 确认关窗顺序：停 `Worker` 定时器 → 调 `thread->quit()` → 调 `thread->wait()` → `deleteLater()` 回收。
- [ ] 审阅 `openspec/changes/day01-qt-async-viewer/` 方案，确认范围精简且无多余抽象。
