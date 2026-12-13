#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>
#include <unordered_map>

#include "IDocumentIdentitySource.h"

namespace AprX
{
    // 单个文档的关闭闸门：异步算法与未完成的视口拆除都会推迟场景释放。
    class DocumentLifecycle final : public QObject
    {
        Q_OBJECT
    public:
        explicit DocumentLifecycle(QString documentId, QObject* parent = nullptr)
            : QObject(parent)
            , m_documentId(std::move(documentId))
        {
        }

        const QString& documentId() const { return m_documentId; }
        quint64 generation() const { return m_generation; }
        bool isClosing() const { return m_closing; }
        bool viewportAttached() const { return m_viewportAttached; }
        int algorithmTasks() const { return m_algorithmTasks; }
        int synchronousOperations() const { return m_syncOperations; }

        void setViewportAttached(bool attached) { m_viewportAttached = attached; }

        void markViewportDetached() { m_viewportAttached = false; }

        bool beginSynchronousOperation()
        {
            if (m_closing)
                return false;
            ++m_syncOperations;
            return true;
        }
        void endSynchronousOperation()
        {
            if (m_syncOperations > 0)
                --m_syncOperations;
        }

        void beginAlgorithmTask() { ++m_algorithmTasks; }
        void endAlgorithmTask()
        {
            if (m_algorithmTasks > 0)
                --m_algorithmTasks;
        }

        bool canRelease() const
        {
            // 关闭前完成的重建拆除不会留下 attached 状态，因此不会阻塞关闭。
            return m_closing && !m_viewportAttached && m_algorithmTasks == 0;
        }

        // 关闭后不再接受新任务；调用方保证只请求一次。
        void requestClose()
        {
            m_closing = true;
        }

    signals:
        // 仅在 canRelease 从 false 变为 true 时发出，且由 Host 排队执行实际删除。
        void releaseReady(const QString& documentId, quint64 generation);

    private:
        friend class DocumentLifecycleHost;

        void notifyIfReady()
        {
            if (!m_releaseNotified && canRelease())
            {
                m_releaseNotified = true;
                emit releaseReady(m_documentId, m_generation);
            }
        }

        QString m_documentId;
        quint64 m_generation = 0;
        bool m_closing = false;
        bool m_viewportAttached = false;
        bool m_releaseNotified = false;
        int m_algorithmTasks = 0;
        int m_syncOperations = 0;
    };

    // 只管理身份、generation 与释放顺序；真实 Context 由工厂创建，避免纯逻辑测试链接 CAD。
    class DocumentLifecycleHost final : public QObject, public IDocumentCloseGuard
    {
        Q_OBJECT
    public:
        explicit DocumentLifecycleHost(QObject* parent = nullptr)
            : QObject(parent)
        {
        }

        ~DocumentLifecycleHost() override
        {
            // 退出时不允许排队删除后仍有回调访问 Host；由组合层先完成 shutdown。
            m_entries.clear();
        }

        DocumentLifecycle* registerDocument(const QString& documentId, quint64 generation)
        {
            // 所有权由 m_entries 独占，不能再设置 QObject parent，否则会被删除两次。
            auto lifecycle = std::make_unique<DocumentLifecycle>(documentId);
            lifecycle->m_generation = generation;
            DocumentLifecycle* raw = lifecycle.get();
            connect(raw, &DocumentLifecycle::releaseReady,
                this, [this](const QString& id, quint64 readyGeneration) {
                    scheduleRelease(id, readyGeneration);
                });
            m_entries[documentId] = std::move(lifecycle);
            return raw;
        }

        DocumentLifecycle* lifecycle(const QString& documentId) const
        {
            const auto it = m_entries.find(documentId);
            return it == m_entries.end() ? nullptr : it->second.get();
        }

        bool contains(const QString& documentId) const { return lifecycle(documentId) != nullptr; }

        // 关闭后公开解析失败，但拆除流程仍可通过 lifecycle 找到 closing 条目。
        bool isClosing(const QString& documentId) const
        {
            const DocumentLifecycle* item = lifecycle(documentId);
            return item && item->isClosing();
        }

        void closeDocument(const QString& documentId)
        {
            DocumentLifecycle* item = lifecycle(documentId);
            if (!item || item->isClosing())
                return;
            item->requestClose();
            item->notifyIfReady();
        }

        void setViewportAttached(const QString& documentId, bool attached)
        {
            DocumentLifecycle* item = lifecycle(documentId);
            if (!item)
                return;
            item->setViewportAttached(attached);
            if (!attached)
                item->notifyIfReady();
        }

        void markViewportDetached(const QString& documentId)
        {
            if (DocumentLifecycle* item = lifecycle(documentId))
            {
                item->markViewportDetached();
                item->notifyIfReady();
            }
        }

        bool beginAlgorithmTask(const QString& documentId)
        {
            DocumentLifecycle* item = lifecycle(documentId);
            if (!item || item->isClosing())
                return false;
            item->beginAlgorithmTask();
            return true;
        }

        void endAlgorithmTask(const QString& documentId)
        {
            if (DocumentLifecycle* item = lifecycle(documentId))
            {
                item->endAlgorithmTask();
                item->notifyIfReady();
            }
        }

        bool beginSynchronousOperation(const QString& documentId)
        {
            DocumentLifecycle* item = lifecycle(documentId);
            if (!item || item->isClosing())
                return false;
            item->beginSynchronousOperation();
            return true;
        }

        void endSynchronousOperation(const QString& documentId)
        {
            if (DocumentLifecycle* item = lifecycle(documentId))
                item->endSynchronousOperation();
        }

        // 同步操作只用于关闭前置审批，不参与延迟释放：操作期间根本不允许进入 closing。
        QString closeBlockReason(const QString& documentId) const override
        {
            const DocumentLifecycle* item = lifecycle(documentId);
            if (item && item->synchronousOperations() > 0)
                return QStringLiteral("An import, export snapshot or CAM operation is in progress. Wait for it to finish before closing.");
            return {};
        }

        void releaseLifecycle(const QString& documentId, quint64 generation)
        {
            auto it = m_entries.find(documentId);
            if (it != m_entries.end() && it->second->generation() == generation)
                m_entries.erase(it);
        }

        void clear()
        {
            m_entries.clear();
        }

    signals:
        // Host 在事件循环中复查 generation 后发出；接收者负责销毁对应场景 payload。
        void releaseConfirmed(const QString& documentId, quint64 generation);

    private:
        void scheduleRelease(const QString& documentId, quint64 generation)
        {
            QTimer::singleShot(0, this, [this, documentId, generation]() {
                auto it = m_entries.find(documentId);
                if (it == m_entries.end())
                    return;
                DocumentLifecycle* item = it->second.get();
                if (item->generation() != generation || !item->canRelease())
                    return;
                // 保留 closing 条目供 teardown 查询；接收者完成后调用 releaseLifecycle。
                emit releaseConfirmed(documentId, generation);
            });
        }

        std::unordered_map<QString, std::unique_ptr<DocumentLifecycle>> m_entries;
    };
}  // namespace AprX
