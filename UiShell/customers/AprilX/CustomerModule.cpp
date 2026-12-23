#include "UiShell/Contract/CustomerModule.h"

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#include <QCloseEvent>
#include <QCoreApplication>
#include <QFile>
#include <QTimer>
#include <QWidget>
#include <QPointer>

#include <memory>

#include "UiShell/Contract/BuildFingerprint.h"
#include "UiShell/Contract/IRuntimeBinding.h"
#include "UiShell/Assembly/IShellRuntime.h"
#include "UiDialogs/AboutDialogs.h"
#include "UiDialogs/FileDialogs.h"

#include "AprilXIdentity.h"
#include "bridge/AprilXBridge.h"
#include "commands/AprilXCommandSink.h"
#include "commands/Commands.h"
#include "laser/LaserJobController.h"
#include "model/DocumentManager.h"
#include "model/DocumentSession.h"
#include "panels/MultiDocCenterView.h"
#include "ports/NullCadCommandPort.h"
#include "ports/NullLaserProcessPort.h"
#include "ports/NullSceneBindingPort.h"
#include "ports/PlaceholderViewportFactory.h"
#include "qml/QmlPanelFactory.h"

#if APRILX_WITH_CAD_APPLICATION
#include <QApplication>

#include "AppPathManager.h"
#include "Runtime/LicensingBootstrap.h"
#include "UiCad/Client/FileDropHandler.h"
#include "UiCad/ProductStartup.h"
#include "UiCad/Services.h"

#include "UiCad/MultiDocument.h"
#include "Ut/FileUtils.h"
#include "composition/CadComposition.h"
#include "ports/CadCommandPort.h"
#include "ports/CadDocumentViewportFactory.h"
#include "ports/CadLaserProcessPort.h"
#include "ports/CadSceneBindingPort.h"
#include "../common/CadFileDropHandlerAdapter.h"
#include "UiCad/Ports/ICadViewport.h"
#include "UiCad/MultiDocWiring.h"
#include "UiCad/Runtime.h"
#endif

static void UiInitAprilXResources()
{
    Q_INIT_RESOURCE(aprilx);
    Q_INIT_RESOURCE(UiAprilXProfile);   // 内嵌 profile（ui.json），由 UiCustomerProfile 生成
}

// 注意：不做 GoodLaser 式的 QQuickWidget 预热——AprilX 的 QML 面板全部在装配期
// 创建（无需运行时预热防闪），且离屏预热控件（deleteLater 滞留）与真实 GL 视口
// 的上下文共存会导致启动崩溃（实测：AV @ float 1.0 位模式地址）。

namespace AprX
{
    namespace
    {

        // 本客户全部部件的组合根（合成复用：只组合，不从任何客户基类继承）。
        // 【声明顺序】成员逆序析构：bridge/sink/center 等视图必须先于 manager/ports 销毁，
        // 故 manager 与 ports 声明在最前（最后析构），与 April 的 ModuleParts 同一约定。
        class ApplicationCloseFilter final : public QObject
        {
        public:
            explicit ApplicationCloseFilter(AprilXBridge* bridge, QObject* parent = nullptr)
                : QObject(parent)
                , m_bridge(bridge)
            {
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Close && qobject_cast<QWidget*>(watched))
                {
                    auto* closeEvent = static_cast<QCloseEvent*>(event);
                    const bool alreadyAllowed = m_bridge->applicationCloseAllowed();
                    if (!m_bridge->prepareApplicationClose())
                    {
                        closeEvent->ignore();
                        return true;
                    }
                    if (!alreadyAllowed)
                    {
                        // 首次 Close 只启动退出编排；即使同步释放完成，也由排队任务重新发起关闭。
                        closeEvent->ignore();
                        return true;
                    }
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            AprilXBridge* m_bridge = nullptr;
        };

        class ModuleParts final : public AA::IApiObject, public AA::IRuntimeBinding
        {
        public:
            DocumentManager documents;
#if APRILX_WITH_CAD_APPLICATION
            // Runtime 拥有唯一组合根，声明在最前：逆序析构时最后释放，
            // 视口工厂/端口先退订再结束。
            // scenePort 在 wiring 之后声明：逆序析构时先退订场景观察/选择，再释放适配器。
            std::unique_ptr<CadUi::Runtime> cadRuntime;
            CadWiring cadWiring;
            CadCommandPort cadPort;
            CadDocumentViewportFactory cadViewportFactory;
            CadSceneBindingPort scenePort;
            CadLaserJobTransport laserTransport;
            CadLaserProcessPort laserPort;
            // 文件拖放导入：共享 handler + 外壳 drop 路由器的契约适配（与 April 同款）。
            CadUi::FileDropHandler fileDropHandler;
            UiShellCommon::CadFileDropHandlerAdapter dropAdapter{ fileDropHandler };
#else
            NullCadCommandPort cadPort;
            NullSceneBindingPort scenePort;
            NullLaserProcessPort laserPort;
#endif
            LaserJobController laser{ &laserPort };
            Commands commands;
            AprilXCommandSink sink;
            AprilXBridge bridge;
            PlaceholderViewportFactory viewportFactory;
            MultiDocCenterViewProvider centerView;
            QmlPanelFactory qmlPanels;
            AA::about::AboutDialogFactory aboutDialog;

            // 外壳运行时可能先于本部件销毁：回调先查令牌并读当前 runtime 指针（April 同款做法）。
            std::shared_ptr<bool> alive = std::make_shared<bool>(true);
            AA::IShellRuntime* runtime = nullptr;
            // S3 ③：生命周期回调统一经公共回调面注册/更新（保留已登记字段后整体推送）。
            CadUi::DocumentLifecycleCallbacks lifecycleCallbacks;
            AA::IShellRuntime* dropRegisteredWith = nullptr;  // dropAdapter 已注册的宿主
            QMetaObject::Connection statusConnection;
            ApplicationCloseFilter* closeFilter = nullptr;
            QPointer<QWidget> closeFilterHost;

            ~ModuleParts() override
            {
                *alive = false;
                // 回调捕获本客户的文档仓库/端口，必须在成员开始析构前解除；
                // Runtime 析构 remove() 会同步触发 contextReleasing，不能留悬空回调。
#if APRILX_WITH_CAD_APPLICATION
                if (cadWiring.services)
                {
                    cadWiring.services->setWorkbenchIdProvider({});
                    // S3 ③：回调经公共生命周期回调面解除；MultiDocService 内部观察者不受影响。
                    cadWiring.services->multiDocument().setLifecycleCallbacks({});
                }
#endif
            }

            void destroy() override
            {
                delete this;   // 在客户库内释放，不跨 CRT
            }

            void installCloseFilterWhenReady(int attemptsLeft)
            {
                if (!runtime || !closeFilter)
                    return;
                if (QWidget* shell = runtime->shell())
                {
                    QWidget* host = shell->window();
                    if (closeFilterHost == host)
                        return;
                    if (closeFilterHost)
                        closeFilterHost->removeEventFilter(closeFilter);
                    host->installEventFilter(closeFilter);
                    closeFilterHost = host;
                    return;
                }
                // bindRuntime 早于 StartupSession::attachWindow；宿主尚未创建时短暂重试。
                if (attemptsLeft > 0)
                {
                    const auto aliveToken = alive;
                    QTimer::singleShot(100, &bridge, [this, aliveToken, attemptsLeft]() {
                        if (*aliveToken)
                            installCloseFilterWhenReady(attemptsLeft - 1);
                    });
                }
            }

            void bindRuntime(AA::IShellRuntime* shellRuntime) override
            {
                QObject::disconnect(statusConnection);
                statusConnection = {};
                runtime = shellRuntime;
                sink.setShellRuntime(shellRuntime);
                // 中心视图的 QML 主题在创建时就要正确：之后主题变化由 HostContext 推送。
                if (shellRuntime)
                    centerView.setThemeId(shellRuntime->theme());
#if APRILX_WITH_CAD_APPLICATION
                // 外壳运行时晚于客户模块创建；解绑时显式清空，避免 Runtime 留下悬空宿主指针。
                if (cadRuntime)
                    cadRuntime->setShellHost(shellRuntime);
                // 拖放 handler 注册/撤下：记录已注册宿主，重绑时先从旧宿主撤下，避免路由器
                // 持有悬空 handler（与 April 同一契约）。
                if (shellRuntime)
                    registerDropHandler(shellRuntime);
                else
                    unregisterDropHandler();
                // S9：文件选择统一走 shell 对话框注册表（dialog.file.open）；端口不触碰
                // QFileDialog，父窗口由 shell 解析（openDialog 传 nullptr 时回退 shell 窗口）。
                if (shellRuntime)
                    cadPort.setImportDialogCallback([this](const QString& title, const QString& filter) {
                        return openImportFileDialog(title, filter);
                    });
                else
                    cadPort.setImportDialogCallback({});
#endif
                if (!shellRuntime)
                {
                    if (closeFilterHost)
                    {
                        closeFilterHost->removeEventFilter(closeFilter);
                        closeFilterHost = nullptr;
                    }
                    return;
                }
                if (!closeFilter)
                {
                    closeFilter = new ApplicationCloseFilter(&bridge, &bridge);
                    QObject::connect(&bridge, &AprilXBridge::applicationCloseConfirmed,
                        &bridge, [this]() {
                            const auto requestWindowClose = [this]() {
                                if (!*alive || !runtime)
                                    return;
                                if (runtime->shell())
                                {
                                    // 排队发起第二次 Close，避免在事件过滤器内递归销毁主窗口。
                                    QTimer::singleShot(0, &bridge, [this, aliveToken = alive]() {
                                        if (!*aliveToken || !runtime)
                                            return;
                                        if (QWidget* shell = runtime->shell())
                                            shell->window()->close();
                                    });
                                }
                            };
#if APRILX_WITH_CAD_APPLICATION
                            // prepare 已检查脏文档与同步操作；这里同步关闭全部会话并拆除真实页面。
                            const QList<DocumentSession*> sessions = documents.documents();
                            for (DocumentSession* session : sessions)
                            {
                                if (session && !bridge.closeDocument(session->id()))
                                {
                                    // 若 false 来自下一份脏文档，pendingCloseId 必须保留给确认框；
                                    // 若来自同步操作守卫，则没有待确认 id，按取消退出清理状态。
                                    if (bridge.pendingCloseId().isEmpty())
                                        bridge.cancelClose();
                                    else
                                        bridge.suspendApplicationClose();
                                    scenePort.refreshActiveContext();
                                    return;
                                }
                            }
                            scenePort.refreshActiveContext();
                            // S3 ③：关停编排经公共回调面 + IActiveSceneAccess::beginShutdown，
                            // 保留此前已登记的生命周期回调，只补 shutdownCompleted。
                            if (cadWiring.services)
                            {
                                lifecycleCallbacks.shutdownCompleted = [this, requestWindowClose]() {
                                    cadPort.setActiveSceneAccess(nullptr);
                                    scenePort.refreshActiveContext();
                                    bridge.completeApplicationClose();
                                    requestWindowClose();
                                };
                                cadWiring.services->multiDocument().setLifecycleCallbacks(lifecycleCallbacks);
                                cadWiring.services->activeSceneAccess().beginShutdown();
                            }
#else
                            bridge.completeApplicationClose();
                            requestWindowClose();
#endif
                        });
                }
                installCloseFilterWhenReady(50);
                const auto aliveToken = alive;
                statusConnection = QObject::connect(&bridge, &AprilXBridge::statusMessage, &bridge,
                    [this, aliveToken](const QString& text) {
                        if (*aliveToken && runtime)
                            runtime->showMessage(text);
                    });
                if (DocumentSession* active = documents.activeDocument())
                    runtime->setActiveWorkbenchId(active->kindText());
            }

            // S3 ③：经公共生命周期回调面注册/更新（保留已登记字段后整体推送）。
            void pushLifecycleCallbacks()
            {
                if (cadWiring.services)
                    cadWiring.services->multiDocument().setLifecycleCallbacks(lifecycleCallbacks);
            }

            // S9：文件选择统一走 shell 对话框注册表（dialog.file.open）；父窗口由 shell 解析
            // （openDialog 传 nullptr 时回退 shell 窗口），客户不再取 activeWindow。
            QString openImportFileDialog(const QString& title, const QString& filter)
            {
                if (!runtime)
                    return QString();
                const AA::DialogResult result = runtime->openDialog(AA::filedialog::kFileOpenDlgId, nullptr,
                    {{QString::fromLatin1(AA::filedialog::Param::Title), title},
                        {QString::fromLatin1(AA::filedialog::Param::Filter), filter}});
                if (result.status != AA::DialogResult::Accepted)
                    return QString();
                return result.data.value(QString::fromLatin1(AA::filedialog::Result::FilePath)).toString();
            }

#if APRILX_WITH_CAD_APPLICATION
            void registerDropHandler(AA::IShellRuntime* shellRuntime)
            {
                if (dropRegisteredWith == shellRuntime)
                    return;
                unregisterDropHandler();
                shellRuntime->setDropHandler(&dropAdapter);
                dropRegisteredWith = shellRuntime;
            }

            void unregisterDropHandler()
            {
                if (dropRegisteredWith)
                {
                    dropRegisteredWith->setDropHandler(nullptr);
                    dropRegisteredWith = nullptr;
                }
            }
#endif
        };
    }  // namespace
}  // namespace AprX

#if APRILX_WITH_CAD_APPLICATION
namespace
{
    // 与 April 相同的产品启动策略（复用 Main 的 aprilShell*，客户只决定调用时机）。
    void AprilXAfterBootstrap()
    {
        productAfterBootstrap();
        QTimer::singleShot(0, []() {
            // 开发机跳过开关（与 APR_DISABLE_CRASH_HANDLER 同模式，默认关）：
            // AprilX 尚无以本产品名签发的许可证（April 的许可按应用名隔离），
            // 本地联调以 APRILX_SKIP_LICENSE_GATE=1 启动；正式发布必须走许可闸门。
            if (qEnvironmentVariableIntValue("APRILX_SKIP_LICENSE_GATE") != 0)
                return;
            const QString configDir =
                QString::fromUtf8(Ut::FileUtils::pathToUtf8(AppPathManager::configDir()).c_str());
            const int rc = LicensingBootstrap::runGate(configDir);
            if (rc != 0)
                QApplication::exit(rc);
        });
    }

    void AprilXShutdown()
    {
        productShutdown();
    }
}  // namespace
#endif

namespace AA
{
    const char* customerBuildFingerprint() noexcept
    {
        return UI_BUILD_FINGERPRINT;
    }

    CustomerModule createCustomerModule()
    {
        UiInitAprilXResources();
        // 自绘 QML 控件依赖 Basic 样式（与示例框架一致）。
        qputenv("QT_QUICK_CONTROLS_STYLE", QByteArrayLiteral("Basic"));
#if APRILX_WITH_CAD_APPLICATION
        // 实测（Qt 6.12/Win）：QQuickWidget 默认 RHI 后端初始化后，RenderWidget 的
        // WGL 上下文建不起来（context()==nullptr，视口黑屏且无任何日志）。
        // 软件后端下两者共存正常，故 CAD 开启时默认强制 software（用户已设环境变量时尊重之）。
        // 代价：QML 面板走 CPU 渲染——AprilX 的 QML 都是静态控件，可接受。
        if (!qEnvironmentVariableIsSet("QT_QUICK_BACKEND"))
            qputenv("QT_QUICK_BACKEND", QByteArrayLiteral("software"));
#endif

#if APRILX_WITH_CAD_APPLICATION
        // 产品级初始化（路径/日志/崩溃捕获）与 April 共用同一入口；失败则不创建模块。
        if (productPostAppInit(0, nullptr) != 0)
            return {};
#endif

        auto* parts = new AprX::ModuleParts();

        // ---- 组合：只在这里把具体实现接到端口上（DIP 的落点） ----
        parts->bridge.setDocumentManager(&parts->documents);
        parts->bridge.setCommandInvoker(&parts->commands);
        parts->bridge.setLaserController(&parts->laser);
        parts->bridge.setCadPort(&parts->cadPort);
        parts->sink.setCloseRequestHandler([bridge = &parts->bridge](const QString& id) {
            bridge->closeDocument(id);
        });

        parts->sink.setDocumentManager(&parts->documents);
        parts->sink.setLaserController(&parts->laser);
        parts->sink.setCadPort(&parts->cadPort);
        parts->commands.setSink(&parts->sink);

        // 引擎命令置灰由端口连接态决定：Null 端口恒假（Phase 1），CadCommandPort 建根后为真；
        // 文档/激光/外壳命令不受影响。
        auto* cadPort = &parts->cadPort;
        parts->commands.setStateResolver([cadPort](const QString& commandId, AA::CommandStatus& status) {
            if (!cadPort->isConnected() && AprX::AprilXCommandSink::isCadCommand(commandId))
                status.bEnabled = false;
        });

#if APRILX_WITH_CAD_APPLICATION
        // 组合根的唯一 owner 是 CadUi::Runtime：客户只创建/持有 Runtime，
        // 再从它产出的 Services 取 CAD 能力，不自建或查找进程级组合根。
        parts->cadRuntime.reset(CadUi::createRuntime());
        // 装配 Runtime 并注入真实视口工厂/命令端口；build 成功后由 buildAndWireCad
        // 在真实 Services 上 attach 视口工厂；失败则回退占位面（工厂内部已处理）。
        if (parts->cadRuntime)
            AprX::buildAndWireCad(parts->cadWiring, *parts->cadRuntime, parts->cadPort, parts->cadViewportFactory);
        parts->cadViewportFactory.setDocumentManager(&parts->documents);
        if (parts->cadWiring.built && parts->cadWiring.services)
        {
            auto* docs = &parts->documents;
            CadUi::Services& cadServices = *parts->cadWiring.services;
            CadUi::bindMultiDocumentIdentity(cadServices,
                [docs]() { return docs->activeDocumentId(); },
                [docs](const QString& id) { return docs->containsDocument(id); },
                [docs](const QString& id) { return docs->isThreeD(id); });
            QStringList ids;
            for (auto* s : docs->documents()) if (s) ids.push_back(s->id());
            CadUi::syncMultiDocumentState(cadServices, ids, docs->activeDocumentId(),
                [docs](const QString& id) { return docs->isThreeD(id); });
        }
        {
            // S3 ③：关闭闸门原因经公共窄接口查询，不再取 store->lifecycleHost()。
            auto* sceneAccess = (parts->cadWiring.built && parts->cadWiring.services)
                ? &parts->cadWiring.services->activeSceneAccess() : nullptr;
            parts->bridge.setCloseGuard([sceneAccess](const QString& id) {
                return sceneAccess ? sceneAccess->closeBlockReason(id) : QString();
            });
        }
        parts->cadViewportFactory.setBridge(&parts->bridge);
        if (parts->cadWiring.built && parts->cadRuntime)
            parts->cadPort.attach(*parts->cadRuntime);
        parts->cadPort.setToolCommandHandler([factory = &parts->cadViewportFactory](
            const QString& documentId, const QString& commandId) {
            CadPorts::ICadViewport* viewport = factory->viewportForDocument(documentId);
            return viewport && viewport->setActiveTool(commandId);
        });
        // 文件拖放与导入后处理：拖放经活动文档的场景访问口导入（多文档）；导入成功后
        // 排队适配目标视口并刷新场景绑定（与 April 同一 UX）。
        if (parts->cadRuntime)
        {
            CadUi::Services& services = parts->cadRuntime->services();
            parts->fileDropHandler.setServices(&services);
            const auto syncDropWorkbench = [parts]() {
                const QString activeId = parts->documents.activeDocumentId();
                const bool threeD = !activeId.isEmpty() && parts->documents.isThreeD(activeId);
                parts->fileDropHandler.setCurrentWorkbenchId(
                    threeD ? QStringLiteral("3D") : QStringLiteral("2D"));
            };
            syncDropWorkbench();
            QObject::connect(&parts->documents, &AprX::DocumentManager::activeChanged,
                &parts->fileDropHandler, [syncDropWorkbench](int) { syncDropWorkbench(); });
            QObject::connect(&parts->documents, &AprX::DocumentManager::documentChanged,
                &parts->fileDropHandler, [syncDropWorkbench](const QString&) { syncDropWorkbench(); });
            QObject::connect(&parts->documents, &AprX::DocumentManager::documentCreated,
                &parts->fileDropHandler, [syncDropWorkbench](const QString&) { syncDropWorkbench(); });

            const auto aliveToken = parts->alive;
            const auto schedulePostImport = [parts, aliveToken](const QString& documentId,
                                                                const QString& workbenchId) {
                if (!*aliveToken)
                    return;
                QTimer::singleShot(0, &parts->bridge, [parts, aliveToken, documentId, workbenchId]() {
                    if (!*aliveToken || !parts->documents.containsDocument(documentId))
                        return;
                    // 3D 内容导入到 2D 文档时切换文档维度以展示导入结果（对应 April 切换工作台）。
                    if (!workbenchId.isEmpty())
                    {
                        const bool want3D = workbenchId == QLatin1String("3D");
                        if (want3D != parts->documents.isThreeD(documentId))
                        {
                            parts->documents.setKind(documentId,
                                want3D ? AprX::DocumentKind::ThreeD : AprX::DocumentKind::TwoD);
                        }
                    }
                    if (CadPorts::ICadViewport* viewport = parts->cadViewportFactory.viewportForDocument(documentId))
                        viewport->zoomToSelection();
                    if (parts->documents.activeDocumentId() == documentId)
                        parts->scenePort.refreshActiveContext();
                });
            };
            parts->cadPort.setPostImportCallback(schedulePostImport);

            parts->fileDropHandler.setDocumentImportCallback(
                [parts, schedulePostImport](const QString& filePath, bool isImage, const QPointF& anchorWorld) {
                    CadUi::ImportResult result;
                    if (!parts->cadRuntime)
                    {
                        result.error = QStringLiteral("CAD runtime is unavailable.");
                        return result;
                    }
                    const QString documentId = parts->documents.activeDocumentId();
                    if (documentId.isEmpty())
                    {
                        result.error = QStringLiteral("No active document.");
                        return result;
                    }
                    QString error;
                    QString workbenchId;
                    CadUi::IActiveSceneAccess& access = parts->cadRuntime->services().activeSceneAccess();
                    bool ok = false;
                    if (isImage)
                    {
                        ok = access.importImageAtGuarded(documentId, filePath, anchorWorld.x(), anchorWorld.y(), &error);
                        if (ok)
                            workbenchId = QStringLiteral("2D");
                    }
                    else
                    {
                        ok = access.importFileGuarded(documentId, filePath, &error, &workbenchId);
                    }
                    result.ok = ok;
                    result.error = error;
                    result.workbenchId = workbenchId;
                    if (ok)
                        schedulePostImport(documentId, workbenchId);
                    return result;
                });
        }
        if (parts->cadWiring.built && parts->cadRuntime)
        {
            parts->scenePort.attach(*parts->cadRuntime);
            parts->laserPort.attach(*parts->cadRuntime);
            // 生产加工传输：接 UiCad 的加工作业域，而不是只装配一个空端口。
            parts->laserTransport.attach(parts->cadRuntime->services());
            parts->laserPort.setJobTransport(&parts->laserTransport);
        }
        // 禁止沿用组合根场景的填充回调；首个活动文档 context 就绪后再绑定。
        if (parts->cadWiring.built && parts->cadWiring.services)
            parts->cadWiring.services->activeSceneAccess().unbindFillGeometry();
        QObject::connect(&parts->documents, &AprX::DocumentManager::activeChanged, &parts->scenePort,
            [parts]() {
                if (parts->cadWiring.built && parts->cadWiring.services)
                {
                    auto* docs = &parts->documents;
                    QStringList ids;
                    for (auto* s : docs->documents()) if (s) ids.push_back(s->id());
                    CadUi::syncMultiDocumentState(*parts->cadWiring.services, ids, docs->activeDocumentId(),
                        [docs](const QString& id) { return docs->isThreeD(id); });
                }
                parts->scenePort.refreshActiveContext();
                if (parts->cadWiring.built && parts->cadWiring.services)
                    parts->cadWiring.services->activeSceneAccess().rebindActiveFillGeometry();
                const QString activeId = parts->documents.activeDocumentId();
                if (!activeId.isEmpty() && !parts->documents.isThreeD(activeId))
                    parts->cadViewportFactory.activateDocument(activeId);
            });
        QObject::connect(&parts->documents, &AprX::DocumentManager::documentChanged, &parts->scenePort,
            [parts](const QString& id) {
                if (!parts->cadWiring.built || !parts->cadWiring.services)
                    return;
                auto* docs = &parts->documents;
                QStringList ids;
                for (auto* s : docs->documents()) if (s) ids.push_back(s->id());
                CadUi::syncMultiDocumentState(*parts->cadWiring.services, ids, docs->activeDocumentId(),
                    [docs](const QString& sid) { return docs->isThreeD(sid); });
                if (id == docs->activeDocumentId())
                {
                    parts->cadWiring.services->activeSceneAccess().rebindActiveFillGeometry();
                    parts->scenePort.refreshActiveContext();
                }
            });
        // S3 ③：生命周期回调经公共回调面注册；MultiDocService 内部观察者由其自行保留，
        // 不再手动链式包 previous*。
        parts->lifecycleCallbacks.contextCreated = [parts](const QString& id) {
            if (id == parts->documents.activeDocumentId())
            {
                parts->scenePort.refreshActiveContext();
                if (parts->cadWiring.built && parts->cadWiring.services)
                    parts->cadWiring.services->activeSceneAccess().rebindActiveFillGeometry();
                if (!parts->documents.isThreeD(id))
                    parts->cadViewportFactory.activateDocument(id);
            }
        };
        parts->lifecycleCallbacks.context3DReady = [parts](const QString& id) {
            if (parts->documents.activeDocumentId() == id)
                parts->scenePort.refreshActiveContext();
        };
        parts->lifecycleCallbacks.contextReleasing = [scenePort = &parts->scenePort](const QString&) {
            scenePort->refreshActiveContext();
        };
        parts->lifecycleCallbacks.documentDirtyChanged = [documents = &parts->documents](
            const QString& id, bool dirty) {
            if (AprX::DocumentSession* session = documents->documentById(id))
                session->setDirty(dirty);
        };
        parts->pushLifecycleCallbacks();
#endif
        parts->bridge.setSceneBindingPort(&parts->scenePort);

        parts->viewportFactory.setBridge(&parts->bridge);
        parts->centerView.setDocumentManager(&parts->documents);
#if APRILX_WITH_CAD_APPLICATION
        parts->centerView.setViewportFactory(&parts->cadViewportFactory);
#else
        parts->centerView.setViewportFactory(&parts->viewportFactory);
#endif
        parts->centerView.setBridge(&parts->bridge);
        parts->qmlPanels.setBridge(&parts->bridge);

        QObject::connect(&parts->sink, &AprX::AprilXCommandSink::statusMessage,
            &parts->bridge, &AprX::AprilXBridge::setStatusText);
        QObject::connect(&parts->documents, &AprX::DocumentManager::documentClosed,
            &parts->bridge, [parts](const QString& documentId) {
#if APRILX_WITH_CAD_APPLICATION
                // 先移出公开解析表；视口拆除与算法计数归零后才排队删除 context。
                if (parts->cadRuntime)
                    parts->cadRuntime->services().multiDocument().closeDocument(documentId);
#else
                Q_UNUSED(documentId);
#endif
            });
        QObject::connect(&parts->sink, &AprX::AprilXCommandSink::confirmCloseRequested,
            &parts->bridge, &AprX::AprilXBridge::requestClose);

        // 默认打开一个 2D 文档，使首次启动即进入激光加工工作台而不是空白桌面。
        parts->documents.createDocument(AprX::DocumentKind::TwoD);

        CustomerModule module;
        module.owner = parts;
        module.strId = QStringLiteral("aprilx");
        module.strDisplayName = AprX::customerDisplayName();
        module.displayNameFn = &AprX::customerDisplayName;
        module.strProfilePath = QString::fromUtf8(UI_CUSTOMER_PROFILE);
        module.strStyleSeries = QStringLiteral("aprilx");
        module.centerView = &parts->centerView;
        module.listWidgetFactoriesBind.append({ QStringLiteral("aprilx.qml"), &parts->qmlPanels });
        module.cmdCatalog = &parts->commands;
        module.cmdInvoker = &parts->commands;
        module.cmdState = &parts->commands;
        module.cmdProfileRegistrar = &parts->commands;
        module.runtimeBinding = static_cast<AA::IRuntimeBinding*>(parts);
        module.listDlgFactoriesBind.append(
            { QString::fromLatin1(AA::about::kAboutDlgId), &parts->aboutDialog });
#if APRILX_WITH_CAD_APPLICATION
        module.afterBootstrap = &AprilXAfterBootstrap;
        module.onApplicationShutdown = &AprilXShutdown;
#endif

        {
            QFile profileFile(module.strProfilePath);
            if (profileFile.open(QIODevice::ReadOnly))
                parts->commands.addCommandsFromProfile(profileFile.readAll());
        }

        return module;
    }
}  // namespace AA
