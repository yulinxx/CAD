#pragma once

#include <QPoint>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QWidget>

#include <functional>
#include <memory>

#include "UiCad/Commands.h"
#include "UiCad/Ports/ICadViewport.h"

namespace CadUi
{
struct DocumentViewportCallbacks
{
    std::function<void(double, double)> onCursor2D;
    std::function<void(double, double, double, bool)> onCursor3D;
    std::function<void(const QString& toolName)> onActiveToolChanged;
};

struct DocumentExportRequest
{
    QString filePath;
    QString format; // "dxf"/"svg"/...
};

struct DocumentLifecycleCallbacks
{
    std::function<void(const QString& documentId)> contextCreated;
    std::function<void(const QString& documentId)> context3DReady;
    std::function<void(const QString& documentId)> contextReleasing;
    std::function<void(const QString& documentId)> activeChanged;
    // 脏标志变化（documentId + 是否脏）；客户据此刻画标签/状态栏。
    std::function<void(const QString& documentId, bool dirty)> documentDirtyChanged;
    // 全部文档关停编排完成（shutdown 闸门放行）；客户据此收尾退出流程。
    std::function<void()> shutdownCompleted;
};

class IMultiDocumentHost
{
public:
    virtual ~IMultiDocumentHost() = default;
    virtual QString createDocument() = 0;
    virtual bool closeDocument(const QString& documentId) = 0;
    virtual QStringList documentIds() const = 0;
    virtual QString activeDocumentId() const = 0;
    virtual bool activateDocument(const QString& documentId) = 0;
    virtual bool isThreeD(const QString& documentId) const = 0;
    virtual bool setThreeD(const QString& documentId, bool threeD) = 0;

    virtual QWidget* createViewport(const QString& documentId, QWidget* parent,
                                    const DocumentViewportCallbacks& callbacks) = 0;
    virtual void destroyViewport(const QString& documentId, QWidget* viewport) = 0;
    virtual CadPorts::ICadViewport* viewportForDocument(const QString& documentId) const = 0;
    virtual void activateViewport(const QString& documentId) = 0;

    virtual bool importFile(const QString& documentId, const QString& path, QString* error) = 0;
    virtual void exportFile(const QString& documentId, const DocumentExportRequest& request,
                            std::function<void(bool, const QString&)> completion) = 0;
    virtual CadCommandResult executeCommand(const QString& documentId, const QString& commandId,
                                            const QVariantMap& params) = 0;

    virtual void setLifecycleCallbacks(DocumentLifecycleCallbacks callbacks) = 0;
};

// 展示/属性/选择读写：QML 场景树、属性面板、选择同步。
class ISceneBinding
{
public:
    virtual ~ISceneBinding() = default;
    using ChangeHandler = std::function<void()>;
    virtual void setChangeHandler(ChangeHandler handler) = 0;
    virtual void refresh() = 0;

    virtual QVariantList sceneItems(const QString& documentId) const = 0;
    virtual QVariantList propertyItems(const QString& documentId) const = 0;
    virtual int selectedCount(const QString& documentId) const = 0;
    virtual QString selectionSummary(const QString& documentId) const = 0;

    virtual bool select(const QString& documentId, const QString& entityId, bool additive) = 0;
    virtual bool setVisible(const QString& documentId, const QString& entityId, bool visible) = 0;
    virtual bool setLocked(const QString& documentId, const QString& entityId, bool locked) = 0;
    virtual bool rename(const QString& documentId, const QString& entityId, const QString& name) = 0;
    virtual bool setProperty(const QString& documentId, const QString& name, const QVariant& value) = 0;
};
} // namespace CadUi
