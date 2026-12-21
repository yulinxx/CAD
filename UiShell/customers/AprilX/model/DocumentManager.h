#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QObject>
#include <QString>

#include "DocumentKind.h"
#include "DocumentSession.h"
#include "UiCad/DocumentIdentity.h"

namespace AprX
{
    class DocumentManager;

    class DocumentListModel final : public QAbstractListModel
    {
        Q_OBJECT
    public:
        enum Role
        {
            IdRole = Qt::UserRole + 1,
            TitleRole,
            KindRole,       // "2D" / "3D"
            IsThreeDRole,
            DirtyRole,
            FilePathRole,
            ActiveRole,
            ActiveToolRole
        };

        explicit DocumentListModel(DocumentManager* owner);

        int rowCount(const QModelIndex& parent = QModelIndex()) const override;
        QVariant data(const QModelIndex& index, int role) const override;
        QHash<int, QByteArray> roleNames() const override;

        // 由 DocumentManager 在文档集合变化前后调用（模型只负责通知，不拥有数据）。
        void beginInsert(int first, int last);
        void endInsert();
        void beginRemove(int first, int last);
        void endRemove();
        void refreshRow(int row);
        void refreshActive(int oldRow, int newRow);

    private:
        DocumentManager* m_owner = nullptr;
    };

    // 多文档集合的唯一所有者：只管会话的增删、激活与编号，不创建任何控件、不发命令。
    // 视图（MultiDocCenterView）与 QML 桥接只订阅它的信号，互不感知（DIP + Demeter）。
    class DocumentManager final : public QObject, public CadUi::IDocumentIdentitySource
    {
        Q_OBJECT
    public:
        explicit DocumentManager(QObject* parent = nullptr);

        DocumentListModel* model() const { return m_model; }
        const QList<DocumentSession*>& documents() const { return m_documents; }
        int count() const { return m_documents.size(); }
        int activeIndex() const { return m_activeIndex; }
        DocumentSession* activeDocument() const;
        DocumentSession* documentById(const QString& id) const;
        int indexOf(const QString& id) const;

        // IDocumentIdentitySource：场景域实时读取，不缓存第二份活动 id。
        QString activeDocumentId() const override;
        bool containsDocument(const QString& documentId) const override;
        bool isThreeD(const QString& documentId) const override;

        // 新建并激活一个文档，返回其 id。title 为空时按维度自动编号（Untitled-1 / Untitled3D-1）。
        QString createDocument(DocumentKind kind, const QString& title = QString());
        // 关闭：不存在返回 false；关闭激活文档后激活邻位（优先后继，其次前驱）。调用方负责脏检查确认。
        bool closeDocument(const QString& id);
        bool activateDocument(const QString& id);
        bool activateIndex(int index);
        bool setKind(const QString& id, DocumentKind kind);
        bool renameDocument(const QString& id, const QString& title);
        void markDirty(const QString& id, bool dirty);

    signals:
        void documentCreated(const QString& id);
        void documentClosed(const QString& id);
        void activeChanged(int index);
        void documentChanged(const QString& id);

    private:
        void connectSession(DocumentSession* session, int row);
        void emitActiveChanged(int oldIndex);

        DocumentListModel* m_model = nullptr;
        QList<DocumentSession*> m_documents;
        int m_activeIndex = -1;
        int m_next2D = 1;
        int m_next3D = 1;
    };
}  // namespace AprX
