#pragma once

#include <QString>

namespace CadUi
{
// 文档身份只读口：场景域读取活动文档/维度，不依赖文档控件/QML/会话集合的具体实现。
// （S3 ①：自 UiCad/src/MultiDoc 提升为公共头——纯 Qt 接口，客户模型层直接实现/引用。）
class IDocumentIdentitySource
{
public:
    virtual ~IDocumentIdentitySource() = default;

    virtual QString activeDocumentId() const = 0;
    virtual bool containsDocument(const QString& documentId) const = 0;
    virtual bool isThreeD(const QString& documentId) const = 0;
};

// 关闭前置审批：同步导入、导出快照或 CAM 编译期间禁止重入关闭。
class IDocumentCloseGuard
{
public:
    virtual ~IDocumentCloseGuard() = default;

    // 返回空字符串表示允许关闭；非空字符串为可直接展示的拒绝原因。
    virtual QString closeBlockReason(const QString& documentId) const = 0;
};
} // namespace CadUi
