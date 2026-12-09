#include "Worker.h"

#include <QDateTime>
#include <QDebug>
#include <QElapsedTimer>
#include <QThread>
#include <QTimer>
#include <cstdint>

namespace {

QString formatThreadId(Qt::HANDLE tid) {
    return QStringLiteral("0x%1").arg(reinterpret_cast<std::uintptr_t>(tid), 0, 16);
}

}  // namespace

Worker::Worker(QObject *parent) : QObject(parent) {
    qInfo().noquote() << "[Worker] constructed on thread =" << formatThreadId(QThread::currentThreadId());
}

Worker::~Worker() {
    qInfo().noquote() << "[Worker] destroyed (~Worker) on thread =" << formatThreadId(QThread::currentThreadId());
}

void Worker::requestImmediateStop() {
    stopRequested_.store(true, std::memory_order_release);
}

void Worker::ensureTimer() {
    if (!timer_) {
        // 在工作线程内以 this 为 parent 创建 QTimer，确保其线程归属与 Worker 完全一致
        timer_ = new QTimer(this);
        timer_->setTimerType(Qt::PreciseTimer);
        connect(timer_, &QTimer::timeout, this, &Worker::onTick);
    }
}

void Worker::start(int intervalMs) {
    ensureTimer();
    intervalMs_ = (intervalMs < 1) ? 1 : intervalMs;
    stopRequested_.store(false, std::memory_order_release);

    if (!running_) {
        running_ = true;
        qInfo().noquote() << "[Worker] start() on thread =" << formatThreadId(QThread::currentThreadId())
                          << ", intervalMs =" << intervalMs_;
        emit runningStateChanged(true);
    }
    timer_->start(intervalMs_);
}

void Worker::stop() {
    stopRequested_.store(true, std::memory_order_release);
    if (timer_ && timer_->isActive()) {
        timer_->stop();
    }
    if (running_) {
        running_ = false;
        qInfo().noquote() << "[Worker] stop() on thread =" << formatThreadId(QThread::currentThreadId());
        emit runningStateChanged(false);
    }
}

void Worker::setIntervalMs(int intervalMs) {
    intervalMs_ = (intervalMs < 1) ? 1 : intervalMs;
    if (timer_ && running_) {
        timer_->setInterval(intervalMs_);
    }
}

void Worker::onTick() {
    if (stopRequested_.load(std::memory_order_acquire) || !running_) {
        return;
    }

    QElapsedTimer elapsed;
    elapsed.start();

    bool cancelled = false;
    // 常规间隔（>= 20ms）下模拟 10~20ms 后台耗时计算/等待，验证主线程不被阻塞；
    // 高频间隔（< 20ms）下跳过 sleep，用极轻计算快速产出数据，便于对比逐条刷新 vs 批量刷新。
    if (intervalMs_ >= 20) {
        const int simulatedSteps = 8 + static_cast<int>(nextTaskId_ % 10);  // 8~17 ms
        for (int i = 0; i < simulatedSteps; ++i) {
            if (stopRequested_.load(std::memory_order_acquire)) {
                cancelled = true;
                break;
            }
            QThread::msleep(1);
        }
    } else {
        volatile std::uint64_t acc = nextTaskId_;
        for (int i = 0; i < 200; ++i) {
            acc = acc * 1103515245ULL + 12345ULL;
        }
        (void)acc;
    }

    TaskRecord record;
    record.id = nextTaskId_++;
    record.durationMs = static_cast<int>(elapsed.elapsed());
    record.status = cancelled ? QStringLiteral("Cancelled") : QStringLiteral("OK");
    record.workerThreadId = formatThreadId(QThread::currentThreadId());
    record.timestamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));

    emit taskCompleted(record);
}
