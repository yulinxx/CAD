#pragma once

#include <QVariantMap>
#include <QString>

#include <functional>

#include "UiCad/Commands.h"

class ApplicationCompositionRoot;

namespace CadPorts
{
class DefaultViewportFactory;
}

namespace CadUi
{
class CommandExecutor final : public ICommandExecutor
{
public:
    explicit CommandExecutor(ApplicationCompositionRoot& root);

    // 3D 命令总线按调用现取（setSceneManager3D 会重建 3D 服务）。
    void setViewportFactory(CadPorts::DefaultViewportFactory* factory) { m_viewportFactory = factory; }

    CadCommandResult execute2D(const QString& commandId, const QVariantMap& params) override;
    bool has2DHandler(const QString& commandId) const override;
    bool isKnownCommand(const QString& commandId) const override;
    CommandUiSnapshotBase snapshot2D() const override;

#if BUILD_UI3D
    CadCommandResult execute3D(const QString& commandId, const QVariantMap& params) override;
    bool has3DHandler(const QString& commandId) const override;
    CommandUiSnapshot3D snapshot3D() const override;
#endif

    void setActiveToolHandler(ActiveToolHandler handler) override;
    ActiveToolHandler activeToolHandler() const { return m_activeTool; }

private:
    ApplicationCompositionRoot& m_root;
    CadPorts::DefaultViewportFactory* m_viewportFactory = nullptr;
    ActiveToolHandler m_activeTool;
};
} // namespace CadUi
