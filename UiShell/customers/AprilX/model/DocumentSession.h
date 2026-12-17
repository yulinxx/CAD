#pragma once

#include <QObject>
#include <QString>
#include <QUuid>

#include "DocumentKind.h"

namespace AprX
{
    // 单个打开文档的会话状态：纯数据 + 属性通知，不持有任何控件/场景对象。
    // 遵循 SRP：会话只描述“这个文档是什么”，视图由 IDocumentViewportFactory 按它创建；
    // 遵循 Demeter：QML 只经 DocumentListModel 的角色读到这里的字段，不直接触达会话内部。
    class DocumentSession final : public QObject
    {
        Q_OBJECT
        Q_PROPERTY(QString id READ id CONSTANT)
        Q_PROPERTY(QString title READ title WRITE setTitle NOTIFY titleChanged)
        Q_PROPERTY(QString kind READ kindText NOTIFY kindChanged)
        Q_PROPERTY(bool dirty READ dirty WRITE setDirty NOTIFY dirtyChanged)
        Q_PROPERTY(QString filePath READ filePath WRITE setFilePath NOTIFY filePathChanged)
        Q_PROPERTY(QString activeTool READ activeTool WRITE setActiveTool NOTIFY activeToolChanged)

    public:
        explicit DocumentSession(DocumentKind kind, const QString& title, QObject* parent = nullptr);

        QString id() const { return m_id; }
        DocumentKind kind() const { return m_kind; }
        QString kindText() const { return kindWorkbenchId(m_kind); }
        bool threeD() const { return isThreeD(m_kind); }

        const QString& title() const { return m_title; }
        bool dirty() const { return m_dirty; }
        const QString& filePath() const { return m_filePath; }
        const QString& activeTool() const { return m_activeTool; }

        void setTitle(const QString& title);
        // 切换维度：只改会话字段；对应视口控件的销毁/重建由视图层监听 kindChanged 完成。
        void setKind(DocumentKind kind);
        void setDirty(bool dirty);
        void setFilePath(const QString& filePath);
        void setActiveTool(const QString& tool);

        // 展示用标题：无文件时即 title，未保存修改以“●”由 QML 侧按 dirty 渲染，这里只给纯文本。
        QString displayTitle() const;

    signals:
        void titleChanged();
        void kindChanged();
        void dirtyChanged();
        void filePathChanged();
        void activeToolChanged();

    private:
        QString m_id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        DocumentKind m_kind = DocumentKind::TwoD;
        QString m_title;
        bool m_dirty = false;
        QString m_filePath;
        QString m_activeTool = QStringLiteral("tool.select");
        // 同一文档允许 2D/3D 切换；分别保留两个维度的最后工具，避免命令 ID 跨维度误用。
        QString m_lastTwoDTool = QStringLiteral("tool.select");
    };
}  // namespace AprX
