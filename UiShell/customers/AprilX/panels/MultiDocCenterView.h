#pragma once

#include <QHash>
#include <QList>
#include <QPointer>
#include <QWidget>

#include "UiShell/Contract/WidgetFactory.h"
#include "UiShell/Contract/HostContext.h"

class QStackedWidget;

namespace AprX
{
    class AprilXBridge;
    class DocumentManager;
    class DocumentSession;
    class IDocumentViewportFactory;

    // 多文档中心视图的外壳控件：标签条（QML）+ QStackedWidget（每文档一个视口槽）。
    // 只按 DocumentManager 的信号增删/切换页，视口内容由 IDocumentViewportFactory 提供，
    // 因此 Phase 2 换真实渲染视口时本类不变（OCP）；文档增删时旧视口先销毁，避免悬空回调。
    class MultiDocCenterWidget final : public QWidget, public AA::IHostContextAware
    {
        Q_OBJECT
    public:
        MultiDocCenterWidget(DocumentManager* documents,
                             IDocumentViewportFactory* viewportFactory,
                             AprilXBridge* bridge,
                             const QString& themeId,
                             QWidget* parent = nullptr);
        ~MultiDocCenterWidget() override;

        /// 皮肤切换：把新的 msTheme 推给本控件下所有 QML 子视图（标签条/空页/视口槽）。
        void setHostContext(const AA::HostContext& context) override;

    private:
        QWidget* createPage(DocumentSession* session);
        void destroyPage(const QString& documentId);
        void recreatePage(DocumentSession* session);
        void syncActivePage();
        void syncAllPages();
        void updatePlaceholderProps(DocumentSession* session);
        void applyThemeToQuickWidgets();

        DocumentManager* m_documents = nullptr;
        IDocumentViewportFactory* m_viewportFactory = nullptr;
        QStackedWidget* m_stack = nullptr;
        QWidget* m_emptyPage = nullptr;
        QHash<QString, QWidget*> m_pages;       // docId -> viewport widget
        QHash<QString, QString> m_pageKinds;    // docId -> kind at creation
        QString m_themeId = QStringLiteral("light");
    };

    // AA::ICenterViewProvider 实现：每次向外壳交付一个全新的 MultiDocCenterWidget，
    // 其内容完全由 DocumentManager 当前状态同步重建（外壳 refreshCenterView 后不丢文档）。
    class MultiDocCenterViewProvider final : public AA::ICenterViewProvider
    {
    public:
        ~MultiDocCenterViewProvider() override;
        void setDocumentManager(DocumentManager* manager) { m_documents = manager; }
        void setViewportFactory(IDocumentViewportFactory* factory) { m_viewportFactory = factory; }
        void setBridge(AprilXBridge* bridge) { m_bridge = bridge; }
        void setThemeId(const QString& themeId) { m_themeId = themeId; }

        QWidget* createCenterView(QWidget* parent) override;

    private:
        DocumentManager* m_documents = nullptr;
        IDocumentViewportFactory* m_viewportFactory = nullptr;
        AprilXBridge* m_bridge = nullptr;
        QString m_themeId = QStringLiteral("light");
        // 已交付给外壳的中心控件（外壳侧用 QPointer 记录）：本提供者先于
        // 文档管理器/视口工厂销毁，须在析构时先删控件并解绑，避免控件回调悬空服务。
        QList<QPointer<QWidget>> m_created;
    };
}  // namespace AprX
