#include "MainWindow.h"
#include "TaskTableModel.h"
#include "Worker.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDebug>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMetaObject>
#include <QPushButton>
#include <QSpinBox>
#include <QStatusBar>
#include <QTableView>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <cstdint>
#include <utility>

namespace {

constexpr int kBatchFlushIntervalMs = 50;
constexpr int kUiHeartbeatIntervalMs = 50;

QString formatThreadId(Qt::HANDLE tid) {
    return QStringLiteral("0x%1").arg(reinterpret_cast<std::uintptr_t>(tid), 0, 16);
}

}  // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), mainThreadId_(formatThreadId(QThread::currentThreadId())) {
    setupUi();
    setupWorkerThread();
    updateStatusSummary();
}

MainWindow::~MainWindow() {
    shutdownWorker();
}

void MainWindow::configureForExperiment(int intervalMs, bool batchMode, bool autoStart) {
    intervalSpin_->setValue(std::clamp(intervalMs, 1, 1000));
    refreshModeCombo_->setCurrentIndex(batchMode ? 1 : 0);
    if (autoStart) {
        onStartClicked();
    }
}

void MainWindow::setupUi() {
    setWindowTitle(QStringLiteral("Day 1 - Qt 异步任务与日志展示工具"));
    resize(860, 520);

    auto *central = new QWidget(this);
    auto *rootLayout = new QVBoxLayout(central);

    // 顶部控制栏
    auto *ctrlLayout = new QHBoxLayout();
    startBtn_ = new QPushButton(QStringLiteral("Start"), central);
    stopBtn_ = new QPushButton(QStringLiteral("Stop"), central);
    clearBtn_ = new QPushButton(QStringLiteral("Clear"), central);
    stopBtn_->setEnabled(false);

    auto *intervalLabel = new QLabel(QStringLiteral("间隔 (ms):"), central);
    intervalSpin_ = new QSpinBox(central);
    intervalSpin_->setRange(1, 1000);
    intervalSpin_->setValue(100);
    intervalSpin_->setToolTip(QStringLiteral(">=20ms 模拟耗时任务；<20ms 进入高频轻量压测模式"));

    auto *modeLabel = new QLabel(QStringLiteral("刷新模式:"), central);
    refreshModeCombo_ = new QComboBox(central);
    refreshModeCombo_->addItem(QStringLiteral("逐条即时刷新"));
    refreshModeCombo_->addItem(QStringLiteral("50ms 批量刷新"));

    autoScrollCheck_ = new QCheckBox(QStringLiteral("自动滚底"), central);
    autoScrollCheck_->setChecked(true);

    ctrlLayout->addWidget(startBtn_);
    ctrlLayout->addWidget(stopBtn_);
    ctrlLayout->addWidget(clearBtn_);
    ctrlLayout->addSpacing(12);
    ctrlLayout->addWidget(intervalLabel);
    ctrlLayout->addWidget(intervalSpin_);
    ctrlLayout->addSpacing(12);
    ctrlLayout->addWidget(modeLabel);
    ctrlLayout->addWidget(refreshModeCombo_);
    ctrlLayout->addSpacing(12);
    ctrlLayout->addWidget(autoScrollCheck_);
    ctrlLayout->addStretch();
    rootLayout->addLayout(ctrlLayout);

    // 中央 Model/View 表格
    model_ = new TaskTableModel(this);
    tableView_ = new QTableView(central);
    tableView_->setModel(model_);
    tableView_->setAlternatingRowColors(true);
    tableView_->setSelectionBehavior(QAbstractItemView::SelectRows);
    tableView_->setSelectionMode(QAbstractItemView::SingleSelection);
    tableView_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tableView_->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    tableView_->verticalHeader()->setDefaultSectionSize(24);
    tableView_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    tableView_->horizontalHeader()->setStretchLastSection(true);
    tableView_->setColumnWidth(TaskTableModel::ColId, 100);
    tableView_->setColumnWidth(TaskTableModel::ColDuration, 100);
    tableView_->setColumnWidth(TaskTableModel::ColStatus, 100);
    tableView_->setColumnWidth(TaskTableModel::ColThreadId, 150);
    rootLayout->addWidget(tableView_);

    setCentralWidget(central);

    // 底部状态栏（运行态 + 线程 ID + 实时指标）
    statusLabel_ = new QLabel(this);
    metricsLabel_ = new QLabel(this);
    statusBar()->addWidget(statusLabel_, 1);
    statusBar()->addPermanentWidget(metricsLabel_);

    // 控件信号连接到主线程槽
    connect(startBtn_, &QPushButton::clicked, this, &MainWindow::onStartClicked);
    connect(stopBtn_, &QPushButton::clicked, this, &MainWindow::onStopClicked);
    connect(clearBtn_, &QPushButton::clicked, this, &MainWindow::onClearClicked);
    connect(intervalSpin_, &QSpinBox::valueChanged, this, &MainWindow::onIntervalChanged);
    connect(refreshModeCombo_, &QComboBox::currentIndexChanged, this, &MainWindow::onRefreshModeChanged);

    // 批量刷新定时器（仅批量模式生效）
    batchFlushTimer_ = new QTimer(this);
    batchFlushTimer_->setTimerType(Qt::PreciseTimer);
    batchFlushTimer_->setInterval(kBatchFlushIntervalMs);
    connect(batchFlushTimer_, &QTimer::timeout, this, &MainWindow::onBatchFlushTimeout);

    // 主线程 50ms 心跳定时器：量化观测 UI 事件循环是否被高频重绘拖慢
    uiHeartbeatTimer_ = new QTimer(this);
    uiHeartbeatTimer_->setTimerType(Qt::PreciseTimer);
    uiHeartbeatTimer_->setInterval(kUiHeartbeatIntervalMs);
    connect(uiHeartbeatTimer_, &QTimer::timeout, this, &MainWindow::onUiHeartbeatTick);
    heartbeatClock_.start();
    uiHeartbeatTimer_->start();

    // 每秒汇总一次吞吐、Model 更新次数与 UI 抖动峰值
    metricsTimer_ = new QTimer(this);
    metricsTimer_->setInterval(1000);
    connect(metricsTimer_, &QTimer::timeout, this, &MainWindow::onMetricsTick);
    metricsTimer_->start();
}

void MainWindow::setupWorkerThread() {
    // QThread 本体归属主线程，作为子线程事件循环载体；
    // Worker 构造时不设 parent，经 moveToThread() 将其线程归属迁入子线程。
    workerThread_ = new QThread(this);
    worker_ = new Worker();
    worker_->moveToThread(workerThread_);

    // 子线程结束时自动通过 deleteLater() 在子线程内安全销毁 Worker
    connect(workerThread_, &QThread::finished, worker_, &QObject::deleteLater);

    // 跨线程连接：Qt::AutoConnection 会在运行时自动判定为 Qt::QueuedConnection
    connect(this, &MainWindow::startWorkerRequested, worker_, &Worker::start);
    connect(this, &MainWindow::stopWorkerRequested, worker_, &Worker::stop);
    connect(this, &MainWindow::intervalChangeRequested, worker_, &Worker::setIntervalMs);
    connect(worker_, &Worker::taskCompleted, this, &MainWindow::onTaskCompleted);
    connect(worker_, &Worker::runningStateChanged, this, &MainWindow::onWorkerStateChanged);

    workerThread_->start();
    qInfo().noquote() << "[MainWindow] workerThread started from mainThread =" << mainThreadId_;
}

void MainWindow::onStartClicked() {
    if (shuttingDown_) {
        return;
    }
    startBtn_->setEnabled(false);
    stopBtn_->setEnabled(true);
    if (batchMode_ && !batchFlushTimer_->isActive()) {
        batchFlushTimer_->start();
    }
    emit startWorkerRequested(intervalSpin_->value());
}

void MainWindow::onStopClicked() {
    if (shuttingDown_) {
        return;
    }
    if (worker_) {
        worker_->requestImmediateStop();
    }
    stopBtn_->setEnabled(false);
    emit stopWorkerRequested();
}

void MainWindow::onClearClicked() {
    pendingBatch_.clear();
    model_->clear();
    updateStatusSummary();
}

void MainWindow::onIntervalChanged(int intervalMs) {
    emit intervalChangeRequested(intervalMs);
}

void MainWindow::onRefreshModeChanged(int index) {
    batchMode_ = (index == 1);
    if (batchMode_) {
        if (workerRunning_ && !batchFlushTimer_->isActive()) {
            batchFlushTimer_->start();
        }
    } else {
        batchFlushTimer_->stop();
        flushPendingBatch();
    }
    qInfo().noquote() << "[MainWindow] refresh mode switched to:"
                      << (batchMode_ ? "Batch(50ms)" : "Immediate");
    updateStatusSummary();
}

void MainWindow::onTaskCompleted(TaskRecord record) {
    if (shuttingDown_) {
        return;
    }
    ++recordsThisSec_;

    if (batchMode_) { // 批量模式, 放入 pending 中定时刷新
        pendingBatch_.push_back(std::move(record));
    } else { // 及时模式, 立即刷新
        model_->appendRecord(std::move(record));
        ++modelUpdatesThisSec_;
        if (autoScrollCheck_->isChecked()) {
            tableView_->scrollToBottom();
        }
        updateStatusSummary();
    }
}

void MainWindow::onWorkerStateChanged(bool running) {
    workerRunning_ = running;
    startBtn_->setEnabled(!running);
    stopBtn_->setEnabled(running);
    if (!running) {
        batchFlushTimer_->stop();
        flushPendingBatch();
    } else if (batchMode_ && !batchFlushTimer_->isActive()) {
        batchFlushTimer_->start();
    }
    updateStatusSummary();
}

void MainWindow::onBatchFlushTimeout() {
    flushPendingBatch();
}

void MainWindow::flushPendingBatch() {
    if (pendingBatch_.empty()) {
        return;
    }
    model_->appendBatch(std::move(pendingBatch_));
    pendingBatch_.clear();
    ++modelUpdatesThisSec_;
    if (autoScrollCheck_->isChecked()) {
        tableView_->scrollToBottom();
    }
    updateStatusSummary();
}

void MainWindow::onUiHeartbeatTick() {
    const qint64 elapsed = heartbeatClock_.restart();
    const qint64 lag = std::max<qint64>(0, elapsed - kUiHeartbeatIntervalMs);
    if (lag > maxUiLagMsThisSec_) {
        maxUiLagMsThisSec_ = lag;
    }
}

void MainWindow::onMetricsTick() {
    lastRecordsPerSec_ = recordsThisSec_;
    lastModelUpdatesPerSec_ = modelUpdatesThisSec_;
    lastMaxUiLagMs_ = maxUiLagMsThisSec_;

    recordsThisSec_ = 0;
    modelUpdatesThisSec_ = 0;
    maxUiLagMsThisSec_ = 0;

    updateStatusSummary();

    if (workerRunning_) {
        qInfo().noquote()
            << QStringLiteral("[Metrics] mode=%1 | interval=%2ms | total=%3 | records/s=%4 | modelUpdates/s=%5 | uiMaxLag=%6ms")
                   .arg(batchMode_ ? QStringLiteral("Batch50ms") : QStringLiteral("Immediate"))
                   .arg(intervalSpin_->value())
                   .arg(model_->recordCount())
                   .arg(lastRecordsPerSec_)
                   .arg(lastModelUpdatesPerSec_)
                   .arg(lastMaxUiLagMs_);
    }
}

void MainWindow::updateStatusSummary() {
    statusLabel_->setText(
        QStringLiteral("状态: %1  |  主线程: %2  |  总记录: %3 (缓冲: %4)")
            .arg(workerRunning_ ? QStringLiteral("运行中") : QStringLiteral("已停止"))
            .arg(mainThreadId_)
            .arg(model_->recordCount())
            .arg(pendingBatch_.size()));

    metricsLabel_->setText(
        QStringLiteral("产出: %1 条/s  |  Model更新: %2 次/s  |  UI心跳最大延迟: %3 ms")
            .arg(lastRecordsPerSec_)
            .arg(lastModelUpdatesPerSec_)
            .arg(lastMaxUiLagMs_));
}

void MainWindow::closeEvent(QCloseEvent *event) {
    qInfo().noquote() << "[MainWindow] closeEvent triggered, shutting down worker thread...";
    shutdownWorker();
    event->accept();
}

void MainWindow::shutdownWorker() {
    if (shuttingDown_) {
        return;
    }
    shuttingDown_ = true;

    if (batchFlushTimer_) {
        batchFlushTimer_->stop();
    }
    if (uiHeartbeatTimer_) {
        uiHeartbeatTimer_->stop();
    }
    if (metricsTimer_) {
        metricsTimer_->stop();
    }

    if (workerThread_ && workerThread_->isRunning()) {
        if (worker_) {
            // 1. 原子标记立即打断正在进行的模拟任务
            worker_->requestImmediateStop();
            // 2. 投递异步停止请求，在子线程停掉 QTimer
            QMetaObject::invokeMethod(worker_, &Worker::stop, Qt::QueuedConnection);
        }
        // 3. 请求子线程事件循环在排空当前队列后退出
        workerThread_->quit();
        // 4. 同步等待子线程退出完毕（同时 finished -> worker_->deleteLater() 生效）
        workerThread_->wait();
        qInfo().noquote() << "[MainWindow] workerThread exited cleanly";
    }
    worker_ = nullptr;
}
