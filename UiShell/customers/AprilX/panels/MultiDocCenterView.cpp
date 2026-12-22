#include "MultiDocCenterView.h"

#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWidget>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "bridge/AprilXBridge.h"
#include "model/DocumentManager.h"
#include "model/DocumentSession.h"
#include "ports/IDocumentViewportFactory.h"
#include "qml/QmlTheme.h"

namespace AprX
{
    MultiDocCenterWidget::MultiDocCenterWidget(DocumentManager* documents,
                                               IDocumentViewportFactory* viewportFactory,
                                               AprilXBridge* bridge,
                                               const QString& themeId,
                                               QWidget* parent)
        : QWidget(parent)
        , m_documents(documents)
        , m_viewportFactory(viewportFactory)
        , m_themeId(themeId)
    {
        setObjectName(QStringLiteral("aprilx.center"));
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto* tabs = new QQuickWidget(this);
        tabs->setObjectName(QStringLiteral("aprilx.center.tabs"));
        tabs->setResizeMode(QQuickWidget::SizeRootObjectToView);
        tabs->setFixedHeight(38);
        if (QQmlContext* ctx = tabs->rootContext())
        {
            ctx->setContextProperty(QStringLiteral("aprilx"), bridge);
            ctx->setContextProperty(QStringLiteral("msTheme"), AprX::effectiveThemeId(themeId));
        }
        tabs->setSource(QUrl(QStringLiteral("qrc:/AprilX/qml/DocumentTabs.qml")));
        layout->addWidget(tabs);

        m_stack = new QStackedWidget(this);
        m_stack->setObjectName(QStringLiteral("aprilx.center.stack"));
        layout->addWidget(m_stack, 1);

        m_emptyPage = new QQuickWidget(m_stack);
        m_emptyPage->setObjectName(QStringLiteral("aprilx.center.empty"));
        static_cast<QQuickWidget*>(m_emptyPage)->setResizeMode(QQuickWidget::SizeRootObjectToView);
        if (QQmlContext* ctx = static_cast<QQuickWidget*>(m_emptyPage)->rootContext())
        {
            ctx->setContextProperty(QStringLiteral("aprilx"), bridge);
            ctx->setContextProperty(QStringLiteral("msTheme"), AprX::effectiveThemeId(themeId));
        }
        static_cast<QQuickWidget*>(m_emptyPage)->setSource(
            QUrl(QStringLiteral("qrc:/AprilX/qml/EmptyWorkspace.qml")));
        m_stack->addWidget(m_emptyPage);

        if (!m_documents)
            return;
        syncAllPages();
        syncActivePage();

        connect(m_documents, &DocumentManager::documentCreated, this,
            [this](const QString& id) {
                if (DocumentSession* session = m_documents->documentById(id))
                    createPage(session);
                syncActivePage();
            });
        connect(m_documents, &DocumentManager::documentClosed, this,
            [this](const QString& id) {
                destroyPage(id);
                syncActivePage();
            });
        connect(m_documents, &DocumentManager::activeChanged, this,
            [this](int) { syncActivePage(); });
        connect(m_documents, &DocumentManager::documentChanged, this,
            [this](const QString& id) {
                DocumentSession* session = m_documents->documentById(id);
                if (!session)
                    return;
                // 维度变化 => 视口形态失效，必须重建；其余变化只刷新占位面属性。
                if (m_pageKinds.value(id) != session->kindText())
                    recreatePage(session);
                else
                    updatePlaceholderProps(session);
            });
    }

    MultiDocCenterWidget::~MultiDocCenterWidget()
    {
        // 按映射逐个销毁视口（与工厂的 destroy 语义一致），再让 Qt 父子关系收尾其余控件。
        for (auto it = m_pages.begin(); it != m_pages.end(); ++it)
        {
            if (m_viewportFactory)
                m_viewportFactory->destroyViewport(it.key(), it.value());
            else
                delete it.value();
        }
        m_pages.clear();
        m_pageKinds.clear();
    }

    void MultiDocCenterWidget::setHostContext(const AA::HostContext& context)
    {
        if (context.strThemeId == m_themeId)
            return;
        m_themeId = context.strThemeId;
        applyThemeToQuickWidgets();
    }

    void MultiDocCenterWidget::applyThemeToQuickWidgets()
    {
        // msTheme 是 QML 侧 Theme.qml 的唯一输入：重设上下文属性会驱动所有
        // 依赖它的颜色绑定（标签条、空页、各文档视口占位面）。
        const QList<QQuickWidget*> quickWidgets = findChildren<QQuickWidget*>();
        for (QQuickWidget* quick : quickWidgets)
        {
            if (QQmlContext* ctx = quick->rootContext())
                ctx->setContextProperty(QStringLiteral("msTheme"), AprX::effectiveThemeId(m_themeId));
        }
    }

    QWidget* MultiDocCenterWidget::createPage(DocumentSession* session)
    {
        if (!session || m_pages.contains(session->id()))
            return m_pages.value(session->id());
        QWidget* page = m_viewportFactory
            ? m_viewportFactory->createViewport(session, m_stack)
            : new QWidget(m_stack);
        page->setObjectName(QStringLiteral("aprilx.page.%1").arg(session->id()));
        // 工厂用创建时的主题 id 初始化 QML；若期间皮肤已切换，这里以中心视图的
        // 当前主题覆盖，保证新打开的文档页与其它页一致。
        if (auto* quick = qobject_cast<QQuickWidget*>(page))
        {
            if (QQmlContext* ctx = quick->rootContext())
                ctx->setContextProperty(QStringLiteral("msTheme"), AprX::effectiveThemeId(m_themeId));
        }
        m_pages.insert(session->id(), page);
        m_pageKinds.insert(session->id(), session->kindText());
        m_stack->addWidget(page);
        return page;
    }

    void MultiDocCenterWidget::destroyPage(const QString& documentId)
    {
        QWidget* page = m_pages.take(documentId);
        m_pageKinds.remove(documentId);
        if (!page)
            return;
        m_stack->removeWidget(page);
        // 关闭信号到达时会话可能已移除，因此只能按稳定的 documentId 拆视口。
        if (m_viewportFactory)
            m_viewportFactory->destroyViewport(documentId, page);
        else
            delete page;
    }

    void MultiDocCenterWidget::recreatePage(DocumentSession* session)
    {
        // 页序由文档模型决定，堆叠顺序只服务于按指针切换当前页，故重建后追加末尾即可。
        destroyPage(session->id());
        createPage(session);
        syncActivePage();
    }

    void MultiDocCenterWidget::syncAllPages()
    {
        for (DocumentSession* session : m_documents->documents())
            createPage(session);
    }

    void MultiDocCenterWidget::syncActivePage()
    {
        if (!m_documents || m_documents->activeIndex() < 0)
        {
            m_stack->setCurrentWidget(m_emptyPage);
            return;
        }
        DocumentSession* active = m_documents->activeDocument();
        QWidget* page = active ? m_pages.value(active->id()) : nullptr;
        m_stack->setCurrentWidget(page ? page : m_emptyPage);
    }

    void MultiDocCenterWidget::updatePlaceholderProps(DocumentSession* session)
    {
        QWidget* page = m_pages.value(session->id());
        auto* quick = qobject_cast<QQuickWidget*>(page);
        if (!quick || !quick->rootObject())
            return;
        quick->rootObject()->setProperty("docTitle", session->displayTitle());
        quick->rootObject()->setProperty("docKind", session->kindText());
        quick->rootObject()->setProperty("docDirty", session->dirty());
    }

    MultiDocCenterViewProvider::~MultiDocCenterViewProvider()
    {
        for (QWidget* widget : m_created)
        {
            if (widget)
                delete widget;
        }
        m_created.clear();
    }

    QWidget* MultiDocCenterViewProvider::createCenterView(QWidget* parent)
    {
        auto* widget = new MultiDocCenterWidget(m_documents, m_viewportFactory, m_bridge, m_themeId, parent);
        m_created.append(widget);
        return widget;
    }
}  // namespace AprX
