# Day 1 Qt 核心技术概念全景图解 {#day01-qt-concepts}

理解 Qt 桌面开发，先抓住四条主线：**MOC 构建期生成**、对象树、跨线程事件循环与 `Model/View` 按需渲染。

- `QWidget` 控件树和 `QApplication::exec()` 共同构成主线程 GUI 骨架，所有界面修改限定在主线程内。
- CMake 开启 `AUTOMOC` 后，构建期 `moc` 解析 `Q_OBJECT` 宏，补齐标准 C++ 缺失的信号槽路由表。
- `AutoConnection` 按接收者的线程归属自动切换同步直调或异步入队，省去手写锁队列。
- `QTableView` 只向 `QAbstractTableModel` 拉取可视区单元格，避免全表重绘拖慢主线程。

@answer scope="Day 1 概念预习 · 覆盖 12 项 Qt 6 Widgets 核心技术"
@meta locale=zh-CN

## Qt 程序如何从 CMake 源码变成运行中的窗口？ {#build-and-tree}

Qt 不是纯头文件库。它用构建期代码生成器 `moc` 扩展 C++，运行时再靠 `QApplication` 事件循环驱动整棵控件树。

@workflow id=qt-build-run title="构建期 MOC 与运行时事件循环"
| lane build | 构建期（CMake + MOC） |
| lane runtime | 运行期（主线程 GUI） |
| cmake | CMake 开启 AUTOMOC | external | build |
| moc | moc 扫描 Q_OBJECT 生成代码 | backend | build |
| msvc | MSVC 编译并链接 Qt6::Widgets | backend | build |
| app | QApplication::exec() 事件循环 | frontend | runtime |
| win | QMainWindow 与子控件对象树 | frontend | runtime |
| cmake > moc | 头文件含宏 |
| moc > msvc | 产出 moc_*.cpp |
| msvc > app | 启动进程 | emphasis |
| app > win | 分派鼠标重绘与定时事件 |

@steps id=build-run-steps
| st-cmake | CMake 开启 AUTOMOC | `CMakeLists.txt` 设 `CMAKE_AUTOMOC ON` 并 `find_package(Qt6 REQUIRED COMPONENTS Widgets)`，无需手写 moc 命令。 | qt-build-run | cmake |
| st-moc | moc 扫描 Q_OBJECT 生成代码 | 标准 C++ 没有运行时反射，`moc` 在编译前生成信号发射函数、槽索引表与元对象信息。 | qt-build-run | moc |
| st-msvc | MSVC 编译并链接 Qt6::Widgets | 普通源码与生成的 `moc_*.cpp` 一起编译，最终链接 `Qt6::Core`、`Qt6::Gui`、`Qt6::Widgets`。 | qt-build-run | msvc |
| st-app | QApplication::exec() 事件循环 | 阻塞等待系统输入、定时器与跨线程投递事件，角色等同 `mymuduo` 的 `EventLoop::loop()`。 | qt-build-run | app |
| st-win | QMainWindow 与子控件对象树 | `QMainWindow` 提供菜单栏、中心区与状态栏；父 `QObject` 析构时自动释放所有子对象。 | qt-build-run | win |

## 发射信号时，Qt 如何决定槽函数在哪个线程执行？ {#signal-routing}

每个 `QObject` 都有唯一归属线程（Thread Affinity），默认是创建它的线程。发射信号时，默认 `Qt::AutoConnection` 按归属线程自动分流。

@workflow id=signal-dispatch title="AutoConnection 跨线程路由判定"
| role frontend | 发射端 |
| role backend | 同线程同步路径 |
| role messagebus | 跨线程队列路径 |
| emit | 发送者发射信号 | frontend |
| same | 接收者与发送者同线程? | frontend |
| direct | DirectConnection 同步调用 | backend |
| queued | QueuedConnection 复制参数入队 | messagebus |
| wake | 唤醒接收者 EventLoop 执行槽 | messagebus |
| emit > same | |
| same > direct | 是 |
| same > queued | 否 | emphasis |
| queued > wake | 跨线程安全 | emphasis |

@steps id=signal-steps
| st-emit | 发送者发射信号 | 调用 `emit taskCompleted(rec)` 本质是调用 `moc` 生成的信号函数，向连接列表广播。 | signal-dispatch | emit |
| st-same | 接收者与发送者同线程? | Qt 比较当前执行线程与接收者 `receiver->thread()`，而非看发送者属于哪条线程。 | signal-dispatch | same |
| st-direct | DirectConnection 同步调用 | 同线程下退化为普通函数直调，零拷贝、零排队，立刻在当前调用栈跑完槽函数。 | signal-dispatch | direct |
| st-queued | QueuedConnection 复制参数入队 | 跨线程时深拷贝实参并封装成 `QMetaCallEvent`，推入接收者所属线程的事件队列。 | signal-dispatch | queued |
| st-wake | 唤醒接收者 EventLoop 执行槽 | 接收者事件循环醒来后取出事件并执行槽，因此接收者必须运行在自己的 `exec()` 中。 | signal-dispatch | wake |

## QThread 与 Worker Object 为何必须分离？ {#thread-affinity}

`QThread` 对象本身只是“线程句柄”，由主线程创建，所以归属主线程。真正跑在子线程里的，是 `QThread::run()` 默认开启的事件循环。

| 对比维度 | 继承 QThread 重写 run() | QThread 搭配 Worker Object |
| --- | --- | --- |
| `QThread` 子类上的槽 | 在主线程执行 {bad:易阻塞界面} | 不在 `QThread` 写业务槽 |
| 业务对象线程归属 | 归属易混淆 | `worker->moveToThread(th)` 归属子线程 {good:边界清晰} |
| 跨线程通信方式 | 常需手写锁和条件变量 | 直接连信号槽，自动走 `QueuedConnection` {good:免锁队列} |
| 构造父对象要求 | 无特殊限制 | `Worker` 不能设 `parent`，否则移动失败 {caution:注意} |

## Model/View 如何避免高频更新卡死表格？ {#model-view}

`QTableWidget` 把每格数据打包成独立 UI 对象，上万行时内存与刷新开销剧增。`QAbstractTableModel` 配合 `QTableView` 将“存数据”与“画界面”拆开。

@sequence id=mv-flow title="Model 增量通知与 View 按需拉取"
| role frontend | 视图（QTableView） |
| role database | 模型（TaskTableModel） |
| actor view | QTableView | frontend |
| actor model | TaskTableModel | database |
| phase | 1. 批量或逐条追加数据 |
| model | view | beginInsertRows() 声明新增行范围 |
| model | view | endInsertRows() 通知布局刷新 | emphasis |
| phase | 2. 视图只拉取当前屏幕可见行 |
| view | model | rowCount() 与 columnCount() |
| model | view | 返回总行数与 5 列 | return |
| view | model | data(index, DisplayRole) 拉取可见格文本 |
| model | view | 返回对应字段字符串 | return |

@steps id=mv-steps
| st-view | QTableView | 只管滚动条、选中态与可视区绘制，不保存业务数据，也不关心后台线程存在。 | mv-flow | view |
| st-model | TaskTableModel | 仅持有 `std::vector<TaskRecord>`，通过 `beginInsertRows()` 与 `endInsertRows()` 通知增量变化。 | mv-flow | model |

## 最小 CMake 工程需要配哪些关键项？ {#cmake-basics}

相比普通 C++ CMake 工程，Qt 6 工程只多出四处核心配置，其余编译与链接流程完全一致。

```cmake title="Day 1 最小 Qt 6 CMake 核心配置"
cmake_minimum_required(VERSION 3.21)
project(day01_qt LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)                      # 自动对含 Q_OBJECT 的类跑 moc

find_package(Qt6 REQUIRED COMPONENTS Widgets)
add_executable(day01_qt main.cpp ...)
target_link_libraries(day01_qt PRIVATE Qt6::Widgets)
```

- 配置时传 `-DCMAKE_PREFIX_PATH="D:/App/Runtime/Qt/6.8.3/msvc2022_64"`，CMake 即可定位 `Qt6Config.cmake`。
- 运行 exe 前需确保 Qt DLL 在 `PATH` 中，或用 `windeployqt` 拷贝依赖，否则启动会报缺少 `Qt6Widgets.dll`。
