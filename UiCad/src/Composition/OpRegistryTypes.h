#pragma once

#include "UI2D/Operation/OperationId.h"
#include "UI2D/Operation/IOperation.h"
#include "UI2D/Operation/OperationBus.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/EntityClipboard.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine/Edit/IUndoRedoManager.h"
#include "Engine2D/Algorithm/EntityTransform.h"
#include "Engine2D/Geometry/BezierAlgorithms.h"
#include "Engine2D/AprEntity/AprLine.h"
#include "Engine2D/AprEntity/AprBezier.h"
#include "Engine2D/AprEntity/AprBezier2.h"

#include "../UI/Services/ViewportActionHub.h"
#include "../UI/Services/UiStateCenter.h"
#include "UI2D/Dlg/LayerManagerDialog.h"
#include "Engine2D/Edit/LayerEditService.h"
#include "UI2D/Manager/UnitManager.h"
#include "../UI/Adapters/TransformDialogAdapter.h"
#include "../UI/TransformParameters.h"
#include "Ut/BBox2d.h"
#include "Ut/GeomMath.h"
#include "Ut/Mat.h"
#include "Ut/Vec.h"

#include <QWidget>
#include <functional>
#include <memory>
#include <vector>
#include <algorithm>
#include <cmath>
#include <limits>

namespace Eg
{
    class SceneManager;
    struct AprEntity;
    class EntityClipboard;
}

class SceneEditService;
class IUndoRedoManager;
class AlgorithmRunner;
class ViewportActionHub;
class UiStateCenter;
class LayerEditService;
class UnitManager;
class OperationBus;
class QWidget;

// ==================== Lambda 操作类型 ====================

class SceneMutatingLambdaOperation : public LambdaOperation
{
public:
    using Fn = std::function<void()>;
    using CanExecFn = std::function<bool()>;

    SceneMutatingLambdaOperation(
        OperationId id,
        Fn fn,
        CanExecFn canExec = [] { return true; })
        : LambdaOperation(id, std::move(fn), std::move(canExec))
    {
    }

    bool mutatesScene() const override { return true; }
    bool isUndoable() const override { return true; }
};

class ParamSceneMutatingLambdaOperation : public ParamLambdaOperation
{
public:
    using ParamFn = std::function<void(const QVariantMap&)>;
    using CanExecFn = std::function<bool()>;

    ParamSceneMutatingLambdaOperation(
        OperationId id,
        ParamFn fn,
        CanExecFn canExec = [] { return true; })
        : ParamLambdaOperation(id, std::move(fn), std::move(canExec))
    {
    }

    bool mutatesScene() const override { return true; }
    bool isUndoable() const override { return true; }
};

/**
 * @brief 返回真实结果的 Lambda 操作
 *
 * LambdaOperation::execute 跑完 void 闭包后无条件置 success=true，
 * 会让调用方（如 WorkbenchWindow::closeEvent 的保存分支）永远走不到失败/取消路径。
 * 需要如实上报"成功 / 失败 / 用户取消"的命令（File_Save / File_SaveAs）用这个类型。
 */
class ResultLambdaOperation : public IOperation
{
    // 不声明 Q_OBJECT：本头文件无对应 .cpp，moc 不会生成元对象（与同文件其它包装类一致）
public:
    using Fn = std::function<OperationResult()>;
    using CanExecFn = std::function<bool()>;

    ResultLambdaOperation(
        OperationId id,
        Fn fn,
        CanExecFn canExec = [] { return true; })
        : m_id(id)
        , m_fn(std::move(fn))
        , m_canExec(std::move(canExec))
    {
    }

    OperationId id() const override { return m_id; }
    bool canExecute() const override { return m_canExec(); }

    OperationResult execute(const OperationRequest&) override
    {
        if (!m_fn)
        {
            return OperationResult{};
        }
        return m_fn();
    }

    bool isUndoable() const override { return false; }

private:
    OperationId m_id;
    Fn m_fn;
    CanExecFn m_canExec;
};

// ==================== 声明式注册入口（P2-2.5） ====================
// 统一 8 个 *OperationRegistry 的注册形态，把
//   reg.registerOperation(std::make_unique<LambdaOperation>(id, fn));
// 压成
//   Ops::declare(reg, id, fn);
// 包裹层收敛于此：后续加重复 id 检测 / 登记日志只需改这一处。
// 有 canExec 闸门的命令用 *Checked 变体；场景变更类用 *Mutating 变体
// （undoable + mutatesScene 标志由包装类型自带，语义不变）。
namespace Ops
{
    inline void declare(OperationRegistry& reg, OperationId id, LambdaOperation::Fn fn)
    {
        reg.registerOperation(std::make_unique<LambdaOperation>(id, std::move(fn)));
    }

    inline void declareChecked(
        OperationRegistry& reg, OperationId id, LambdaOperation::Fn fn, LambdaOperation::CanExecFn canExec)
    {
        reg.registerOperation(std::make_unique<LambdaOperation>(id, std::move(fn), std::move(canExec)));
    }

    inline void declareMutating(OperationRegistry& reg, OperationId id, SceneMutatingLambdaOperation::Fn fn)
    {
        reg.registerOperation(std::make_unique<SceneMutatingLambdaOperation>(id, std::move(fn)));
    }

    inline void declareMutatingChecked(OperationRegistry& reg,
        OperationId id,
        SceneMutatingLambdaOperation::Fn fn,
        SceneMutatingLambdaOperation::CanExecFn canExec)
    {
        reg.registerOperation(std::make_unique<SceneMutatingLambdaOperation>(id, std::move(fn), std::move(canExec)));
    }

    inline void declareParam(
        OperationRegistry& reg, OperationId id, ParamLambdaOperation::ParamFn fn,
        ParamLambdaOperation::CanExecFn canExec = [] { return true; })
    {
        reg.registerOperation(std::make_unique<ParamLambdaOperation>(id, std::move(fn), std::move(canExec)));
    }

    inline void declareParamMutating(OperationRegistry& reg,
        OperationId id,
        ParamSceneMutatingLambdaOperation::ParamFn fn,
        ParamSceneMutatingLambdaOperation::CanExecFn canExec = [] { return true; })
    {
        reg.registerOperation(
            std::make_unique<ParamSceneMutatingLambdaOperation>(id, std::move(fn), std::move(canExec)));
    }

    /// 需要如实返回成功/失败/取消的命令（保存类）：闭包直接返回 OperationResult，
    /// 不经 LambdaOperation 的"无条件 success=true"包装
    inline void declareWithResult(OperationRegistry& reg, OperationId id, ResultLambdaOperation::Fn fn,
        ResultLambdaOperation::CanExecFn canExec = [] { return true; })
    {
        reg.registerOperation(std::make_unique<ResultLambdaOperation>(id, std::move(fn), std::move(canExec)));
    }
}  // namespace Ops

// ==================== 工具函数 ====================

namespace OpRegistryHelpers
{
    inline std::vector<Eg::EntityId> collectIds(const Eg::VecAprEntityPtr& selected)
    {
        std::vector<Eg::EntityId> ids;
        ids.reserve(selected.size());
        for (Eg::AprEntity* e : selected)
        {
            if (e)
                ids.push_back(e->id);
        }
        return ids;
    }

    inline bool calcCombinedBounds(
        const Eg::VecAprEntityPtr& entities, double& outMinX, double& outMinY, double& outMaxX, double& outMaxY)
    {
        if (entities.empty())
            return false;
        double minX = (std::numeric_limits<double>::max)();
        double minY = (std::numeric_limits<double>::max)();
        double maxX = -(std::numeric_limits<double>::max)();
        double maxY = -(std::numeric_limits<double>::max)();
        bool valid = false;
        for (Eg::AprEntity* e : entities)
        {
            if (!e)
                continue;
            const Ut::BBox2d bb = e->getBbox();
            if (!bb.isValid())
                continue;
            minX = (std::min)(minX, static_cast<double>(bb.minPt.x()));
            minY = (std::min)(minY, static_cast<double>(bb.minPt.y()));
            maxX = (std::max)(maxX, static_cast<double>(bb.maxPt.x()));
            maxY = (std::max)(maxY, static_cast<double>(bb.maxPt.y()));
            valid = true;
        }
        if (!valid)
            return false;
        outMinX = minX;
        outMinY = minY;
        outMaxX = maxX;
        outMaxY = maxY;
        return true;
    }

    inline EntityTransform::AlignMode toEntityAlign(int mode)
    {
        switch (mode)
        {
        case 0: return EntityTransform::AlignMode::Left;
        case 1: return EntityTransform::AlignMode::Right;
        case 2: return EntityTransform::AlignMode::Top;
        case 3: return EntityTransform::AlignMode::Bottom;
        case 4: return EntityTransform::AlignMode::CenterH;
        case 5: return EntityTransform::AlignMode::CenterV;
        default: return EntityTransform::AlignMode::Left;
        }
    }

    inline TransformParameters collectDialogParams(TransformType type, QWidget* parent)
    {
        TransformDialogAdapter adapter(nullptr, parent);
        adapter.setTransformType(type);
        return adapter.getParameters();
    }

    struct LineSegment2D
    {
        double x1{ 0.0 };
        double y1{ 0.0 };
        double x2{ 0.0 };
        double y2{ 0.0 };
    };

    inline bool extractLineSegment(Eg::AprEntity* entity, LineSegment2D& outSeg)
    {
        if (!entity || entity->eType != Eg::EType::LINE)
            return false;
        auto* line = static_cast<Eg::AprLine*>(entity);
        if (line->pointRef().size() < 2)
            return false;
        outSeg.x1 = line->pointRef()[0].x();
        outSeg.y1 = line->pointRef()[0].y();
        outSeg.x2 = line->pointRef()[1].x();
        outSeg.y2 = line->pointRef()[1].y();
        return true;
    }

    inline bool segmentIntersection(const LineSegment2D& a, const LineSegment2D& b, double& outX, double& outY)
    {
        const double x1 = a.x1, y1 = a.y1, x2 = a.x2, y2 = a.y2;
        const double x3 = b.x1, y3 = b.y1, x4 = b.x2, y4 = b.y2;
        const double denom = (x1 - x2) * (y3 - y4) - (y1 - y2) * (x3 - x4);
        if (std::fabs(denom) < 1e-12)
            return false;
        const double t = ((x1 - x3) * (y3 - y4) - (y1 - y3) * (x3 - x4)) / denom;
        const double u = ((x1 - x3) * (y1 - y2) - (y1 - y3) * (x1 - x2)) / denom;
        if (t < -1e-9 || t > 1.0 + 1e-9 || u < -1e-9 || u > 1.0 + 1e-9)
            return false;
        outX = x1 + t * (x2 - x1);
        outY = y1 + t * (y2 - y1);
        return true;
    }

    inline bool resolveTargetAndBoundary(SceneEditService* editService,
        const TransformParameters& params,
        Eg::AprEntity*& outTarget,
        Eg::AprEntity*& outBoundary)
    {
        outTarget = nullptr;
        outBoundary = nullptr;
        Eg::SceneManager* scene = editService ? editService->sceneManager() : nullptr;
        if (!scene)
            return false;
        const auto selected = scene->getSelectedEntities();
        if (params.trimTargetId != 0)
            outTarget = scene->findEntityById(params.trimTargetId);
        if (params.trimBoundaryId != 0)
            outBoundary = scene->findEntityById(params.trimBoundaryId);
        if (!outTarget || !outBoundary)
        {
            for (Eg::AprEntity* e : selected)
            {
                if (!e)
                    continue;
                if (!outTarget && e != outBoundary)
                    outTarget = e;
                else if (!outBoundary && e != outTarget)
                    outBoundary = e;
            }
        }
        return outTarget && outBoundary && outTarget != outBoundary;
    }

    inline int countSelectedBeziers(Eg::SceneManager* scene)
    {
        if (!scene)
            return 0;
        int count = 0;
        for (Eg::AprEntity* e : scene->getSelectedEntities())
        {
            if (e && (e->eType == Eg::EType::BEZIER || e->eType == Eg::EType::BEZIER2))
                ++count;
        }
        return count;
    }

    inline bool canMergeSelectedBeziers(Eg::SceneManager* scene)
    {
        if (!scene)
            return false;
        int cubicCount = 0;
        int quadCount = 0;
        for (Eg::AprEntity* e : scene->getSelectedEntities())
        {
            if (!e)
                continue;
            if (e->eType == Eg::EType::BEZIER)
                ++cubicCount;
            else if (e->eType == Eg::EType::BEZIER2)
                ++quadCount;
        }
        return cubicCount == 2 || quadCount == 2;
    }

    inline void collectBezierCandidates(
        Eg::SceneManager* scene, std::vector<Eg::AprEntity*>& outCubic, std::vector<Eg::AprEntity*>& outQuad)
    {
        if (!scene)
            return;
        const auto selected = scene->getSelectedEntities();
        const auto& source = selected.empty() ? scene->getAllEntities() : selected;
        for (Eg::AprEntity* e : source)
        {
            if (!e)
                continue;
            if (e->eType == Eg::EType::BEZIER2)
                outQuad.push_back(e);
            else if (e->eType == Eg::EType::BEZIER)
                outCubic.push_back(e);
        }
    }
}
