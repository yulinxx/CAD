#pragma once

#include <QString>

namespace AprX
{
    // 文档维度：一个文档（会话）只属于一种工作台形态，2D/3D 切换是文档级操作，
    // 不是 April 那种全局单视口重建。新增维度只需扩枚举与桥接文案，管理器/视图不变（OCP）。
    enum class DocumentKind
    {
        TwoD,
        ThreeD
    };

    inline const char* kindId(DocumentKind kind)
    {
        return kind == DocumentKind::ThreeD ? "3D" : "2D";
    }

    inline QString kindWorkbenchId(DocumentKind kind)
    {
        // 与 UiShell profile 的 workbenches 过滤值（"2D"/"3D"）保持一致。
        return QString::fromLatin1(kindId(kind));
    }

    inline bool kindFromString(const QString& text, DocumentKind* out)
    {
        if (text == QLatin1String("3D") || text.compare(QStringLiteral("3d"), Qt::CaseInsensitive) == 0)
        {
            if (out)
                *out = DocumentKind::ThreeD;
            return true;
        }
        if (text == QLatin1String("2D") || text.compare(QStringLiteral("2d"), Qt::CaseInsensitive) == 0)
        {
            if (out)
                *out = DocumentKind::TwoD;
            return true;
        }
        return false;
    }

    inline bool isThreeD(DocumentKind kind)
    {
        return kind == DocumentKind::ThreeD;
    }
}  // namespace AprX
