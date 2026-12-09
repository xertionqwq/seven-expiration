#pragma once

#include "TaskRecord.h"

#include <QAbstractTableModel>
#include <vector>

// 主线程数据模型：仅负责保存记录并按 Model/View 契约通知 QTableView 增量刷新
class TaskTableModel : public QAbstractTableModel {
    Q_OBJECT

public:
    enum Column {
        ColId = 0,
        ColDuration,
        ColStatus,
        ColThreadId,
        ColTimestamp,
        ColCount
    };

    explicit TaskTableModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    void appendRecord(TaskRecord record);
    void appendBatch(std::vector<TaskRecord> &&batch);
    void clear();

    std::size_t recordCount() const { return records_.size(); }

private:
    std::vector<TaskRecord> records_;
};
