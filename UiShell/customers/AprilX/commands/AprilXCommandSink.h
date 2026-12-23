#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

#include <functional>

#include "ports/ICommandSink.h"

namespace AA
{
    class IShellRuntime;
}

namespace AprX
{
    class DocumentManager;
    class ICadCommandPort;
    class LaserJobController;

    // AprilX 客户的唯一命令出口：按命令族分流（单一职责：路由，不做具体业务）。
    //   doc.*/view.switch_*   -> DocumentManager（文档级）
    //   laser.*                -> LaserJobController（状态机 -> ILaserProcessPort）
    //   theme.*/language.*/help.about -> IShellRuntime（外壳命令，与 April 同约定）
    //   其余（edit./tool./view.缩放/file.打开保存/algo./model.）-> ICadCommandPort（引擎端口）
    // tool.* 在转发前先记录到当前文档（工具选择是文档级真实状态，引擎回执与否不影响选择本身）。
    class AprilXCommandSink final : public QObject, public ICommandSink
    {
        Q_OBJECT
    public:
        explicit AprilXCommandSink(QObject* parent = nullptr);

        void setDocumentManager(DocumentManager* manager);
        void setCloseRequestHandler(std::function<void(const QString&)> handler)
        {
            m_closeRequestHandler = std::move(handler);
        }
        void setLaserController(LaserJobController* controller);
        void setCadPort(ICadCommandPort* port);
        void setShellRuntime(AA::IShellRuntime* runtime);
        AA::IShellRuntime* shellRuntime() const { return m_runtime; }

        void dispatch(const QString& commandId, const QVariantMap& params = {}) override;
        bool isRegistered(const QString& commandId) const override;

        static bool isShellCommand(const QString& commandId);
        static bool isCadCommand(const QString& commandId);
        static bool isLaserCommand(const QString& commandId);
        static bool isUnsupportedPersistenceCommand(const QString& commandId);

    signals:
        void statusMessage(const QString& text);
        // 当前文档未保存且收到关闭请求：由桥接层弹出确认（sink 不直接碰 UI，SRP）。
        void confirmCloseRequested(const QString& documentId);

    private:
        void syncWorkbenchId();
        bool dispatchLaser(const QString& commandId);
        bool dispatchShell(const QString& commandId);
        bool dispatchDocument(const QString& commandId);
        QString themeIdOf(const QString& commandId) const;

        DocumentManager* m_documents = nullptr;
        std::function<void(const QString&)> m_closeRequestHandler;
        LaserJobController* m_laser = nullptr;
        ICadCommandPort* m_cadPort = nullptr;
        AA::IShellRuntime* m_runtime = nullptr;
    };
}  // namespace AprX
