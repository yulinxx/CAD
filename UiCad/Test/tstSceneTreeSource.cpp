#include <QtTest>

#include <QTreeView>

#include <memory>

#include "UiCad/Client/SceneTreeDataSource.h"
#include "UiCad/Kit/SceneTreePanel.h"
#include "UiCad/Ports/EntityId.h"
#include "UiCad/SceneTree.h"
#include "Services/NullServices.h"

namespace
{
class FakeSubscription final : public CadUi::ISceneTreeSubscription
{
};

class FakeTree2D final : public CadUi::ISceneTree2D
{
public:
    bool isAvailable() const override { return true; }
    std::uint64_t topologyRevision() const override { return 1; }
    std::uint64_t structureRevision() const override { return 1; }
    std::size_t entityCount() const override { return 1; }
    bool hasEntity(CadUi::EntityId) const override { return true; }

    SceneTreeTopology2D buildTopology() const override
    {
        SceneTreeTopology2D topology;
        topology.topLevel.append(SceneTreeRow2D{ 1, false });
        return topology;
    }

    SceneTreeRowMeta2D rowMeta(const SceneTreeRow2D&) const override
    {
        SceneTreeRowMeta2D meta;
        meta.displayName = QStringLiteral("Entity-1");
        meta.typeName = QStringLiteral("Line");
        meta.visible = true;
        return meta;
    }

    QVector<SceneTreeRow2D> groupMembers(CadUi::EntityId) const override { return {}; }

    void setVisible(CadUi::EntityId, bool) override { ++setVisibleCalls; }

    int setVisibleCalls = 0;
};

class FakeEvents2D final : public CadUi::ISceneTreeEvents2D
{
public:
    std::unique_ptr<CadUi::ISceneTreeSubscription> subscribeChanged(std::function<void()> handler) override
    {
        if (!handler)
            return nullptr;
        ++subscribeCalls;
        return std::make_unique<FakeSubscription>();
    }

    int subscribeCalls = 0;
};

class FakeTree3D final : public CadUi::ISceneTree3D
{
public:
    FakeTree3D()
    {
        SceneTreeNode3D node;
        node.id = QStringLiteral("1");
        node.displayName = QStringLiteral("Body");
        node.typeName = QStringLiteral("Mesh");
        nodes.insert(1, node);
    }

    bool isAvailable() const override { return true; }

    SceneTreeModel3D buildModel() const override
    {
        SceneTreeModel3D model;
        for (const auto& node : nodes)
            model.nodes.append(node);
        model.totalCount = model.nodes.size();
        return model;
    }

    SceneTreeNode3D buildNode(CadUi::EntityId id) const override
    {
        return nodes.value(static_cast<qint64>(id));
    }

    std::uint64_t structureRevision() const override { return structureRevisionValue; }
    std::uint64_t currentRevision() const override { return cursor; }
    std::size_t entityCount() const override { return static_cast<std::size_t>(entityCountValue); }
    bool hasEntity(CadUi::EntityId id) const override { return nodes.contains(static_cast<qint64>(id)); }

    bool readChanges(std::uint64_t from, CadUi::SceneTreeChangeSet3D& output) const override
    {
        if (readChangesFails)
            return false;
        output.fromRevision = from;
        output.toRevision = cursor;
        output.changes = pendingChanges;
        return true;
    }

    void setVisible(CadUi::EntityId, bool) override { ++setVisibleCalls; }

    QMap<qint64, SceneTreeNode3D> nodes;
    QVector<CadUi::SceneTreeChange3D> pendingChanges;
    bool readChangesFails = false;
    std::uint64_t structureRevisionValue = 0;
    std::uint64_t cursor = 0;
    int entityCountValue = 1;
    int setVisibleCalls = 0;
};

class FakeEvents3D final : public CadUi::ISceneTreeEvents3D
{
public:
    std::unique_ptr<CadUi::ISceneTreeSubscription> subscribeChanged(std::function<void()> handler) override
    {
        if (!handler)
            return nullptr;
        ++subscribeCalls;
        return std::make_unique<FakeSubscription>();
    }

    int subscribeCalls = 0;
};

class FakeServices final : public CadUi::Services
{
public:
    FakeServices()
        : m_tree2D(std::make_unique<FakeTree2D>())
        , m_events2D(std::make_unique<FakeEvents2D>())
        , m_tree3D(std::make_unique<FakeTree3D>())
        , m_events3D(std::make_unique<FakeEvents3D>())
    {
    }

    CadUi::IDocumentService& documents() override { return m_null.documents(); }
    ISelectionService& selection() override { return m_null.selection(); }
    CadUi::IPropertyTarget& properties() override { return m_null.properties(); }
    CadUi::IEditHistory& history() override { return m_null.history(); }
    CadUi::IImportExport& files() override { return m_null.files(); }
    CadUi::IViewService& view() override { return m_null.view(); }
    CadUi::ISafetyService& safety() override { return m_null.safety(); }
    CadUi::ILaserJobService* laserJobs() override { return m_null.laserJobs(); }
    CadUi::IKitFactory& kit() override { return m_null.kit(); }
    AA::ICommandCatalog& commandCatalog() override { return m_null.commandCatalog(); }
    AA::ICommandInvoker& commandInvoker() override { return m_null.commandInvoker(); }
    AA::ICommandState& commandState() override { return m_null.commandState(); }
    CadUi::ICommandExecutor& commandExecutor() override { return m_null.commandExecutor(); }
    CadUi::ILayerService& layers() override { return m_null.layers(); }
    CadUi::ISelectionEvents& selectionEvents() override { return m_null.selectionEvents(); }
    CadUi::IAlgorithmHost& algorithms() override { return m_null.algorithms(); }
    CadUi::IMultiDocumentHost& multiDocument() override { return m_null.multiDocument(); }
    CadUi::ISceneBinding& sceneBinding() override { return m_null.sceneBinding(); }
    CadUi::ISceneTree2D& sceneTree2D() override { return *m_tree2D; }
    CadUi::ISceneTreeEvents2D& sceneTreeEvents2D() override { return *m_events2D; }
    CadUi::ISceneTree3D& sceneTree3D() override { return *m_tree3D; }
    CadUi::ISceneTreeEvents3D& sceneTreeEvents3D() override { return *m_events3D; }
    FakeTree3D& tree3D() { return *m_tree3D; }

private:
    CadUi::NullServices m_null;
    std::unique_ptr<CadUi::ISceneTree2D> m_tree2D;
    std::unique_ptr<CadUi::ISceneTreeEvents2D> m_events2D;
    std::unique_ptr<FakeTree3D> m_tree3D;
    std::unique_ptr<CadUi::ISceneTreeEvents3D> m_events3D;
};
}  // namespace

class TstSceneTreeSource : public QObject
{
    Q_OBJECT
private slots:
    void nullServicesExposeEmptySceneTrees();
    void sourcesRefreshPanelsFromDomainModels();
    void deadCallbackGuardReturnsEmptyMeta();
    void subscriptionsAreRaiiHandles();
    void threeDIncrementalAppliesChanges();
    void threeDIncrementalFallsBackToFullRefresh();
};

void TstSceneTreeSource::nullServicesExposeEmptySceneTrees()
{
    CadUi::NullServices services;
    QVERIFY(!services.sceneTree2D().isAvailable());
    QVERIFY(services.sceneTree2D().buildTopology().topLevel.isEmpty());
    QVERIFY(services.sceneTree2D().entityCount() == 0);
    QVERIFY(!services.sceneTreeEvents2D().subscribeChanged([] {}));
#if BUILD_UI3D
    QVERIFY(!services.sceneTree3D().isAvailable());
    QVERIFY(services.sceneTree3D().buildModel().nodes.isEmpty());
    QVERIFY(!services.sceneTreeEvents3D().subscribeChanged([] {}));
#endif
}

void TstSceneTreeSource::sourcesRefreshPanelsFromDomainModels()
{
    FakeServices services;
    auto source2D = CadUi::makeSceneTreeDataSource2D(services);
    QVERIFY(source2D);
    QVERIFY(source2D->isValid());

    CadUi::SceneTreePanel panel;
    source2D->refresh(panel);
    auto* view = panel.findChild<QTreeView*>();
    QVERIFY(view);
    QVERIFY(view->model());
    QCOMPARE(view->model()->rowCount(), 1);
    QCOMPARE(view->model()->index(0, 1).data().toString(), QStringLiteral("Entity-1"));

#if BUILD_UI3D
    auto source3D = CadUi::makeSceneTreeDataSource3D(services);
    QVERIFY(source3D);
    QVERIFY(source3D->isValid());
    source3D->refresh(panel);
    QVERIFY(panel.mode() == CadUi::SceneTreePanel::Mode::Mode3D);
    QCOMPARE(view->model()->rowCount(), 1);
#endif
}

void TstSceneTreeSource::deadCallbackGuardReturnsEmptyMeta()
{
    FakeServices services;
    auto source2D = CadUi::makeSceneTreeDataSource2D(services);
    QVERIFY(source2D);

    CadUi::SceneTreePanel panel;
    auto alive = std::make_shared<bool>(true);
    source2D->refreshGuarded(panel, [alive]() { return *alive; });
    auto* view = panel.findChild<QTreeView*>();
    QVERIFY(view && view->model());
    QCOMPARE(view->model()->rowCount(), 1);
    QCOMPARE(view->model()->index(0, 1).data().toString(), QStringLiteral("Entity-1"));

    *alive = false;
    QCOMPARE(view->model()->rowCount(), 1);
    QVERIFY(view->model()->index(0, 1).data().toString().isEmpty());
    QVERIFY(view->model()->index(0, 2).data().toString().isEmpty());
}

void TstSceneTreeSource::subscriptionsAreRaiiHandles()
{
    FakeServices services;
    auto sub = services.sceneTreeEvents2D().subscribeChanged([] {});
    QVERIFY(sub);
    sub.reset();
    QVERIFY(!services.sceneTreeEvents2D().subscribeChanged({}));
}

void TstSceneTreeSource::threeDIncrementalAppliesChanges()
{
    FakeServices services;
    auto source3D = CadUi::makeSceneTreeDataSource3D(services);
    QVERIFY(source3D);
    CadUi::SceneTreePanel panel;
    source3D->refresh(panel);
    auto* view = panel.findChild<QTreeView*>();
    QVERIFY(view && view->model());
    QCOMPARE(view->model()->rowCount(), 1);

    // Updated：行内容更新（含选择/显隐/几何等并集 kind）
    services.tree3D().nodes[1].displayName = QStringLiteral("Renamed");
    services.tree3D().pendingChanges = { { 1, CadUi::SceneTreeChangeType3D::Updated } };
    QVERIFY(source3D->applyIncremental(panel));
    QCOMPARE(view->model()->index(0, 1).data().toString(), QStringLiteral("Renamed"));

    // Added：追加行
    SceneTreeNode3D second;
    second.id = QStringLiteral("2");
    second.displayName = QStringLiteral("Second");
    second.typeName = QStringLiteral("Mesh");
    services.tree3D().nodes.insert(2, second);
    services.tree3D().entityCountValue = 2;
    services.tree3D().pendingChanges = { { 2, CadUi::SceneTreeChangeType3D::Added } };
    QVERIFY(source3D->applyIncremental(panel));
    QCOMPARE(view->model()->rowCount(), 2);

    // Removed：删除行
    services.tree3D().nodes.remove(1);
    services.tree3D().entityCountValue = 1;
    services.tree3D().pendingChanges = { { 1, CadUi::SceneTreeChangeType3D::Removed } };
    QVERIFY(source3D->applyIncremental(panel));
    QCOMPARE(view->model()->rowCount(), 1);
}

void TstSceneTreeSource::threeDIncrementalFallsBackToFullRefresh()
{
    FakeServices services;
    auto source3D = CadUi::makeSceneTreeDataSource3D(services);
    QVERIFY(source3D);
    CadUi::SceneTreePanel panel;
    source3D->refresh(panel);

    // cursor 过旧/场景重置：读变更失败 → 必须全量
    services.tree3D().readChangesFails = true;
    QVERIFY(!source3D->applyIncremental(panel));
    services.tree3D().readChangesFails = false;

    // 空变更集但场景计数不一致 → 全量
    services.tree3D().entityCountValue = 5;
    QVERIFY(!source3D->applyIncremental(panel));

    // 变更集与场景不一致（Added 的实体不存在）→ 全量
    services.tree3D().entityCountValue = 1;
    services.tree3D().pendingChanges = { { 99, CadUi::SceneTreeChangeType3D::Added } };
    QVERIFY(!source3D->applyIncremental(panel));
}

QTEST_MAIN(TstSceneTreeSource)
#include "tstSceneTreeSource.moc"
