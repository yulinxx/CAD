#pragma once

#include <QString>

#include <functional>

namespace CadUi
{
// 活动场景窄访问口：供客户端口（导入/加工）在不持有 DocumentSceneStore 的前提下
// 取活动文档的场景/图层，并在生命周期同步守卫内执行操作。
//
// 不暴露 DocumentSceneStore / DocumentSceneContext / 引擎类型；场景与图层以不透明
// 句柄传递。激光加工的 startJob 已改为按 documentId 解析场景/图层（见 UiCad/Laser.h），
// 不再由客户侧把句柄 cast 回具体类型。
// 回调式设计让 lifecycle RAII 守卫留在 UiCad 侧，客户不直接持有 DocumentLifecycle*。
struct ActiveSceneHandle
{
    void* scene = nullptr;   // Eg::SceneManager*（客户侧按既有约定解释）
    void* layers = nullptr;  // LayerManager*（可为空）
};

// 在生命周期守卫内对活动场景执行操作；返回操作是否成功。
using ActiveSceneOp = std::function<bool(const ActiveSceneHandle&)>;

class IActiveSceneAccess
{
public:
    virtual ~IActiveSceneAccess() = default;

    // 取 ctx + lifecycle 同步守卫 + 导入；文档不可用/关闭中返回 false 并填 error。
    virtual bool importFileGuarded(const QString& documentId, const QString& path,
                                   QString* error) = 0;

    // 同 importFileGuarded，另经 workbenchId 返回导入实际落点工作台（"2D"/"3D"；未知为空）。
    // 供多文档客户（AprilX）在 3D 内容落入 2D 文档时切换文档维度。
    virtual bool importFileGuarded(const QString& documentId, const QString& path,
                                   QString* error, QString* workbenchId)
    {
        if (workbenchId)
            workbenchId->clear();
        return importFileGuarded(documentId, path, error);
    }

    // 在 lifecycle 守卫内把活动文档的场景/图层句柄交给回调。
    // op 返回是否成功；无活动文档/无 scene/关闭中返回 false 且不调 op。
    virtual bool withActiveScene2D(const ActiveSceneOp& op, QString* error) = 0;

    // 在 lifecycle 守卫内把位图按世界锚点导入指定 2D 文档（拖放/菜单图片入口）。
    // 3D 文档、文档不可用或关闭中返回 false 并填 error。
    virtual bool importImageAtGuarded(const QString& documentId, const QString& path,
                                      double worldX, double worldY, QString* error)
    {
        Q_UNUSED(documentId);
        Q_UNUSED(path);
        Q_UNUSED(worldX);
        Q_UNUSED(worldY);
        if (error)
            *error = QStringLiteral("Image import is not available.");
        return false;
    }

    // ---- 生命周期/场景维护窄操作（S3 ③：客户不再直挂 DocumentSceneStore）----
    // 默认空实现保持既有实现/替身零改动；生产实现由 MultiDocService 提供。

    // 活动文档的填充几何重新绑定（切文档/切维度后刷新派生几何）。
    virtual void rebindActiveFillGeometry() {}
    // 解绑填充几何（拆线/关停前调用）。
    virtual void unbindFillGeometry() {}
    // 关闭闸门原因：非空表示文档当前不可关闭（异步算法/未完成视口拆除等）。
    virtual QString closeBlockReason(const QString& documentId) const
    {
        Q_UNUSED(documentId);
        return QString();
    }
    // 启动全部文档关停编排；完成后经 DocumentLifecycleCallbacks::shutdownCompleted 通知。
    virtual void beginShutdown() {}
};

// 空实现：未接线客户与测试用；两操作均失败并给出原因。
class NullActiveSceneAccess final : public IActiveSceneAccess
{
public:
    bool importFileGuarded(const QString&, const QString&, QString* error) override
    {
        if (error)
            *error = QStringLiteral("Active scene access is not available.");
        return false;
    }

    bool withActiveScene2D(const ActiveSceneOp&, QString* error) override
    {
        if (error)
            *error = QStringLiteral("Active scene access is not available.");
        return false;
    }
};
} // namespace CadUi
