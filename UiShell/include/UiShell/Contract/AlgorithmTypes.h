#pragma once

// 算法值类型（纯 QtCore，无标准库布局类型；跨 DLL 安全，见 Export.h 规则）。

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include "UiShell/Export.h"

namespace AA
{
    using AlgorithmTaskId = QString;

    struct AlgorithmRequest
    {
        QString taskId;                 // 调用方生成；同一时刻不得重复
        QString algorithmId;            // 稳定注册键，如 "2d.offset" / "3d.boolean.fuse"；UI 不 include 具体算法头
        QString workbenchId;            // "2D" / "3D"
        QString documentId;             // 目标文档
        QStringList inputEntityIds;     // 输入图元稳定 id；不传裸指针
        QJsonObject params;             // 已校验参数；需要读场景时由调用方先把必要数据快照进来
        quint64 documentRevision = 0;   // 提交时文档修订号，供落库做 Stale 校验
    };

    enum class AlgorithmState
    {
        Queued,
        Running,
        Succeeded,
        Failed,
        Cancelled
    };

    struct AlgorithmProgress
    {
        QString taskId;
        int percent = 0;                // 0..100，单调不减
        QString stage;                  // 可翻译阶段 key
    };

    struct AlgorithmResult
    {
        virtual ~AlgorithmResult() = default;   // 允许具体算法/落库适配器携带额外值（基类 payload 仍可序列化）
        QString taskId;
        AlgorithmState state = AlgorithmState::Failed;
        QJsonObject payload;            // 可序列化结果；不持有场景对象
        QString errorCode;
        QString errorMessage;
    };
}  // namespace AA
