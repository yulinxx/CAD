#pragma once

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include <QString>
#include <QVariantMap>
#include <functional>

#include "ICadCommandPort.h"
#include "DocumentSceneStore.h"

namespace CadUi { class Runtime; class Services; }

namespace AprX
{

    // 真实 CAD 命令端口：把 AprilX 命令分流到 OperationBus（2D）/OperationBus3D（3D）/
    // ImportService，与 April 的 OperationCommandSink 共用同一套 CommandCatalog 映射。
    // 文档/激光/外壳命令已在 AprilXCommandSink 上游拦截，本端口只处理引擎侧命令；
    // tool.* 额外直达对应文档的视口适配器切换活动工具（对齐 April 的 DrawToolSwitchRegistry 职责）。
    // params 约定（由 AprilXCommandSink 注入）：kind="2D"/"3D"（活动文档维度）、documentId。
    class CadCommandPort final : public ICadCommandPort
    {
    public:
        using ImportDispatcher = std::function<bool(const QString&, const QVariantMap&)>;

        void setSceneStore(DocumentSceneStore* store) { m_sceneStore = store; }
        void setConnected(bool connected) { m_connected = connected; }
        void attach(CadUi::Runtime& runtime);
        void setImportDispatcher(ImportDispatcher dispatcher) { m_importDispatcher = std::move(dispatcher); }
        void setToolCommandHandler(std::function<bool(const QString&, const QString&)> handler)
        {
            m_toolCommandHandler = std::move(handler);
        }

        bool dispatch(const QString& commandId, const QVariantMap& params) override;
        bool isConnected() const override;

    private:
        bool tryDispatchImport(const QString& commandId, const QVariantMap& params);
        bool tryDispatchExport(const QString& commandId, const QVariantMap& params,
            const QString& documentId, bool want3D);

        DocumentSceneStore* m_sceneStore = nullptr;
        ImportDispatcher m_importDispatcher;
        std::function<bool(const QString&, const QString&)> m_toolCommandHandler;
        bool m_connected = false;
        CadUi::Services* m_services = nullptr;
    };
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
