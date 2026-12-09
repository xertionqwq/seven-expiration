#pragma once

#include <QMetaType>
#include <QString>
#include <cstdint>

// 跨线程值传递的任务结果记录：
// 1. 纯值语义、无共享可变指针，避免跨线程数据竞争与加锁；
// 2. QueuedConnection 投递时会拷贝一份存入目标线程的事件队列。
struct TaskRecord {
    std::uint64_t id = 0;          // 任务自增编号
    int durationMs = 0;            // 模拟任务实际耗时（ms）
    QString status;                // 任务状态（如 OK / Cancelled）
    QString workerThreadId;        // 执行该任务的工作线程 ID（十六进制字符串）
    QString timestamp;             // 完成时间（HH:mm:ss.zzz）
};

// 向 Qt 元对象系统声明该类型，使其可被 QueuedConnection 事件队列拷贝托管
Q_DECLARE_METATYPE(TaskRecord)
