#pragma once

#include <QString>
#include <QStringList>

namespace CadUi
{
// 一次导入请求：文件列表 + 目标文档（-1 表示由实现决定，例如新建文档）。
struct ImportRequest
{
    QStringList files;
    int targetDocumentId{-1};
};

// 导入结果：失败通过 ok == false + error 表达，不抛异常。
struct ImportResult
{
    bool ok{false};
    int documentsCreated{0};
    QString error;
};

// 文件域窄接口：导入/导出。调用方只提交文件，不接触 ImportService 或引擎。
class IImportExport
{
public:
    virtual ~IImportExport() = default;

    // 导入给定文件；返回每个批次的汇总结果。
    virtual ImportResult importFiles(const QStringList& files) = 0;
};
} // namespace CadUi
