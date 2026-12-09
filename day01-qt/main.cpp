#include "MainWindow.h"
#include "TaskRecord.h"

#include <QApplication>
#include <QDebug>
#include <QString>
#include <QThread>
#include <QTimer>
#include <cstdint>

namespace {

QString formatThreadId(Qt::HANDLE tid) {
    return QStringLiteral("0x%1").arg(reinterpret_cast<std::uintptr_t>(tid), 0, 16);
}

}  // namespace

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    // 注册自定义跨线程值类型，确保 QueuedConnection 能安全拷贝托管
    qRegisterMetaType<TaskRecord>("TaskRecord");

    qInfo().noquote() << "[Main] QApplication started, mainThreadId ="
                      << formatThreadId(QThread::currentThreadId());

    MainWindow window;
    window.show();

    // 可选命令行参数，用于自动化验证或快速复现实验条件（常规交互直接无参运行）
    int intervalMs = 100;
    bool batchMode = false;
    bool autoStart = false;
    int smokeExitMs = 0;

    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QStringLiteral("--auto-start")) {
            autoStart = true;
        } else if (arg == QStringLiteral("--batch")) {
            batchMode = true;
        } else if (arg.startsWith(QStringLiteral("--interval-ms="))) {
            intervalMs = arg.mid(14).toInt();
        } else if (arg.startsWith(QStringLiteral("--smoke-exit-ms="))) {
            smokeExitMs = arg.mid(16).toInt();
        }
    }

    if (autoStart || batchMode || intervalMs != 100) {
        window.configureForExperiment(intervalMs, batchMode, autoStart);
    }

    if (smokeExitMs > 0) {
        // 触发真实窗口关闭流程（走 MainWindow::closeEvent -> shutdownWorker）
        QTimer::singleShot(smokeExitMs, &window, &QMainWindow::close);
    }

    const int rc = app.exec();
    qInfo().noquote() << "[Main] EventLoop exited cleanly, rc =" << rc;
    return rc;
}
