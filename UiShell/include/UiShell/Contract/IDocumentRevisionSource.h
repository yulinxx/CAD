#pragma once

// 文档修订号来源：用于 IResultApplier 的 expectedRevision 真校验（Stale）。
// 由应用/组合层实现，读取目标文档当前 revision；不暴露场景对象给算法层。

#include <QString>
#include <QtGlobal>

namespace AA
{
    // 纯虚接口：不标 UI_SHELL_API，避免 MSVC 把内联默认析构当成 dllimport。
    class IDocumentRevisionSource
    {
    public:
        virtual ~IDocumentRevisionSource() = default;

        // 返回 documentId 对应文档当前修订号；文档不存在返回 ULLONG_MAX（视为不可应用）。
        virtual quint64 currentRevision(const QString& documentId) const = 0;
    };
}  // namespace AA
