#include "TaskTableModel.h"

#include <utility>

TaskTableModel::TaskTableModel(QObject *parent) : QAbstractTableModel(parent) {}

int TaskTableModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(records_.size());
}

int TaskTableModel::columnCount(const QModelIndex &parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return ColCount;
}

QVariant TaskTableModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 ||
        static_cast<std::size_t>(index.row()) >= records_.size()) {
        return {};
    }

    if (role == Qt::TextAlignmentRole) {
        return (index.column() == ColStatus || index.column() == ColThreadId)
                   ? QVariant(Qt::AlignCenter)
                   : QVariant(Qt::AlignVCenter | Qt::AlignLeft);
    }

    if (role != Qt::DisplayRole) {
        return {};
    }

    const TaskRecord &rec = records_[static_cast<std::size_t>(index.row())];
    switch (index.column()) {
        case ColId:
            return QVariant::fromValue(static_cast<qulonglong>(rec.id));
        case ColDuration:
            return rec.durationMs;
        case ColStatus:
            return rec.status;
        case ColThreadId:
            return rec.workerThreadId;
        case ColTimestamp:
            return rec.timestamp;
        default:
            return {};
    }
}

QVariant TaskTableModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (role != Qt::DisplayRole) {
        return {};
    }
    if (orientation == Qt::Vertical) {
        return section + 1;
    }
    switch (section) {
        case ColId:
            return QStringLiteral("任务编号");
        case ColDuration:
            return QStringLiteral("耗时 (ms)");
        case ColStatus:
            return QStringLiteral("状态");
        case ColThreadId:
            return QStringLiteral("执行线程 ID");
        case ColTimestamp:
            return QStringLiteral("完成时间");
        default:
            return {};
    }
}

void TaskTableModel::appendRecord(TaskRecord record) {
    const int newRow = static_cast<int>(records_.size());
    beginInsertRows(QModelIndex(), newRow, newRow);
    records_.push_back(std::move(record));
    endInsertRows();
}

void TaskTableModel::appendBatch(std::vector<TaskRecord> &&batch) {
    if (batch.empty()) {
        return;
    }
    const int firstRow = static_cast<int>(records_.size());
    const int lastRow = firstRow + static_cast<int>(batch.size()) - 1;
    beginInsertRows(QModelIndex(), firstRow, lastRow);
    records_.reserve(records_.size() + batch.size());
    for (auto &rec : batch) {
        records_.push_back(std::move(rec));
    }
    endInsertRows();
    batch.clear();
}

void TaskTableModel::clear() {
    if (records_.empty()) {
        return;
    }
    beginResetModel();
    records_.clear();
    endResetModel();
}
