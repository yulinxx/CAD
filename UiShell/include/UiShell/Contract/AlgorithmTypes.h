#pragma once

// 算法值类型（纯 QtCore，无标准库布局类型；跨 DLL 安全，见 Export.h 规则）。

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <memory>

#include "UiShell/Export.h"

namespace AA
{
    using AlgorithmTaskId = QString;

    // 客户/算法专属的类型化快照。派生对象只能携带独立值、所有权或跨线程安全数据，
    // 不得携带 SceneManager、文档、QWidget、撤销栈或原场景实体的裸指针。
    class AlgorithmPayload
    {
    public:
        virtual ~AlgorithmPayload() = default;
    };

    struct AlgorithmRequest
    {
        QString taskId;                 // 调用方生成；同一时刻不得重复
        QString algorithmId;            // 稳定注册键，如 "2d.offset" / "3d.boolean.fuse"；UI 不 include 具体算法头
        QString workbenchId;            // "2D" / "3D"
        QString documentId;             // 目标文档
        QStringList inputEntityIds;     // 输入图元稳定 id；不传裸指针
        QJsonObject params;             // 已校验参数；需要读场景时由调用方先把必要数据快照进来
        quint64 documentRevision = 0;   // 提交时文档修订号，供落库做 Stale 校验
        std::shared_ptr<AlgorithmPayload> inputPayload;  // 客户专属独立快照，跨线程共享只读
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

    // 2D 纯值几何：不带任何场景/图元裸指针，applier 根据 kind + fields 自建 Eg::AprEntity。
    // kind 对齐 Eg::EType 名称（point/line/polygon/arc/circle）；fields 只存标量/数组。
    // 纯值类型，隐式构造/析构/拷贝/移动全部内联；无需 UI_SHELL_API 导出。
    struct Entity2DValue
    {
        QString kind;                  // "point" / "line" / "polygon" / "arc" / "circle"
        QJsonObject fields;            // id/name/basePoint/vertices/radius/angles/bClosed/bCCW/layerId...
    };

    struct AlgorithmResult
    {
        virtual ~AlgorithmResult() = default;   // 允许具体算法/落库适配器携带额外值（基类 payload 仍可序列化）
        QString taskId;
        AlgorithmState state = AlgorithmState::Failed;
        QJsonObject payload;            // 可序列化结果；不持有场景对象
        std::shared_ptr<AlgorithmPayload> outputPayload;  // 类型化计算结果，避免派生结果值切片
        QString errorCode;
        QString errorMessage;
    };
}  // namespace AA
