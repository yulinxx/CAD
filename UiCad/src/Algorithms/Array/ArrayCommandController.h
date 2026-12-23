#pragma once

#include <QPointer>
#include <QString>

#include <functional>

class QWidget;

#include "ArrayAlgorithmSlice.h"
#include "UiCad/Algorithms.h"

namespace CadPorts
{
class ApplyingAlgorithmService;
}

namespace CadUi
{
    class ArrayCommandController : public QObject
    {
        Q_DISABLE_COPY(ArrayCommandController)

    public:
        using StatusSink = std::function<void(const QString& message, bool error)>;

        ArrayCommandController(CadUi::IAlgorithmHost* host,
            Eg::SceneManager* scene, QObject* parent = nullptr);
        // 兼容直接持有底层服务的调用（测试/旧装配）。
        ArrayCommandController(CadPorts::ApplyingAlgorithmService* service,
            Eg::SceneManager* scene, QObject* parent = nullptr);

        void setStatusSink(QObject* guard, StatusSink sink)
        {
            m_guard = guard;
            m_statusSink = std::move(sink);
        }
        /// 进度对话框父窗口（用于居中与随父窗口销毁），可为空。
        void setParentWidget(QWidget* parent) { m_parentWidget = parent; }
        /// 目标文档 id（逐文档注册路径）；修订号取本控制器绑定的场景。
        void setDocumentId(const QString& documentId) { m_documentId = documentId; }
        void submit(const QJsonObject& params);

    private:
        CadUi::IAlgorithmHost* m_host = nullptr;
        CadPorts::ApplyingAlgorithmService* m_directService = nullptr;
        Eg::SceneManager* m_scene = nullptr;
        StatusSink m_statusSink;
        QPointer<QObject> m_guard;
        QWidget* m_parentWidget = nullptr;
        QString m_documentId;
        quint64 m_taskSequence = 0;
    };
}  // namespace CadUi
