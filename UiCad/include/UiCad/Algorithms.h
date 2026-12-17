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
class IAlgorithmHost
{
public:
    virtual ~IAlgorithmHost() = default;
    virtual AA::IAlgorithmService& service() = 0;
    virtual AA::AlgorithmCatalog& catalog() = 0;
    virtual bool registerCompute(const QString& algorithmId,
                                 std::function<AA::AlgorithmResult(const AA::AlgorithmRequest&)> compute) = 0;
    virtual void setResultApplier(const QString& algorithmId, AA::IResultApplier* applier) = 0;
    virtual void setDocumentRevisionSource(const QString& algorithmId, AA::IDocumentRevisionSource* source) = 0;
    virtual void setCallbackGuard(QObject* guard) = 0;
};
} // namespace CadUi
