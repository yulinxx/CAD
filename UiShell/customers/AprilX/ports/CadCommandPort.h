#pragma once

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include <QString>
#include <QVariantMap>

#include "ICadCommandPort.h"

class ImportService;
class OperationBus;
class OperationBus3D;

namespace AprX
{
    class CadDocumentViewportFactory;

    // 真实 CAD 命令端口：把 AprilX 命令分流到 OperationBus（2D）/OperationBus3D（3D）/
    // ImportService，与 April 的 OperationCommandSink 共用同一套 CommandCatalog 映射。
    // 文档/激光/外壳命令已在 AprilXCommandSink 上游拦截，本端口只处理引擎侧命令；
    // tool.* 额外直达对应文档的视口适配器切换活动工具（对齐 April 的 DrawToolSwitchRegistry 职责）。
    // params 约定（由 AprilXCommandSink 注入）：kind="2D"/"3D"（活动文档维度）、documentId。
    class CadCommandPort final : public ICadCommandPort
    {
    public:
        void setBus(OperationBus* bus) { m_bus = bus; }
        void setBus3D(OperationBus3D* bus) { m_bus3D = bus; }
        void setImportService(ImportService* service) { m_importService = service; }
        void setDocumentViewportFactory(CadDocumentViewportFactory* factory) { m_viewportFactory = factory; }

        bool dispatch(const QString& commandId, const QVariantMap& params) override;
        bool isConnected() const override { return m_bus != nullptr || m_bus3D != nullptr; }

    private:
        bool tryDispatchImport(const QString& commandId);

        OperationBus* m_bus = nullptr;
        OperationBus3D* m_bus3D = nullptr;
        ImportService* m_importService = nullptr;
        CadDocumentViewportFactory* m_viewportFactory = nullptr;
    };
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
