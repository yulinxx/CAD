#pragma once

#include <QAbstractItemModel>
#include <QObject>
#include <QString>
#include <QVariantList>

#include <functional>

#include "UiShell/Contract/Command.h"
#include "laser/LaserJobController.h"
#include "model/IDocumentIdentitySource.h"

class QWidget;

namespace AprX
{
    class DocumentManager;
    class DocumentSession;
    class ICadCommandPort;
    class ISceneBindingPort;

    // QML 门面（BFF）：QML 只能看到这个对象，收窄到“文档 + 命令 + 激光 + 状态”四件事（ISP 落到 QML 侧）。
    // 它只组合抽象（DocumentManager / AA::ICommandInvoker / LaserJobController / ICadCommandPort），
    // 不认识 IShellRuntime、OperationBus 或任何具体视口类（DIP）；外壳通知经 statusMessage 信号单向外抛。
    class AprilXBridge final : public QObject
    {
        Q_OBJECT
        Q_PROPERTY(QAbstractItemModel* documents READ documentsModel NOTIFY documentsModelChanged)
        Q_PROPERTY(int activeDocumentIndex READ activeDocumentIndex NOTIFY activeDocumentChanged)
        Q_PROPERTY(QString activeDocumentId READ activeDocumentId NOTIFY activeDocumentChanged)
        Q_PROPERTY(QString activeTitle READ activeTitle NOTIFY activeDocumentChanged)
        Q_PROPERTY(QString activeKind READ activeKind NOTIFY activeDocumentChanged)
        Q_PROPERTY(bool isThreeD READ isThreeD NOTIFY activeDocumentChanged)
        Q_PROPERTY(bool hasActiveDocument READ hasActiveDocument NOTIFY activeDocumentChanged)
        Q_PROPERTY(QString activeTool READ activeTool NOTIFY activeToolChanged)
        Q_PROPERTY(QString activeFilePath READ activeFilePath NOTIFY activeDocumentChanged)
        Q_PROPERTY(QString statusText READ statusText WRITE setStatusText NOTIFY statusTextChanged)
        Q_PROPERTY(bool isCadConnected READ isCadConnected NOTIFY cadConnectionChanged)
        Q_PROPERTY(bool geometricModelingAvailable READ geometricModelingAvailable CONSTANT)
        Q_PROPERTY(QString pendingCloseId READ pendingCloseId NOTIFY pendingCloseChanged)
        Q_PROPERTY(QString pendingCloseTitle READ pendingCloseTitle NOTIFY pendingCloseChanged)
        Q_PROPERTY(LaserJobController* laser READ laserController CONSTANT)
        Q_PROPERTY(double cursorX READ cursorX NOTIFY cursorChanged)
        Q_PROPERTY(double cursorY READ cursorY NOTIFY cursorChanged)
        Q_PROPERTY(double cursorZ READ cursorZ NOTIFY cursorChanged)
        Q_PROPERTY(bool cursorValid READ cursorValid NOTIFY cursorChanged)
        Q_PROPERTY(QVariantList sceneItems READ sceneItems NOTIFY sceneChanged)
        Q_PROPERTY(QVariantList propertyItems READ propertyItems NOTIFY propertiesChanged)
        Q_PROPERTY(QString selectionSummary READ selectionSummary NOTIFY propertiesChanged)
        Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY propertiesChanged)
        Q_PROPERTY(bool sceneAvailable READ sceneAvailable NOTIFY sceneChanged)
        Q_PROPERTY(int selectedCount READ selectedCount NOTIFY propertiesChanged)
        Q_PROPERTY(QString selectedTypeName READ selectedTypeName NOTIFY propertiesChanged)

    public:
        explicit AprilXBridge(QObject* parent = nullptr);
        ~AprilXBridge() override;

        void setDocumentManager(DocumentManager* manager);
        void setCommandInvoker(AA::ICommandInvoker* invoker) { m_invoker = invoker; }
        void setLaserController(LaserJobController* controller);
        void setCadPort(ICadCommandPort* port);
        void setCloseGuard(std::function<QString(const QString&)> guard) { m_closeGuard = std::move(guard); }
        void setSceneBindingPort(ISceneBindingPort* port);

        QAbstractItemModel* documentsModel() const;
        int activeDocumentIndex() const;
        QString activeDocumentId() const;
        QString activeTitle() const;
        QString activeKind() const;
        bool isThreeD() const;
        bool hasActiveDocument() const;
        QString activeTool() const;
        QString activeFilePath() const;
        const QString& statusText() const { return m_statusText; }
        bool isCadConnected() const;
        bool geometricModelingAvailable() const;
        const QString& pendingCloseId() const { return m_pendingCloseId; }
        QString pendingCloseTitle() const;
        LaserJobController* laserController() const { return m_laser; }
        double cursorX() const { return m_cursorX; }
        double cursorY() const { return m_cursorY; }
        double cursorZ() const { return m_cursorZ; }
        bool cursorValid() const { return m_cursorValid; }
        QVariantList sceneItems() const { return m_sceneItems; }
        QVariantList propertyItems() const { return m_propertyItems; }
        QString selectionSummary() const { return m_selectionSummary; }
        bool hasSelection() const { return m_selectedCount > 0; }
        bool sceneAvailable() const;
        int selectedCount() const { return m_selectedCount; }
        const QString& selectedTypeName() const { return m_selectedTypeName; }

        void setStatusText(const QString& text);

    public slots:
        void dispatchCommand(const QString& commandId);
        bool newDocument(const QString& kind);
        bool closeDocument(const QString& documentId);
        // 主窗口关闭前逐文档检查；返回 false 表示存在需确认或暂不能关闭的文档。
        bool prepareApplicationClose();
        // 文档确认阶段已结束、组合层正在等待视口/算法释放时为 true。
        bool isApplicationCloseConfirmed() const { return m_applicationShutdownStarted; }
        // 场景域已完成释放，下一次主窗口 Close 必须放行，不能再次进入退出编排。
        bool applicationCloseAllowed() const { return m_applicationCloseAllowed; }
        void completeApplicationClose();
        // 退出在逐个关闭会话时遇到新的脏确认而暂停；保留 pendingCloseId 给用户继续确认。
        void suspendApplicationClose();
        void confirmClose();
        void cancelClose();
        void requestClose(const QString& documentId);
        bool activateDocument(const QString& documentId);
        bool activateIndex(int index);
        bool switchActiveKind(const QString& kind);
        bool renameActiveDocument(const QString& title);
        bool renameDocument(const QString& documentId, const QString& title);
        void setActiveTool(const QString& toolId);
        void setCursorPosition(double x, double y, double z, bool valid);
        void refreshScene();
        void selectSceneItem(const QString& id, bool additive = false);
        void setSceneItemVisible(const QString& id, bool visible);
        void setSceneItemLocked(const QString& id, bool locked);
        void renameSceneItem(const QString& id, const QString& name);
        bool setPropertyValue(const QString& name, const QVariant& value);

    signals:
        void documentsModelChanged();
        void activeDocumentChanged();
        void activeToolChanged();
        void statusTextChanged();
        void statusMessage(const QString& text);   // 外抛给组合根 -> IShellRuntime::showMessage
        void cadConnectionChanged();
        void pendingCloseChanged();
        // 退出确认完成后由组合层重新发起主窗口关闭，避免桥接依赖 QtWidgets。
        void applicationCloseConfirmed();
        void cursorChanged();
        void sceneChanged();
        void propertiesChanged();

    private:
        DocumentSession* activeSession() const;
        void refreshFromManager();
        void refreshSceneSnapshot();

        DocumentManager* m_documents = nullptr;
        AA::ICommandInvoker* m_invoker = nullptr;
        LaserJobController* m_laser = nullptr;
        ICadCommandPort* m_cadPort = nullptr;
        std::function<QString(const QString&)> m_closeGuard;
        ISceneBindingPort* m_scenePort = nullptr;
        QVariantList m_sceneItems;
        QVariantList m_propertyItems;
        QString m_selectionSummary;
        int m_selectedCount = 0;
        QString m_selectedTypeName;
        QString m_statusText = QStringLiteral("Ready");
        QString m_lastActiveTool;
        QString m_pendingCloseId;
        bool m_applicationClosePending = false;
        bool m_applicationShutdownStarted = false;
        bool m_applicationCloseAllowed = false;
        double m_cursorX = 0.0;
        double m_cursorY = 0.0;
        double m_cursorZ = 0.0;
        bool m_cursorValid = false;
    };
}  // namespace AprX
