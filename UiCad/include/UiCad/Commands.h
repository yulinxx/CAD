#pragma once

#include <QVariantMap>
#include <QString>

#include <functional>

// 命令域直接转发 UiShell 的命令契约（UiContract 已是 UiCad 的 PUBLIC 依赖），
// 不在这里重复定义 AA::ICommandCatalog / ICommandInvoker / ICommandState。
#include "UiShell/Contract/Command.h"

// 命令 UI 公共基类与表面位标志（2D/3D 命令枢纽共用）。
#include "UI/Command/CommandActionHubBase.h"
#include "UI/Command/CommandSurfaceFlags.h"
#include "UI/Command/CommandUiSnapshotBase.h"
#if BUILD_UI3D
#include "UI3D/Operation/CommandActionHub3D.h"
#endif
#include "UI/Command/OperationTypes.h"

namespace CadUi
{
enum class CadCommandRoute
{
    Unmapped,
    Menu,
    BareOperation,
    Operation3D,
    Dialog,
};

enum class CadCommandState
{
    Unmapped,
    MissingBus,
    NoHandler,
    Dialog,
    Started,
    Succeeded,
    Failed,
    Canceled,
};

struct CadCommandResult
{
    CadCommandRoute route = CadCommandRoute::Unmapped;
    CadCommandState state = CadCommandState::Unmapped;
    int operationId = 0;
    bool mapped = false;
    bool handlerPresent = false;
    bool busRunInvoked = false;
    bool dialogAccepted = false;
    bool legacyRoutingResult = false;
    Cmd::OperationResultBase operationResult;
};

class ICommandExecutor
{
public:
    virtual ~ICommandExecutor() = default;

    // 2D/3D 命令统一入口：不再向客户暴露 OperationBus / OperationBus3D。
    virtual CadCommandResult execute2D(const QString& commandId, const QVariantMap& params) = 0;
    virtual bool has2DHandler(const QString& commandId) const = 0;
    virtual bool isKnownCommand(const QString& commandId) const = 0;
    virtual CommandUiSnapshotBase snapshot2D() const = 0;

#if BUILD_UI3D
    virtual CadCommandResult execute3D(const QString& commandId, const QVariantMap& params) = 0;
    virtual bool has3DHandler(const QString& commandId) const = 0;
    virtual CommandUiSnapshot3D snapshot3D() const = 0;
#endif

    // 工具栏工具命令落到当前视口；客户只需注入“怎么激活工具”这一个回调。
    using ActiveToolHandler = std::function<bool(const QString& toolName)>;
    virtual void setActiveToolHandler(ActiveToolHandler handler) = 0;
};
} // namespace CadUi
