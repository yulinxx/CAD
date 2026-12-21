#pragma once

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include <QString>
#include <QVariantMap>
#include <functional>

#include "ICadCommandPort.h"
#include "UiCad/ActiveSceneAccess.h"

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
        // 导入无路径时的文件选择回调缝：返回选中路径；空串按"用户取消"处理。
        // 由 CustomerModule 经 shell dialog.file.open 注入，端口不触碰文件对话框 API。
        using ImportDialogCallback = std::function<QString(const QString& title, const QString& filter)>;
        // 导入成功后的后处理（适配视图/刷新场景）：参数为目标文档 id 与导入落点工作台。
        using PostImportCallback = std::function<void(const QString& documentId, const QString& workbenchId)>;

        // B2：活动场景访问口——生产由 attach() 从 services 取，测试经此 setter 注入 fake。
        void setActiveSceneAccess(CadUi::IActiveSceneAccess* access) { m_sceneAccess = access; }
        void attach(CadUi::Runtime& runtime);
        void setImportDispatcher(ImportDispatcher dispatcher) { m_importDispatcher = std::move(dispatcher); }
        void setImportDialogCallback(ImportDialogCallback callback) { m_importDialog = std::move(callback); }
        void setPostImportCallback(PostImportCallback callback) { m_postImport = std::move(callback); }
        void setToolCommandHandler(std::function<bool(const QString&, const QString&)> handler)
        {
            m_toolCommandHandler = std::move(handler);
        }

        bool dispatch(const QString& commandId, const QVariantMap& params) override;
        bool isConnected() const override;

    private:
        bool tryDispatchImport(const QString& commandId, const QVariantMap& params);

        CadUi::IActiveSceneAccess* m_sceneAccess = nullptr;
        ImportDispatcher m_importDispatcher;
        ImportDialogCallback m_importDialog;
        PostImportCallback m_postImport;
        std::function<bool(const QString&, const QString&)> m_toolCommandHandler;
        CadUi::Services* m_services = nullptr;
    };
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
