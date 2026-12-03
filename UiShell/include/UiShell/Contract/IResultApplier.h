#pragma once

// 结果落库端口（原设计草案落成真正接口）。
//
// 属于应用/组合层：可持有文档与撤销管理器；不属于 UI，也不属于算法。
// 成功结果：落库 + 入撤销栈 + 标记脏 + 通知场景/视图（应用层统一执行）。
// 失败/取消：清理临时产物，不修改文档。
//
// 关键约束：
//   * 必须在 UI/主线程调用。
//   * apply 必须原子：落库失败不得留下半更新场景（事务/暂存/回滚）。
//   * expectedRevision 不匹配返回 Stale，不得强行应用。
//   * 一次用户操作压一条撤销记录。
//   * 同一 taskId 重复 apply：固定为 Rejected，不得重复入栈（本实现约定）。
//   * discard 不触碰文档，只清理算法临时文件/缓存。
//   * UI 层不得直接删源/改源；2D/3D 的“删除/新增”等都经本接口落库。

#include <QString>
#include <QtGlobal>

#include "UiShell/Contract/AlgorithmTypes.h"
#include "UiShell/Export.h"

namespace AA
{
    struct ApplyContext
    {
        QString workbenchId;            // "2D" / "3D"
        QString documentId;
        quint64 expectedRevision = 0;   // 提交任务时文档修订号
        QString sourceCommandId;        // 用于撤销命令描述/日志
    };

    enum class ApplyStatus
    {
        Applied,
        Stale,                          // 文档已变，拒绝应用
        Rejected,                       // 锁定/权限/参数不合法/重复 taskId
        Failed                          // 落库/撤销/通知失败
    };

    struct ApplyOutcome
    {
        ApplyStatus status = ApplyStatus::Failed;
        QString errorCode;
        QString errorMessage;
    };

    // 纯虚接口：不标 UI_SHELL_API。类级导出会让 MSVC 把内联默认析构
    // 当成 dllimport 符号，而它并不会出现在 UiShell 导出表里。
    class IResultApplier
    {
    public:
        virtual ~IResultApplier() = default;

        virtual ApplyOutcome apply(const AlgorithmResult& result, const ApplyContext& context) = 0;
        virtual void discard(const AlgorithmResult& result) = 0;
    };
}  // namespace AA
