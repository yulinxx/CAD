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
    bool isAvailable() const override { return true; }

    SceneTreeModel3D buildModel() const override
    {
        SceneTreeNode3D node;
        node.id = QStringLiteral("mesh-1");
        node.displayName = QStringLiteral("Body");
        node.typeName = QStringLiteral("Mesh");

        SceneTreeModel3D model;
        model.nodes.append(node);
        model.totalCount = 1;
        return model;
    }

    void setVisible(CadUi::EntityId, bool) override { ++setVisibleCalls; }

    SceneTreeNode3D buildNode(CadUi::EntityId) const override { return {}; }
    std::uint64_t structureRevision() const override { return 0; }
    std::uint64_t currentRevision() const override { return 0; }
    std::size_t entityCount() const override { return 1; }
    bool hasEntity(CadUi::EntityId) const override { return true; }
    bool readChanges(std::uint64_t, CadUi::SceneTreeChangeSet3D&) const override { return false; }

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

private:
    CadUi::NullServices m_null;
    std::unique_ptr<CadUi::ISceneTree2D> m_tree2D;
    std::unique_ptr<CadUi::ISceneTreeEvents2D> m_events2D;
    std::unique_ptr<CadUi::ISceneTree3D> m_tree3D;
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

QTEST_MAIN(TstSceneTreeSource)
#include "tstSceneTreeSource.moc"
