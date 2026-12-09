#pragma once

#include "TaskRecord.h"

#include <QObject>
#include <atomic>
#include <cstdint>

class QTimer;

// 后台任务执行器：
// - 构造时不指定 parent，以便通过 moveToThread() 移入独立 QThread；
// - 所有槽函数都在归属的工作线程事件循环中串行执行；
// - 通过信号值拷贝 TaskRecord 回传给主线程，不直接触碰任何 QWidget。
class Worker : public QObject {
    Q_OBJECT

public:
    explicit Worker(QObject *parent = nullptr);
    ~Worker() override;

    // 线程安全：允许主线程在停机时立刻置位，打断正在进行的模拟耗时循环
    void requestImmediateStop();

public slots:
    void start(int intervalMs);
    void stop();
    void setIntervalMs(int intervalMs);

signals:
    void taskCompleted(TaskRecord record);
    void runningStateChanged(bool running);

private slots:
    void onTick();

private:
    void ensureTimer();

    QTimer *timer_ = nullptr;
    int intervalMs_ = 100;
    bool running_ = false;
    std::uint64_t nextTaskId_ = 1;
    std::atomic<bool> stopRequested_{false};
};
