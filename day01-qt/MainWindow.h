#pragma once

#include "TaskRecord.h"

#include <QElapsedTimer>
#include <QMainWindow>
#include <QString>
#include <vector>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTableView;
class QThread;
class QTimer;
class TaskTableModel;
class Worker;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    // 供启动参数快速进入指定实验配置（默认不调用，由界面交互控制）
    void configureForExperiment(int intervalMs, bool batchMode, bool autoStart);

signals:
    void startWorkerRequested(int intervalMs);
    void stopWorkerRequested();
    void intervalChangeRequested(int intervalMs);

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onStartClicked();
    void onStopClicked();
    void onClearClicked();
    void onIntervalChanged(int intervalMs);
    void onRefreshModeChanged(int index);

    void onTaskCompleted(TaskRecord record);
    void onWorkerStateChanged(bool running);
    void onBatchFlushTimeout();
    void onUiHeartbeatTick();
    void onMetricsTick();

private:
    void setupUi();
    void setupWorkerThread();
    void flushPendingBatch();
    void updateStatusSummary();
    void shutdownWorker();

    QString mainThreadId_;
    bool workerRunning_ = false;
    bool batchMode_ = false;
    bool shuttingDown_ = false;

    // UI 控件（全部挂在 MainWindow 对象树上，无需手动 delete）
    QPushButton *startBtn_ = nullptr;
    QPushButton *stopBtn_ = nullptr;
    QPushButton *clearBtn_ = nullptr;
    QSpinBox *intervalSpin_ = nullptr;
    QComboBox *refreshModeCombo_ = nullptr;
    QCheckBox *autoScrollCheck_ = nullptr;
    QTableView *tableView_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    QLabel *metricsLabel_ = nullptr;

    // 主线程 Model 与批量刷新暂存区
    TaskTableModel *model_ = nullptr;
    std::vector<TaskRecord> pendingBatch_;
    QTimer *batchFlushTimer_ = nullptr;

    // 后台线程载体（归属主线程）与 Worker（moveToThread 至子线程）
    QThread *workerThread_ = nullptr;
    Worker *worker_ = nullptr;

    // 主线程事件循环抖动与刷新频率观测指标
    QTimer *uiHeartbeatTimer_ = nullptr;
    QElapsedTimer heartbeatClock_;
    QTimer *metricsTimer_ = nullptr;
    int recordsThisSec_ = 0;
    int modelUpdatesThisSec_ = 0;
    qint64 maxUiLagMsThisSec_ = 0;
    int lastRecordsPerSec_ = 0;
    int lastModelUpdatesPerSec_ = 0;
    qint64 lastMaxUiLagMs_ = 0;
};
