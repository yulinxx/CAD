#pragma once

#include <QString>
#include <QObject>

#include <functional>

#include "UiShell/Contract/AlgorithmSchema.h"
#include "UiShell/Contract/AlgorithmTypes.h"
#include "UiShell/Contract/IAlgorithmService.h"
#include "UiShell/Contract/IDocumentRevisionSource.h"
#include "UiShell/Contract/IResultApplier.h"

namespace CadUi
{
// 纯计算的协作上下文：取消查询与进度上报。由宿主适配到底层线程池。
struct AlgorithmComputeContext
{
    std::function<bool()> cancelRequested;
    std::function<void(int percent, const QString& stage)> reportProgress;
};

using AlgorithmContextCompute = std::function<AA::AlgorithmResult(
    const AA::AlgorithmRequest&, const AlgorithmComputeContext&)>;

class IAlgorithmHost
{
public:
    virtual ~IAlgorithmHost() = default;
    virtual AA::IAlgorithmService& service() = 0;
    virtual AA::AlgorithmCatalog& catalog() = 0;
    virtual bool registerCompute(const QString& algorithmId,
                                 std::function<AA::AlgorithmResult(const AA::AlgorithmRequest&)> compute) = 0;
    // 带取消/进度的纯计算注册；未接线时不接受，返回 false。
    virtual bool registerContextCompute(const QString& algorithmId, AlgorithmContextCompute compute) = 0;
    virtual void setResultApplier(const QString& algorithmId, AA::IResultApplier* applier) = 0;
    virtual void setDocumentRevisionSource(const QString& algorithmId, AA::IDocumentRevisionSource* source) = 0;
    virtual void setCallbackGuard(QObject* guard) = 0;
};
} // namespace CadUi
