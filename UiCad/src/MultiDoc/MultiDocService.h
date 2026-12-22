#pragma once

#include "UiCad/ActiveSceneAccess.h"
#include "UiCad/MultiDocument.h"
#include "UiCad/Commands.h"
#include "DocumentSceneStore.h"

#include <QHash>
#include <QPointer>
#include <QStringList>

#include <functional>
#include <memory>
#include <vector>

class ApplicationCompositionRoot;
class QWidget;

namespace CadPorts
{
class ICadViewport;
class DefaultViewportFactory;
} // namespace CadPorts

namespace AA
{
class IResultApplier;
} // namespace AA

namespace CadUi
{
class IAlgorithmHost;
// S2：多文档宿主 + 场景绑定的真实实现（内部持有 DocumentSceneStore）。
// 目标：替换 CadServices 中的空壳，使 Services::multiDocument()/sceneBinding() 可用。
class MultiDocService final : public IMultiDocumentHost, public ISceneBinding, public IActiveSceneAccess
{
public:
    explicit MultiDocService(ApplicationCompositionRoot& root);
    ~MultiDocService() override;

    // 内部：RTTI 跨目标不稳定时的受控识别。
    static MultiDocService* from(IMultiDocumentHost& host);
    static const MultiDocService* from(const IMultiDocumentHost& host);

    MultiDocService(const MultiDocService&) = delete;
    MultiDocService& operator=(const MultiDocService&) = delete;

    // IMultiDocumentHost
    QString createDocument() override;
    bool closeDocument(const QString& documentId) override;
    QStringList documentIds() const override;
    QString activeDocumentId() const override;
    bool activateDocument(const QString& documentId) override;
    bool isThreeD(const QString& documentId) const override;
    bool setThreeD(const QString& documentId, bool threeD) override;
    QWidget* createViewport(const QString& documentId, QWidget* parent,
                            const DocumentViewportCallbacks& callbacks) override;
    void destroyViewport(const QString& documentId, QWidget* viewport) override;
    CadPorts::ICadViewport* viewportForDocument(const QString& documentId) const override;
    void activateViewport(const QString& documentId) override;
    bool importFile(const QString& documentId, const QString& path, QString* error) override;
    void exportFile(const QString& documentId, const DocumentExportRequest& request,
                    std::function<void(bool, const QString&)> completion) override;
    CadCommandResult executeCommand(const QString& documentId, const QString& commandId,
                                    const QVariantMap& params) override;
    void setLifecycleCallbacks(DocumentLifecycleCallbacks callbacks) override;

    // IActiveSceneAccess
    bool importFileGuarded(const QString& documentId, const QString& path, QString* error) override;
    bool importFileGuarded(const QString& documentId, const QString& path,
                           QString* error, QString* workbenchId) override;
    bool withActiveScene2D(const ActiveSceneOp& op, QString* error) override;
    bool importImageAtGuarded(const QString& documentId, const QString& path,
                              double worldX, double worldY, QString* error) override;
    // S3 ③：生命周期/场景维护窄操作（客户不再直挂 store）。
    void rebindActiveFillGeometry() override;
    void unbindFillGeometry() override;
    QString closeBlockReason(const QString& documentId) const override;
    void beginShutdown() override;

    // 4g 批 0：目标文档 2D 场景当前修订号；文档不存在/无场景返回 ~0。
    // 供根级算法服务按 documentId 做 Stale 校验（不进公共契约，UiCad 内部使用）。
    quint64 documentRevision2D(const QString& documentId) const;

    // 4g 批 6：按文档维度返回场景修订号（3D 文档取 3D 场景）。
    quint64 documentRevision(const QString& documentId) const;

    // 4g 批 0：按文档的 2D 落库 applier；文档不存在返回 nullptr。
    AA::IResultApplier* documentApplier2D(const QString& documentId) const;

    // 算法忙标记：任务期间计入文档生命周期；文档关闭中 begin 返回 false。
    bool beginDocumentAlgorithmTask(const QString& documentId);
    void endDocumentAlgorithmTask(const QString& documentId);

    // 4g：按文档的阵列落库 applier；文档不存在返回 nullptr。
    AA::IResultApplier* documentArrayApplier2D(const QString& documentId) const;

    // 4g 批 4：目标文档的填充服务（场景编辑/图层/图层编辑）；文档不存在返回 false。
    bool documentFillServices(const QString& documentId, SceneEditService*& edit,
        LayerManager*& layers, LayerEditService*& layerEdit) const;

    // 4g 批 0：把算法宿主注入 DocumentSharedServices，供逐文档操作绑定提交到新服务。
    void setAlgorithmHost(IAlgorithmHost* host);

    // ISceneBinding
    void setChangeHandler(ChangeHandler handler) override;
    void refresh() override;
    QVariantList sceneItems(const QString& documentId) const override;
    QVariantList propertyItems(const QString& documentId) const override;
    int selectedCount(const QString& documentId) const override;
    QString selectionSummary(const QString& documentId) const override;
    bool select(const QString& documentId, const QString& entityId, bool additive) override;
    bool setVisible(const QString& documentId, const QString& entityId, bool visible) override;
    bool setLocked(const QString& documentId, const QString& entityId, bool locked) override;
    bool rename(const QString& documentId, const QString& entityId, const QString& name) override;
    bool setProperty(const QString& documentId, const QString& name, const QVariant& value) override;

    DocumentSceneStore& store() { return m_store; }
    const DocumentSceneStore& store() const { return m_store; }

    // AprilX 组合层受控接线入口（内部）：复用外部身份源/激活态，不暴露到 public Services。
    void bindIdentitySource(const IDocumentIdentitySource* identity);
    void bindIdentityCallbacks(std::function<QString()> activeId,
                               std::function<bool(const QString&)> contains,
                               std::function<bool(const QString&)> isThreeD);
    void syncDocumentIds(const QStringList& ids);
    void setActiveDocumentId(const QString& documentId);
    void setDocumentThreeD(const QString& documentId, bool threeD);

    // 内部域（加工作业/预览）按文档 id 解析该文档的场景上下文。
    DocumentSceneContext* resolveContext(const QString& documentId) const;

private:
    struct ViewportEntry
    {
        std::unique_ptr<CadPorts::DefaultViewportFactory> factory;
        std::unique_ptr<CadPorts::ICadViewport> viewport;
        QPointer<QWidget> widget;
    };

    class IdentitySource;
    struct SceneObserver2D;
    struct SceneObserver3D;
    DocumentSceneContext* resolveContext(const QString& documentId, bool wantThreeD) const;
    void ensureSharedServices();
    void notifyChanged();
    void bindObservers(const QString& documentId);
    void unbindObservers(const QString& documentId);

    ApplicationCompositionRoot& m_root;
    std::unique_ptr<IdentitySource> m_identity;
    std::unique_ptr<IDocumentIdentitySource> m_externalIdentity;
    DocumentSceneStore m_store;
    DocumentLifecycleCallbacks m_lifecycleCallbacks;
    ChangeHandler m_changeHandler;
    QStringList m_documentIds;
    QString m_activeDocumentId;
    QHash<QString, bool> m_threeDById;
    std::unordered_map<QString, std::unique_ptr<ViewportEntry>> m_viewports;
    std::unordered_map<QString, std::unique_ptr<SceneObserver2D>> m_sceneObservers2D;
    std::unordered_map<QString, std::unique_ptr<SceneObserver3D>> m_sceneObservers3D;
    int m_nextId = 1;
    bool m_sharedReady = false;
};
} // namespace CadUi
