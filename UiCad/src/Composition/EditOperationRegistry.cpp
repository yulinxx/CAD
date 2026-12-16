/**
 * @file EditOperationRegistry.cpp
 * @brief 编辑操作注册实现
 *
 * 注册和管理编辑相关的操作命令。
 */
#include "EditOperationRegistry.h"
#include "OpRegistryTypes.h"

#include "Log/AprLogger.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Operation/OperationId.h"
#include "UI2D/Operation/IOperation.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/EntityClipboard.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine/Edit/IUndoRedoManager.h"
#include "Engine2D/Edit/FilletChamfer.h"
#include "Engine2D/Algorithm/EntityTransform.h"
#include "Engine2D/Algorithm/Discretizer/EntityDiscretizer.h"
#include "Engine2D/Geometry/BezierAlgorithms.h"
#include "Engine2D/Geometry/Geo2DQuery.h"
#include "Engine/AprEntity/EntityCapabilities.h"
#include "Engine2D/Algorithm/Geo2DEdit.h"
#include "Engine2D/Geo/GeometryContext.h"
#include "Engine2D/Core/SceneEditBatch.h"
#include "Engine2D/AprEntity/AprLine.h"
#include "Engine2D/AprEntity/AprBezier.h"
#include "Engine2D/AprEntity/AprBezier2.h"
#include "Engine2D/AprEntity/AprText.h"
#include "Engine2D/AprEntity/AprSmartLine.h"
#include "Engine2D/AprEntity/AprPolygon.h"
#include "Engine2D/AprEntity/AprPath.h"
#include "Engine2D/AprEntity/AprArc.h"
#include "Engine2D/AprEntity/AprCircle.h"
#include "Engine2D/AprEntity/AprEllipse.h"
#include "Engine2D/AprEntity/AprBezier.h"
#include "Engine2D/AprEntity/AprBezier2.h"
#include "Engine2D/AprEntity/AprNurbs.h"
#include "Engine2D/Geometry/Geo2DPath.h"
#include "Engine2D/Text/TextConverter.h"
#include "Engine/Text/FontParameters.h"

#include "UI/Services/HelpDialogService.h"
#include "UI/Adapters/TransformDialogAdapter.h"
#include "UI/TransformParameters.h"
#include "UI2D/Operation/AlgorithmRunner.h"
#include "Option/TextPasteService.h"
#include "Option/ImagePasteService.h"
#include "UI2D/Option/TextInputSettingsStore.h"
#include "Operation/ReliefEngravingOperation2D.h"
#include "UI/Services/ViewportActionHub.h"
#include "UI/Services/UiStateCenter.h"
#include "UI2D/Dlg/LayerManagerDialog.h"
#include "Engine2D/Edit/LayerEditService.h"
#include "UI2D/Manager/UnitManager.h"
#include "Ut/BBox2d.h"
#include "Ut/GeomMath.h"
#include "Ut/Mat.h"
#include "Ut/Vec.h"
#include "Log/AprLogger.h"
#include "UI/Service/ViewCaptureService.h"
#include "UI/Render/RenderViewport2D.h"

#include <QObject>
#include <QWidget>
#include <QCursor>
#include <QMessageBox>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>
#include <memory>
#include <functional>

EditOperationRegistry::EditOperationRegistry(OperationBus* bus,
    SceneEditService* editService,
    IUndoRedoManager* undoManager,
    Eg::EntityClipboard* clipboard,
    AlgorithmRunner* algorithmRunner,
    ViewportActionHub* viewportActionHub,
    UiStateCenter* stateCenter,
    LayerEditService* layerEditService,
    UnitManager* unitManager,
    QWidget* parentWidget,
    Ui::ViewCaptureService* captureService)
    : m_bus(bus)
    , m_editService(editService)
    , m_undoManager(undoManager)
    , m_clipboard(clipboard)
    , m_algorithmRunner(algorithmRunner)
    , m_viewportActionHub(viewportActionHub)
    , m_stateCenter(stateCenter)
    , m_layerEditService(layerEditService)
    , m_unitManager(unitManager)
    , m_parentWidget(parentWidget)
    , m_captureService(captureService)
{
}

void EditOperationRegistry::registerAll()
{
    if (!m_bus || !m_editService || !m_undoManager)
        return;

    QWidget* parentWidget = m_parentWidget;
    auto& reg = m_bus->registry();
    auto* editService = m_editService;
    auto* undoManager = m_undoManager;
    auto* hub = m_viewportActionHub;

    // ---- 撤销/重做/删除/全选/清除/反选 ----
    Ops::declare(reg, OperationId::Edit_Undo, [undoManager, hub] {
        APR_DEBUG("[EditOperationRegistry] Undo operation triggered");
        if (hub && hub->viewport() && hub->viewport()->handleTextUndoRequest(false))
            return;
        if (undoManager && undoManager->canUndo())
            undoManager->undo();
    });

    Ops::declare(reg, OperationId::Edit_Redo, [undoManager, hub] {
        APR_DEBUG("[EditOperationRegistry] Redo operation triggered");
        if (hub && hub->viewport() && hub->viewport()->handleTextUndoRequest(true))
            return;
        if (undoManager && undoManager->canRedo())
            undoManager->redo();
    });

    Ops::declare(reg, OperationId::Edit_Delete, [editService] {
        APR_DEBUG("[EditOperationRegistry] Delete operation triggered");
        if (editService)
            editService->deleteSelected("Delete");
    });

    Ops::declare(reg, OperationId::Edit_SelectAll, [editService] {
        if (editService && editService->sceneManager())
        {
            auto* scene = editService->sceneManager();
            // 直接遍历容器收集可见图元，避免 getAllEntities() 对全场景指针的整份拷贝
            // （百万级场景下一次全选就是数 MB 的无谓分配）。
            Eg::VecAprEntityPtr visibleEntities;
            scene->forEachEntity([&visibleEntities](Eg::AprEntity* entity) {
                if (!entity || !entity->visible())
                {
                    return;
                }
                if (auto* layer = entity->layer())
                {
                    if (!layer->isVisible())
                    {
                        return;
                    }
                }
                visibleEntities.push_back(entity);
            });
            scene->selectEntities(visibleEntities);
        }
    });

    Ops::declare(reg, OperationId::Edit_ClearSelection, [editService] {
        if (editService && editService->sceneManager())
            editService->sceneManager()->clearSelection();
    });

    Ops::declare(reg, OperationId::Edit_InvertSelection, [editService] {
        if (editService && editService->sceneManager())
            editService->sceneManager()->invertSelection();
    });

    Ops::declare(reg, OperationId::Edit_SelectOpen, [editService] {
        if (!editService || !editService->sceneManager())
            return;
        auto* scene = editService->sceneManager();
        const Eg::GeometryContext ctx;
        Eg::VecAprEntityPtr openEntities;
        scene->forEachEntity([&](Eg::AprEntity* e) {
            if (!e || !e->visible())
                return;
            if (auto* layer = e->layer())
            {
                if (!layer->isVisible() || layer->isLocked())
                    return;
            }
            if (!Eg::Geo2DQuery::isClosedByType(e))
                openEntities.push_back(e);
        });
        scene->selectEntities(openEntities);
        APR_INFOF("[EditOperationRegistry] SelectOpen: selected %zu entities", openEntities.size());
    });

    Ops::declare(reg, OperationId::Edit_SelectDuplicates, [editService] {
        if (!editService || !editService->sceneManager())
            return;
        auto* scene = editService->sceneManager();
        const Eg::GeometryContext ctx;
        std::vector<Eg::AprEntity*> entities;
        scene->forEachEntity([&](Eg::AprEntity* e) {
            if (!e || !e->visible())
                return;
            if (auto* layer = e->layer())
            {
                if (!layer->isVisible() || layer->isLocked())
                    return;
            }
            entities.push_back(e);
        });

        std::vector<char> isDuplicate(entities.size(), 0);
        for (size_t i = 0; i < entities.size(); ++i)
        {
            for (size_t j = i + 1; j < entities.size(); ++j)
            {
                Eg::AprEntity* a = entities[i];
                Eg::AprEntity* b = entities[j];
                if (a->eType != b->eType)
                    continue;
                const Ut::BBox2d ba = a->getBbox();
                const Ut::BBox2d bb = b->getBbox();
                if (!ba.isValid() || !bb.isValid())
                    continue;
                const double tol = std::max(ctx.dTopology, 1e-6);
                if (std::abs(ba.minPt.x() - bb.minPt.x()) > tol || std::abs(ba.minPt.y() - bb.minPt.y()) > tol ||
                    std::abs(ba.maxPt.x() - bb.maxPt.x()) > tol || std::abs(ba.maxPt.y() - bb.maxPt.y()) > tol)
                    continue;
                const double lenA = Eg::Geo2DQuery::length(a, ctx);
                const double lenB = Eg::Geo2DQuery::length(b, ctx);
                if (std::abs(lenA - lenB) > tol)
                    continue;
                const double areaA = Eg::Geo2DQuery::area(a, ctx);
                const double areaB = Eg::Geo2DQuery::area(b, ctx);
                if (std::abs(areaA - areaB) > std::max(ctx.dArea, 1e-9))
                    continue;
                // Sampled point distance check: quick duplicate heuristic
                bool same = true;
                // C4：控制点比较只对声明了控制点能力的图元执行；
                // 其他类型走中心点退化比较，避免依赖基类默认空实现。
                if (Eg::supportsControlPointEditing(*a) && Eg::supportsControlPointEditing(*b))
                {
                    Ut::Vec2d bufA[64], bufB[64];
                    const size_t na = a->getControlPoints(bufA, 64);
                    const size_t nb = b->getControlPoints(bufB, 64);
                    if (na == nb && na > 0 && na <= 64)
                    {
                        for (size_t k = 0; k < na; ++k)
                        {
                            if ((bufA[k] - bufB[k]).length() > tol)
                            {
                                same = false;
                                break;
                            }
                        }
                    }
                    else
                    {
                        const Ut::Vec2d ca = (ba.minPt + ba.maxPt) * 0.5;
                        const Ut::Vec2d cb = (bb.minPt + bb.maxPt) * 0.5;
                        same = (ca - cb).length() <= tol;
                    }
                }
                else
                {
                    // Fallback: coarse check by center distance
                    const Ut::Vec2d ca = (ba.minPt + ba.maxPt) * 0.5;
                    const Ut::Vec2d cb = (bb.minPt + bb.maxPt) * 0.5;
                    same = (ca - cb).length() <= tol;
                }
                if (same)
                {
                    isDuplicate[i] = 1;
                    isDuplicate[j] = 1;
                }
            }
        }

        Eg::VecAprEntityPtr duplicates;
        for (size_t i = 0; i < entities.size(); ++i)
        {
            if (isDuplicate[i])
                duplicates.push_back(entities[i]);
        }
        scene->selectEntities(duplicates);
        APR_INFOF("[EditOperationRegistry] SelectDuplicates: selected %zu entities", duplicates.size());
    });

    Ops::declareParam(reg, OperationId::Edit_Nudge, [editService](const QVariantMap& params) {
        if (!editService)
            return;
        const double dx = params.value(QStringLiteral("dx")).toDouble();
        const double dy = params.value(QStringLiteral("dy")).toDouble();
        if (dx == 0.0 && dy == 0.0)
            return;
        editService->nudgeSelected(dx, dy, "Nudge");
    });

    Ops::declareParam(reg, OperationId::Edit_Fillet, [editService](const QVariantMap& params) {
        double radius = params.value("radius", -1.0).toDouble();
        if (radius < 0.0)
        {
            auto* scene = editService->sceneManager();
            if (!scene)
                return;
            auto selected = scene->getSelectedEntities();
            if (selected.size() < 2)
                return;
            bool ok = false;
            radius = HelpDialogService::getDouble(
                nullptr, QObject::tr("Fillet Radius"), QObject::tr("Radius:"), 5.0, 0.1, 10000.0, 2, &ok);
            if (!ok || radius < 0.1)
                return;
        }
        Eg::FilletChamfer::applyFillet(*editService, radius);
    });

    Ops::declareParam(reg, OperationId::Edit_Chamfer, [editService](const QVariantMap& params) {
        double distance = params.value("distance", -1.0).toDouble();
        if (distance < 0.0)
        {
            auto* scene = editService->sceneManager();
            if (!scene)
                return;
            auto selected = scene->getSelectedEntities();
            if (selected.size() < 2)
                return;
            bool ok = false;
            distance = HelpDialogService::getDouble(
                nullptr, QObject::tr("Chamfer Distance"), QObject::tr("Distance:"), 5.0, 0.1, 10000.0, 2, &ok);
            if (!ok || distance < 0.1)
                return;
        }
        Eg::FilletChamfer::applyChamfer(*editService, distance);
    });

    registerClipboardOps();
    registerTransformOps();
    registerGroupOps();
    registerTrimExtendOps();
    registerBreakJoinOps();
    registerBboxOps();
    registerDiscretizeOp();
    registerBezierOps();
    registerArrayOp();
    registerTextOps();
}

void EditOperationRegistry::registerClipboardOps()
{
    auto& reg = m_bus->registry();
    auto* editService = m_editService;
    auto* clipboard = m_clipboard;
    auto* hub = m_viewportActionHub;

    auto pasteAnchor = [hub]() -> Ut::Vec2d {
        Ut::Vec2d anchor(0, 0);
        if (hub && hub->viewport())
        {
            const QPoint cursorLocal = hub->viewport()->mapFromGlobal(QCursor::pos());
            const QRect viewRect = hub->viewport()->rect();
            if (viewRect.contains(cursorLocal))
            {
                const QPointF world = hub->viewport()->widgetToWorld(cursorLocal);
                anchor = Ut::Vec2d(world.x(), world.y());
            }
            else
            {
                const QPointF centerWorld = hub->viewport()->viewportCenterWorld();
                anchor = Ut::Vec2d(centerWorld.x(), centerWorld.y());
            }
        }
        if (anchor.x() == 0.0 && anchor.y() == 0.0)
            anchor = Ut::Vec2d(600.0, 400.0);
        return anchor;
    };

    auto pasteText = [editService, pasteAnchor](bool selectResult) -> bool {
        if (!editService)
            return false;
        auto* scene = editService->sceneManager();
        if (!scene)
            return false;
        const Ut::Vec2d anchor = pasteAnchor();
        QString err;
        Eg::AprGroup* group = TextPasteService::pasteClipboardText(scene, anchor, err, editService);
        if (!group)
        {
            if (!err.isEmpty())
                APR_WARNF("[PasteText] %s", err.toStdString().c_str());
            return false;
        }
        if (selectResult)
        {
            scene->clearSelection();
            std::vector<Eg::AprEntity*> leaves = group->flatten();
            if (!leaves.empty())
                scene->selectEntities(leaves);
        }
        return true;
    };

    auto pasteImage = [editService, pasteAnchor](bool selectResult) -> bool {
        if (!editService)
            return false;
        auto* scene = editService->sceneManager();
        if (!scene)
            return false;
        const Ut::Vec2d anchor = pasteAnchor();
        QString err;
        Eg::AprEntity* image = ImagePasteService::pasteClipboardImage(scene, anchor, err, nullptr, editService);
        if (!image)
        {
            if (!err.isEmpty())
                APR_WARNF("[PasteImage] %s", err.toStdString().c_str());
            return false;
        }
        APR_DEBUG("[PasteImage] Clipboard image pasted");
        if (selectResult)
        {
            scene->clearSelection();
            Eg::VecAprEntityPtr imgSel;
            imgSel.push_back(image);
            scene->selectEntities(imgSel);
        }
        return true;
    };

    Ops::declare(reg, OperationId::Edit_Copy, [editService, clipboard] {
        if (!editService || !clipboard)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        auto selected = scene->getSelectedEntities();
        if (selected.empty())
            return;
        std::vector<const Eg::AprEntity*> sources;
        sources.reserve(selected.size());
        for (Eg::AprEntity* e : selected)
        {
            if (e)
                sources.push_back(e);
        }
        clipboard->copy(sources.data(), sources.size());
    });

    Ops::declare(reg, OperationId::Edit_Cut, [editService, clipboard] {
        if (!editService || !clipboard)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        auto selected = scene->getSelectedEntities();
        if (selected.empty())
            return;
        std::vector<const Eg::AprEntity*> sources;
        sources.reserve(selected.size());
        for (Eg::AprEntity* e : selected)
            sources.push_back(e);
        clipboard->copy(sources.data(), sources.size());
        editService->deleteSelected("Cut");
    });

    Ops::declare(reg, OperationId::Edit_Paste, [editService, clipboard, pasteAnchor, pasteText, pasteImage] {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        if (clipboard && clipboard->hasContent())
        {
            const Ut::Vec2d pastePos = pasteAnchor();
            auto pasted = clipboard->paste(pastePos);
            if (pasted.empty())
                return;
            scene->clearSelection();
            const std::vector<Eg::EntityId> insertedIds = editService->addEntities(std::move(pasted), "Paste");
            Eg::VecAprEntityPtr pastedEntities;
            pastedEntities.reserve(insertedIds.size());
            for (Eg::EntityId id : insertedIds)
            {
                if (auto* ent = scene->findEntityById(id))
                    pastedEntities.push_back(ent);
            }
            if (!pastedEntities.empty())
                scene->selectEntities(pastedEntities);
            return;
        }
        if (pasteText(true))
            return;
        pasteImage(true);
    });

    Ops::declare(reg, OperationId::Edit_PasteText, [pasteText, parent = m_parentWidget] {
        if (!pasteText(true) && parent)
        {
            // 灰显已挡住「空剪贴板」这种最常见情况，这里是剪贴板内容与命令不匹配等
            // 仍可能失败的兜底：给用户可见提示，而不是只在日志里留一条 WARN。
            QMessageBox::warning(parent, QObject::tr("Paste as Text"),
                QObject::tr("Clipboard does not contain text that can be pasted."));
        }
    });

    Ops::declare(reg, OperationId::Edit_PasteImage, [pasteImage, parent = m_parentWidget] {
        if (!pasteImage(true) && parent)
        {
            QMessageBox::warning(parent, QObject::tr("Paste as Image"),
                QObject::tr("Clipboard does not contain an image that can be pasted."));
        }
    });

    Ops::declare(reg, OperationId::Edit_PasteInPlace, [editService, clipboard] {
        if (!editService || !clipboard)
            return;
        auto* scene = editService->sceneManager();
        if (!scene || !clipboard->hasContent())
            return;
        auto pasted = clipboard->pasteInPlace();
        if (pasted.empty())
            return;
        scene->clearSelection();
        const std::vector<Eg::EntityId> insertedIds = editService->addEntities(std::move(pasted), "Paste in Place");
        Eg::VecAprEntityPtr pastedEntities;
        pastedEntities.reserve(insertedIds.size());
        for (Eg::EntityId id : insertedIds)
        {
            if (auto* ent = scene->findEntityById(id))
                pastedEntities.push_back(ent);
        }
        if (!pastedEntities.empty())
            scene->selectEntities(pastedEntities);
    });

    Ops::declareParam(reg, OperationId::Edit_Duplicate, [=](const QVariantMap& params) {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        auto selected = scene->getSelectedEntities();
        if (selected.empty())
            return;

        TransformParameters tp;
        if (params.contains(QStringLiteral("moveX")))
        {
            tp.type = TransformType::Copy;
            tp.copyCount = params.value(QStringLiteral("copyCount"), 2).toInt();
            tp.moveX = params.value(QStringLiteral("moveX")).toDouble();
            tp.moveY = params.value(QStringLiteral("moveY")).toDouble();
        }
        else
        {
            tp = OpRegistryHelpers::collectDialogParams(TransformType::Copy, m_parentWidget);
        }
        if (tp.type != TransformType::Copy)
            return;

        const int copyCount = tp.copyCount >= 1 ? tp.copyCount : 2;
        const double dx = tp.moveX;
        const double dy = tp.moveY;

        std::vector<const Eg::AprEntity*> sources;
        sources.reserve(selected.size());
        for (Eg::AprEntity* e : selected)
        {
            if (e)
                sources.push_back(e);
        }

        std::vector<std::unique_ptr<Eg::AprEntity>> added;
        for (int i = 1; i < copyCount; ++i)
        {
            const double offX = dx * static_cast<double>(i);
            const double offY = dy * static_cast<double>(i);
            for (const Eg::AprEntity* src : sources)
            {
                auto snap = std::unique_ptr<Eg::AprEntity>(src->clone());
                if (!snap)
                    continue;
                snap->transform(Ut::Mat3d::translate(offX, offY));
                snap->id = 0;
                snap->setModified();
                added.emplace_back(std::move(snap));
            }
        }

        if (!added.empty())
            editService->addEntities(std::move(added), "Duplicate");
    });
}

void EditOperationRegistry::registerTransformOps()
{
    QWidget* parentWidget = m_parentWidget;
    auto& reg = m_bus->registry();
    auto* editService = m_editService;
    auto* clipboard = m_clipboard;
    auto* hub = m_viewportActionHub;
    auto* undoManager = m_undoManager;

    Ops::declareParamMutating(reg, OperationId::Edit_Move, [=](const QVariantMap& params) {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        auto selected = scene->getSelectedEntities();
        if (selected.empty())
            return;

        TransformParameters tp;
        if (params.contains(QStringLiteral("moveX")))
        {
            tp.type = TransformType::Move;
            tp.moveX = params.value(QStringLiteral("moveX")).toDouble();
            tp.moveY = params.value(QStringLiteral("moveY")).toDouble();
        }
        else
        {
            tp = OpRegistryHelpers::collectDialogParams(TransformType::Move, m_parentWidget);
        }
        if (tp.type != TransformType::Move)
            return;

        const auto ids = OpRegistryHelpers::collectIds(selected);
        editService->transformEntities(
            ids,
            [&]() {
                EntityTransform transform(scene);
                transform.moveByIds(ids, tp.moveX, tp.moveY);
            },
            "Move",
            false);
    });

    Ops::declareParamMutating(reg, OperationId::Edit_Rotate, [=](const QVariantMap& params) {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        auto selected = scene->getSelectedEntities();
        if (selected.empty())
            return;

        const auto ids = OpRegistryHelpers::collectIds(selected);
        double angleRad = 0.0;
        double centerX = 0.0;
        double centerY = 0.0;

        if (params.contains(QStringLiteral("angle")))
        {
            const double angleDeg = params.value(QStringLiteral("angle")).toDouble();
            angleRad = Ut::GeomMath::degToRad(-angleDeg);
            double minX, minY, maxX, maxY;
            if (OpRegistryHelpers::calcCombinedBounds(selected, minX, minY, maxX, maxY))
            {
                centerX = (minX + maxX) * 0.5;
                centerY = (minY + maxY) * 0.5;
            }
        }
        else
        {
            const TransformParameters tp = OpRegistryHelpers::collectDialogParams(TransformType::Rotate, m_parentWidget);
            if (tp.type != TransformType::Rotate || tp.rotateAngle == 0.0)
                return;
            angleRad = Ut::GeomMath::degToRad(tp.rotateAngle);
            if (tp.hasAnchor)
            {
                centerX = tp.anchorX;
                centerY = tp.anchorY;
            }
            else
            {
                double minX, minY, maxX, maxY;
                if (OpRegistryHelpers::calcCombinedBounds(selected, minX, minY, maxX, maxY))
                {
                    centerX = (minX + maxX) * 0.5;
                    centerY = (minY + maxY) * 0.5;
                }
            }
        }

        editService->transformEntities(
            ids,
            [&]() {
                EntityTransform transform(scene);
                transform.rotateByIds(ids, angleRad, centerX, centerY);
            },
            "Rotate",
            false);
    });

    Ops::declareParamMutating(reg, OperationId::Edit_Mirror, [=](const QVariantMap& params) {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        auto selected = scene->getSelectedEntities();
        if (selected.empty())
            return;

        const auto ids = OpRegistryHelpers::collectIds(selected);
        int axis = 0;
        double centerX = 0.0;
        double centerY = 0.0;
        bool useLine = false;
        double lineX1 = 0.0, lineY1 = 0.0, lineX2 = 0.0, lineY2 = 0.0;

        if (params.contains(QStringLiteral("mirrorAxis")))
        {
            axis = params.value(QStringLiteral("mirrorAxis")).toInt();
            centerX = params.value(QStringLiteral("mirrorCenterX")).toDouble();
            centerY = params.value(QStringLiteral("mirrorCenterY")).toDouble();
            if (axis == 2)
            {
                useLine = true;
                lineX1 = params.value(QStringLiteral("mirrorLineX1")).toDouble();
                lineY1 = params.value(QStringLiteral("mirrorLineY1")).toDouble();
                lineX2 = params.value(QStringLiteral("mirrorLineX2")).toDouble();
                lineY2 = params.value(QStringLiteral("mirrorLineY2")).toDouble();
            }
        }
        else
        {
            const TransformParameters tp = OpRegistryHelpers::collectDialogParams(TransformType::Mirror, m_parentWidget);
            if (tp.type != TransformType::Mirror)
                return;
            axis = tp.mirrorAxis;
            centerX = tp.mirrorCenterX;
            centerY = tp.mirrorCenterY;
            if (axis == 2)
            {
                useLine = true;
                lineX1 = tp.mirrorLineX1;
                lineY1 = tp.mirrorLineY1;
                lineX2 = tp.mirrorLineX2;
                lineY2 = tp.mirrorLineY2;
            }
        }

        editService->transformEntities(
            ids,
            [&]() {
                EntityTransform transform(scene);
                if (useLine)
                    transform.mirrorByLineIds(ids, lineX1, lineY1, lineX2, lineY2);
                else
                    transform.mirrorByIds(ids, axis, centerX, centerY);
            },
            "Mirror",
            false);
    });

    Ops::declareMutating(reg, OperationId::Edit_MirrorH, [editService] {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        auto selected = scene->getSelectedEntities();
        if (selected.empty())
            return;
        const auto ids = OpRegistryHelpers::collectIds(selected);
        double minX, minY, maxX, maxY;
        const double centerX =
            OpRegistryHelpers::calcCombinedBounds(selected, minX, minY, maxX, maxY) ? (minX + maxX) * 0.5 : 0.0;
        editService->transformEntities(
            ids,
            [&]() {
                EntityTransform transform(scene);
                transform.mirrorByIds(ids, 1, centerX, 0.0);
            },
            "Mirror Horizontal",
            false);
    });

    Ops::declareMutating(reg, OperationId::Edit_MirrorV, [editService] {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        auto selected = scene->getSelectedEntities();
        if (selected.empty())
            return;
        const auto ids = OpRegistryHelpers::collectIds(selected);
        double minX, minY, maxX, maxY;
        const double centerY =
            OpRegistryHelpers::calcCombinedBounds(selected, minX, minY, maxX, maxY) ? (minY + maxY) * 0.5 : 0.0;
        editService->transformEntities(
            ids,
            [&]() {
                EntityTransform transform(scene);
                transform.mirrorByIds(ids, 0, 0.0, centerY);
            },
            "Mirror Vertical",
            false);
    });

    Ops::declareParamMutating(reg, OperationId::Edit_Align, [editService](const QVariantMap& params) {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        auto selected = scene->getSelectedEntities();
        if (selected.empty())
            return;
        const int mode = params.value(QStringLiteral("mode"), 0).toInt();
        const auto ids = OpRegistryHelpers::collectIds(selected);
        editService->transformEntities(
            ids,
            [&]() {
                EntityTransform transform(scene);
                transform.alignByIds(ids, OpRegistryHelpers::toEntityAlign(mode));
            },
            "Align",
            false);
    });

    Ops::declareParamMutating(reg, OperationId::Edit_Distribute, [editService](const QVariantMap& params) {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        auto selected = scene->getSelectedEntities();
        if (selected.size() < 3)
            return;
        const int mode = params.value(QStringLiteral("mode"), 0).toInt(); // 0=H,1=V
        const auto ids = OpRegistryHelpers::collectIds(selected);

        struct Item
        {
            Eg::EntityId id{ 0 };
            double center{ 0.0 };
        };
        std::vector<Item> items;
        items.reserve(selected.size());
        for (Eg::AprEntity* e : selected)
        {
            if (!e)
                continue;
            const Ut::BBox2d b = e->getBbox();
            if (!b.isValid())
                continue;
            const Ut::Vec2d c = (b.minPt + b.maxPt) * 0.5;
            items.push_back({ e->id, mode == 1 ? c.y() : c.x() });
        }
        if (items.size() < 3)
            return;
        std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.center < b.center; });
        const double first = items.front().center;
        const double last = items.back().center;
        const double step = (last - first) / static_cast<double>(items.size() - 1);
        if (std::abs(step) < 1e-12)
            return;

        std::vector<std::pair<Eg::EntityId, double>> moves;
        for (size_t i = 1; i + 1 < items.size(); ++i)
        {
            const double target = first + step * static_cast<double>(i);
            moves.push_back({ items[i].id, target - items[i].center });
        }

        editService->transformEntities(
            ids,
            [&]() {
                EntityTransform transform(scene);
                for (const auto& m : moves)
                {
                    if (mode == 1)
                        transform.moveById(m.first, 0.0, m.second);
                    else
                        transform.moveById(m.first, m.second, 0.0);
                }
            },
            "Distribute",
            false);
    });
}

void EditOperationRegistry::registerGroupOps()
{
    QWidget* parentWidget = m_parentWidget;
    auto& reg = m_bus->registry();
    auto* editService = m_editService;

    Ops::declareMutating(reg, OperationId::Edit_GroupToggle, [editService] {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        bool hasGroup = false;
        for (Eg::AprEntity* e : scene->getSelectedEntities())
        {
            if (e && e->group())
            {
                hasGroup = true;
                break;
            }
        }
        if (hasGroup)
            editService->ungroupSelectedEntities();
        else
        {
            auto selected = scene->getSelectedEntities();
            if (selected.size() >= 2)
            {
                std::vector<Eg::EntityId> ids;
                ids.reserve(selected.size());
                for (Eg::AprEntity* e : selected)
                {
                    if (e)
                        ids.push_back(e->id);
                }
                editService->groupEntities(ids, "Group");
            }
        }
    });

    Ops::declareMutating(reg, OperationId::Edit_Ungroup, [editService] {
        if (editService)
            editService->ungroupSelectedEntities();
    });
}

void EditOperationRegistry::registerTrimExtendOps()
{
    QWidget* parentWidget = m_parentWidget;
    auto& reg = m_bus->registry();
    auto* editService = m_editService;

    Ops::declareParamMutating(reg, OperationId::Edit_Trim, [editService](const QVariantMap& params) {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        TransformParameters tp = TransformParameters::createTrim(params.value(QStringLiteral("targetId")).toULongLong(),
            params.value(QStringLiteral("boundaryId")).toULongLong());
        Eg::AprEntity* target = nullptr;
        Eg::AprEntity* boundary = nullptr;
        if (!OpRegistryHelpers::resolveTargetAndBoundary(editService, tp, target, boundary))
            return;

        OpRegistryHelpers::LineSegment2D targetSeg, boundarySeg;
        if (!OpRegistryHelpers::extractLineSegment(target, targetSeg) || !extractLineSegment(boundary, boundarySeg))
            return;

        double hitX = 0.0, hitY = 0.0;
        if (!OpRegistryHelpers::segmentIntersection(targetSeg, boundarySeg, hitX, hitY))
            return;

        const double d1 = (hitX - targetSeg.x1) * (hitX - targetSeg.x1) + (hitY - targetSeg.y1) * (hitY - targetSeg.y1);
        const double d2 = (hitX - targetSeg.x2) * (hitX - targetSeg.x2) + (hitY - targetSeg.y2) * (hitY - targetSeg.y2);
        const double newX1 = (d1 <= d2) ? hitX : targetSeg.x1;
        const double newY1 = (d1 <= d2) ? hitY : targetSeg.y1;
        const double newX2 = (d1 <= d2) ? targetSeg.x2 : hitX;
        const double newY2 = (d1 <= d2) ? targetSeg.y2 : hitY;
        const double newLenSq = (newX2 - newX1) * (newX2 - newX1) + (newY2 - newY1) * (newY2 - newY1);
        if (newLenSq < 1e-12)
            return;

        const std::vector<Eg::EntityId> ids{ target->id };
        editService->transformEntities(
            ids,
            [&]() {
                auto* line = static_cast<Eg::AprLine*>(target);
                line->setPointAt(0, Ut::Vec2d(newX1, newY1));
                line->setPointAt(1, Ut::Vec2d(newX2, newY2));
                line->basePoint = line->pointRef()[0];
            },
            "Trim",
            false);
    });

    Ops::declareParamMutating(reg, OperationId::Edit_Extend, [editService](const QVariantMap& params) {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        TransformParameters tp =
            TransformParameters::createExtend(params.value(QStringLiteral("targetId")).toULongLong(),
                params.value(QStringLiteral("boundaryId")).toULongLong());
        Eg::AprEntity* target = nullptr;
        Eg::AprEntity* boundary = nullptr;
        if (!OpRegistryHelpers::resolveTargetAndBoundary(editService, tp, target, boundary))
            return;

        OpRegistryHelpers::LineSegment2D targetSeg, boundarySeg;
        if (!OpRegistryHelpers::extractLineSegment(target, targetSeg) || !extractLineSegment(boundary, boundarySeg))
            return;

        const double tx = targetSeg.x2 - targetSeg.x1;
        const double ty = targetSeg.y2 - targetSeg.y1;
        const double tlen = std::sqrt(tx * tx + ty * ty);
        if (tlen < 1e-12)
            return;
        const double ux = tx / tlen, uy = ty / tlen;
        const double ext = tlen * 100.0;

        OpRegistryHelpers::LineSegment2D rayFromP1, rayFromP2;
        rayFromP1.x1 = targetSeg.x1 - ux * ext;
        rayFromP1.y1 = targetSeg.y1 - uy * ext;
        rayFromP1.x2 = targetSeg.x1;
        rayFromP1.y2 = targetSeg.y1;
        rayFromP2.x1 = targetSeg.x2;
        rayFromP2.y1 = targetSeg.y2;
        rayFromP2.x2 = targetSeg.x2 + ux * ext;
        rayFromP2.y2 = targetSeg.y2 + uy * ext;

        double hitX1 = 0.0, hitY1 = 0.0, hitX2 = 0.0, hitY2 = 0.0;
        const bool ok1 = segmentIntersection(rayFromP1, boundarySeg, hitX1, hitY1);
        const bool ok2 = segmentIntersection(rayFromP2, boundarySeg, hitX2, hitY2);
        if (!ok1 && !ok2)
            return;

        const double d1 =
            (hitX1 - targetSeg.x1) * (hitX1 - targetSeg.x1) + (hitY1 - targetSeg.y1) * (hitY1 - targetSeg.y1);
        const double d2 =
            (hitX2 - targetSeg.x2) * (hitX2 - targetSeg.x2) + (hitY2 - targetSeg.y2) * (hitY2 - targetSeg.y2);
        double newX1 = targetSeg.x1, newY1 = targetSeg.y1;
        double newX2 = targetSeg.x2, newY2 = targetSeg.y2;
        if (ok1 && (!ok2 || d1 >= d2))
        {
            newX1 = hitX1;
            newY1 = hitY1;
        }
        else if (ok2)
        {
            newX2 = hitX2;
            newY2 = hitY2;
        }

        const double newLenSq = (newX2 - newX1) * (newX2 - newX1) + (newY2 - newY1) * (newY2 - newY1);
        if (newLenSq <= tlen * tlen)
            return;

        const std::vector<Eg::EntityId> ids{ target->id };
        editService->transformEntities(
            ids,
            [&]() {
                auto* line = static_cast<Eg::AprLine*>(target);
                line->setPointAt(0, Ut::Vec2d(newX1, newY1));
                line->setPointAt(1, Ut::Vec2d(newX2, newY2));
                line->basePoint = line->pointRef()[0];
            },
            "Extend",
            false);
    });
}

void EditOperationRegistry::registerBreakJoinOps()
{
    auto& reg = m_bus->registry();
    auto* editService = m_editService;

    Ops::declareMutating(reg, OperationId::Edit_Break, [editService] {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        auto selected = scene->getSelectedEntities();
        if (selected.size() < 2)
            return;
        const Eg::GeometryContext ctx;

        SceneEditBatch batch;
        // Split each selected entity by intersections with other selected entities.
        for (Eg::AprEntity* entity : selected)
        {
            if (!entity)
                continue;
            std::vector<std::unique_ptr<Eg::AprEntity>> pieces;
            pieces.push_back(std::unique_ptr<Eg::AprEntity>(entity->clone()));

            bool changed = false;
            for (Eg::AprEntity* cutter : selected)
            {
                if (!cutter || cutter == entity)
                    continue;
                std::vector<std::unique_ptr<Eg::AprEntity>> nextPieces;
                for (auto& piece : pieces)
                {
                    auto split = Eg::Geo2DEdit::splitAtIntersections(piece.get(), cutter, ctx);
                    if (split.size() > 1)
                    {
                        changed = true;
                        for (auto& s : split)
                            nextPieces.push_back(std::move(s));
                    }
                    else
                    {
                        nextPieces.push_back(std::move(piece));
                    }
                }
                pieces = std::move(nextPieces);
            }

            if (changed && !pieces.empty())
            {
                batch.toRemove.push_back(entity->id);
                for (auto& p : pieces)
                {
                    if (p)
                        batch.toAdd.push_back(std::move(p));
                }
            }
        }
        if (!batch.empty())
            editService->applyEditBatch(std::move(batch), "Break");
    });

    Ops::declareMutating(reg, OperationId::Edit_Join, [editService] {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        auto selected = scene->getSelectedEntities();
        if (selected.size() < 2)
            return;
        const Eg::GeometryContext ctx;

        std::vector<std::unique_ptr<Eg::AprEntity>> items;
        std::vector<Eg::EntityId> removeIds;
        items.reserve(selected.size());
        for (Eg::AprEntity* e : selected)
        {
            if (!e)
                continue;
            items.push_back(std::unique_ptr<Eg::AprEntity>(e->clone()));
            removeIds.push_back(e->id);
        }

        bool mergedAny = false;
        bool merged = true;
        while (merged && items.size() > 1)
        {
            merged = false;
            for (size_t i = 0; i < items.size() && !merged; ++i)
            {
                for (size_t j = i + 1; j < items.size(); ++j)
                {
                    auto res = Eg::Geo2DEdit::merge(items[i].get(), items[j].get(), ctx);
                    if (!res.empty() && res.front())
                    {
                        items[i] = std::move(res.front());
                        items.erase(items.begin() + static_cast<long>(j));
                        merged = true;
                        mergedAny = true;
                        break;
                    }
                }
            }
        }

        if (!mergedAny)
            return;

        SceneEditBatch batch;
        batch.toRemove = std::move(removeIds);
        for (auto& it : items)
        {
            if (it)
                batch.toAdd.push_back(std::move(it));
        }
        if (!batch.empty())
            editService->applyEditBatch(std::move(batch), "Join");
    });
}

void EditOperationRegistry::registerBboxOps()
{
    auto& reg = m_bus->registry();
    auto* editService = m_editService;

    Ops::declare(reg, OperationId::Edit_GetBbox, [editService] {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        Eg::AprEntity* entity = scene->getSelectedEntity();
        if (!entity)
            return;
        const Ut::BBox2d bbox = entity->getBbox();
        APR_DEBUGF("[GetBbox] entity=%llu bbox=(%.3f, %.3f)-(%.3f, %.3f)",
            static_cast<unsigned long long>(entity->id),
            bbox.minPt.x(),
            bbox.minPt.y(),
            bbox.maxPt.x(),
            bbox.maxPt.y());
    });
}

void EditOperationRegistry::registerDiscretizeOp()
{
    auto& reg = m_bus->registry();
    auto* editService = m_editService;

    Ops::declare(reg, OperationId::Edit_Discretize, [editService] {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        Eg::AprEntity* entity = scene->getSelectedEntity();
        if (!entity)
        {
            auto all = scene->getAllEntities();
            if (all.empty())
                return;
            entity = all.front();
        }

        Eg::EntityDiscretizer discretizer;
        std::vector<Ut::Vec2dVector> vOutLines;
        if (!discretizer.doDiscretize(entity, vOutLines) || vOutLines.empty())
            return;

        SceneEditBatch batch;
        batch.toRemove.push_back(entity->id);
        for (const auto& line : vOutLines)
        {
            if (line.size() < 2)
                continue;
            batch.toAdd.push_back(std::make_unique<Eg::AprLine>(line));
        }
        if (!batch.toAdd.empty())
            editService->applyEditBatch(std::move(batch), "Discretize");
    });
}

void EditOperationRegistry::registerBezierOps()
{
    auto& reg = m_bus->registry();
    auto* editService = m_editService;

    Ops::declare(reg, OperationId::Edit_BezierToggle, [this, editService] {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        const OperationId target = OpRegistryHelpers::canMergeSelectedBeziers(scene) ? OperationId::Edit_MergeBezier
                                                                                     : OperationId::Edit_SplitBezier;
        if (m_bus)
            m_bus->run(target);
    });

    Ops::declareParam(reg, OperationId::Edit_SplitBezier, [editService](const QVariantMap& params) {
        if (!editService)
            return;
        auto* scene = editService->sceneManager();
        if (!scene)
            return;
        const double dT = params.value(QStringLiteral("t"), 0.5).toDouble();
        if (dT <= 0.0 || dT >= 1.0)
            return;
        const auto selected = scene->getSelectedEntities();
        if (selected.empty())
            return;

        SceneEditBatch batch;
        int nSplit = 0;
        for (Eg::AprEntity* e : selected)
        {
            if (!e || e->eType != Eg::EType::BEZIER)
                continue;
            auto* bezier = static_cast<Eg::AprBezier*>(e);
            auto pair = Eg::BezierAlgorithms::splitBezier(bezier, dT);
            batch.toRemove.push_back(e->id);
            batch.toAdd.push_back(std::make_unique<Eg::AprBezier>(pair.first));
            batch.toAdd.push_back(std::make_unique<Eg::AprBezier>(pair.second));
            ++nSplit;
        }
        if (nSplit > 0)
            editService->applyEditBatch(std::move(batch), "Split Bezier");
    });

    Ops::declare(reg, OperationId::Edit_MergeBezier, [editService] {
        if (!editService)
            return;

        auto* scene = editService->sceneManager();
        if (!scene)
            return;

        std::vector<Eg::AprEntity*> vCubic;
        std::vector<Eg::AprEntity*> vQuad;
        OpRegistryHelpers::collectBezierCandidates(scene, vCubic, vQuad);

        SceneEditBatch batch;
        if (vCubic.size() == 2)
        {
            auto* b1 = static_cast<Eg::AprBezier*>(vCubic[0]);
            auto* b2 = static_cast<Eg::AprBezier*>(vCubic[1]);
            auto merged = Eg::BezierAlgorithms::mergeBeziers(b1, b2);
            if (merged)
            {
                batch.toRemove.push_back(vCubic[0]->id);
                batch.toRemove.push_back(vCubic[1]->id);
                batch.toAdd.push_back(std::make_unique<Eg::AprBezier>(*merged));
            }
        }
        else if (vQuad.size() == 2)
        {
            auto* b1 = static_cast<Eg::AprBezier2*>(vQuad[0]);
            auto* b2 = static_cast<Eg::AprBezier2*>(vQuad[1]);
            auto merged = Eg::BezierAlgorithms::mergeBeziers(b1, b2);
            if (merged)
            {
                batch.toRemove.push_back(vQuad[0]->id);
                batch.toRemove.push_back(vQuad[1]->id);
                batch.toAdd.push_back(std::make_unique<Eg::AprBezier2>(*merged));
            }
        }
        if (!batch.empty())
            editService->applyEditBatch(std::move(batch), "Merge Bezier");
    });
}

void EditOperationRegistry::registerArrayOp()
{
    auto& reg = m_bus->registry();
    Ops::declare(reg, OperationId::Edit_Array, [m_algorithmRunner = m_algorithmRunner] {
        if (!m_algorithmRunner)
            return;
        OperationRequest req;
        req.id = OperationId::Algo_Array;
        req.source = OperationSource::Menu;
        m_algorithmRunner->runForOperation(OperationId::Algo_Array, req);
    });
}

void EditOperationRegistry::registerTextOps()
{
    auto& reg = m_bus->registry();
    auto* editService = m_editService;
    QWidget* parentWidget = m_parentWidget;

    Ops::declare(reg, OperationId::Edit_TextToPath, [editService] {
        if (!editService || !editService->sceneManager())
            return;
        auto* scene = editService->sceneManager();
        const auto selected = scene->getSelectedEntities();
        if (selected.empty())
            return;

        SceneEditBatch batch;
        Eg::TextConverter converter;
        int converted = 0;
        for (Eg::AprEntity* e : selected)
        {
            if (!e || e->eType != Eg::EType::TEXT)
                continue;
            auto* text = static_cast<Eg::AprText*>(e);
            Eg::InputTextParam param;
            param.strText = text->textStr();
            param.strFontFamily = text->fontNameStr();
            param.dFontSize = text->dHeight;
            param.bBold = text->bBold;
            param.bItalic = text->bItalic;
            param.pos = Ut::Vec2d(text->basePoint.x(), text->basePoint.y());
            param.nAlignment = (text->hAlign == Eg::AprTextHAlign::Center) ? 1
                : (text->hAlign == Eg::AprTextHAlign::Right)                 ? 2
                                                                              : 0;

            auto lines = converter.doConvert(param);
            if (lines.empty())
                continue;
            if (std::abs(text->dRotation) > 1e-12)
            {
                const Ut::Mat3d rot = Ut::Mat3d::rotateAround(text->dRotation, Ut::Vec2d(text->basePoint.x(), text->basePoint.y()));
                for (auto& line : lines)
                {
                    if (line)
                        line->transform(rot);
                }
            }
            for (auto& line : lines)
            {
                if (line)
                    batch.toAdd.push_back(std::move(line));
            }
            batch.toRemove.push_back(text->id);
            ++converted;
        }

        if (converted > 0 && !batch.empty())
        {
            editService->applyEditBatch(std::move(batch), "Convert Text to Path");
            APR_INFOF("[EditOperationRegistry] TextToPath: converted %d text entities", converted);
        }
    });

    Ops::declare(reg, OperationId::Edit_ConvertToPath, [editService] {
        if (!editService || !editService->sceneManager())
            return;
        auto* scene = editService->sceneManager();
        const auto selected = scene->getSelectedEntities();
        if (selected.empty())
            return;

        auto toPathFromPolyline = [](const Ut::Vec2dVector& pts, bool closed, const Eg::AprEntity* src) -> std::unique_ptr<Eg::AprPath> {
            if (pts.size() < 2)
                return nullptr;
            auto p = std::make_unique<Eg::AprPath>();
            p->basePoint = pts.front();
            p->bClosed = closed;
            size_t end = pts.size();
            if (closed && end > 1 && (pts.front() - pts.back()).length() < 1e-6)
                --end;
            for (size_t i = 1; i < end; ++i)
            {
                Eg::AprPathSeg seg;
                seg.kind = Eg::AprPathSegKind::Line;
                seg.end = pts[i];
                p->addSegment(seg);
            }
            if (src)
            {
                p->setLayer(src->layer());
                p->setLayerId(src->layerId());
                p->setOverrideColor(src->getColor());
            }
            return p;
        };

        std::function<std::vector<std::unique_ptr<Eg::AprEntity>>(Eg::AprEntity*)> convertOne;
        convertOne = [&](Eg::AprEntity* e) -> std::vector<std::unique_ptr<Eg::AprEntity>> {
            std::vector<std::unique_ptr<Eg::AprEntity>> out;
            if (!e)
                return out;
            if (e->eType == Eg::EType::PATH)
            {
                out.push_back(std::unique_ptr<Eg::AprEntity>(e->clone()));
                return out;
            }
            if (e->eType == Eg::EType::LINE)
            {
                auto* line = static_cast<Eg::AprLine*>(e);
                const auto& pts = line->pointRef();
                if (pts.size() < 2)
                    return out;
                auto p = std::make_unique<Eg::AprPath>();
                p->basePoint = pts.front();
                p->bClosed = line->bClosed;
                for (size_t i = 1; i < pts.size(); ++i)
                {
                    Eg::AprPathSeg seg;
                    seg.kind = Eg::AprPathSegKind::Line;
                    seg.end = pts[i];
                    p->addSegment(seg);
                }
                p->setLayer(e->layer()); p->setLayerId(e->layerId()); p->setOverrideColor(e->getColor());
                out.push_back(std::move(p));
                return out;
            }
            if (e->eType == Eg::EType::POLYGON)
            {
                auto* poly = static_cast<Eg::AprPolygon*>(e);
                const auto& v = poly->vertices();
                if (v.size() < 2)
                    return out;
                auto p = toPathFromPolyline(Ut::Vec2dVector(v.begin(), v.end()), poly->bClosed, e);
                if (p) out.push_back(std::move(p));
                return out;
            }
            if (e->eType == Eg::EType::BEZIER)
            {
                auto* b = static_cast<Eg::AprBezier*>(e);
                auto p = std::make_unique<Eg::AprPath>();
                p->basePoint = b->basePoint;
                Eg::AprPathSeg seg;
                seg.kind = Eg::AprPathSegKind::Cubic;
                seg.c1 = b->ptCtrl0;
                seg.c2 = b->ptCtrl1;
                seg.end = b->ptEnd;
                p->addSegment(seg);
                p->setLayer(e->layer()); p->setLayerId(e->layerId()); p->setOverrideColor(e->getColor());
                out.push_back(std::move(p));
                return out;
            }
            if (e->eType == Eg::EType::BEZIER2)
            {
                auto* b = static_cast<Eg::AprBezier2*>(e);
                auto p = std::make_unique<Eg::AprPath>();
                p->basePoint = b->basePoint;
                Eg::AprPathSeg seg;
                seg.kind = Eg::AprPathSegKind::Quad;
                seg.c1 = b->ptCtrl;
                seg.end = b->ptEnd;
                p->addSegment(seg);
                p->setLayer(e->layer()); p->setLayerId(e->layerId()); p->setOverrideColor(e->getColor());
                out.push_back(std::move(p));
                return out;
            }
            if (e->eType == Eg::EType::ARC)
            {
                auto* a = static_cast<Eg::AprArc*>(e);
                auto p = std::make_unique<Eg::AprPath>();
                const double sx = a->basePoint.x() + a->dRadius * std::cos(a->dStartAngle);
                const double sy = a->basePoint.y() + a->dRadius * std::sin(a->dStartAngle);
                const double ex = a->basePoint.x() + a->dRadius * std::cos(a->dEndAngle);
                const double ey = a->basePoint.y() + a->dRadius * std::sin(a->dEndAngle);
                p->basePoint = {sx, sy};
                Eg::AprPathSeg seg;
                seg.kind = Eg::AprPathSegKind::Arc;
                seg.end = {ex, ey};
                seg.arcCenter = a->basePoint;
                seg.arcRadius = a->dRadius;
                seg.arcStartAngle = a->dStartAngle;
                seg.arcEndAngle = a->dEndAngle;
                seg.arcCCW = (a->dEndAngle >= a->dStartAngle);
                p->addSegment(seg);
                p->setLayer(e->layer()); p->setLayerId(e->layerId()); p->setOverrideColor(e->getColor());
                out.push_back(std::move(p));
                return out;
            }
            if (e->eType == Eg::EType::CIRCLE)
            {
                auto* c = static_cast<Eg::AprCircle*>(e);
                auto p = std::make_unique<Eg::AprPath>();
                const double r = c->dRadius;
                p->basePoint = {c->basePoint.x() + r, c->basePoint.y()};
                Eg::AprPathSeg s1; s1.kind = Eg::AprPathSegKind::Arc;
                s1.end = {c->basePoint.x() - r, c->basePoint.y()};
                s1.arcCenter = c->basePoint; s1.arcRadius = r; s1.arcStartAngle = 0.0; s1.arcEndAngle = M_PI; s1.arcCCW = true;
                p->addSegment(s1);
                Eg::AprPathSeg s2; s2.kind = Eg::AprPathSegKind::Arc;
                s2.end = p->basePoint;
                s2.arcCenter = c->basePoint; s2.arcRadius = r; s2.arcStartAngle = M_PI; s2.arcEndAngle = 2.0 * M_PI; s2.arcCCW = true;
                p->addSegment(s2);
                p->bClosed = true;
                p->setLayer(e->layer()); p->setLayerId(e->layerId()); p->setOverrideColor(e->getColor());
                out.push_back(std::move(p));
                return out;
            }
            if (e->eType == Eg::EType::ELLIPSE)
            {
                // Fallback: flatten to polyline path (preserves shape, loses exact ellipse param)
                auto pts = Eg::Geo2DPath::toPolyline(e, Eg::GeometryContext{});
                auto p = toPathFromPolyline(pts, true, e);
                if (p) out.push_back(std::move(p));
                return out;
            }
            if (e->eType == Eg::EType::SMARTLINE)
            {
                auto* sl = static_cast<Eg::AprSmartLine*>(e);
                auto p = std::make_unique<Eg::AprPath>();
                p->basePoint = sl->basePoint;
                p->bClosed = sl->bClosed;
                for (size_t i = 0; i < sl->segmentCount(); ++i)
                {
                    const Eg::AprEntity* segEnt = sl->segment(i);
                    if (!segEnt) continue;
                    if (segEnt->eType == Eg::EType::LINE)
                    {
                        auto* ln = static_cast<const Eg::AprLine*>(segEnt);
                        const auto& pts = ln->pointRef();
                        for (size_t j = 1; j < pts.size(); ++j)
                        {
                            Eg::AprPathSeg ps; ps.kind = Eg::AprPathSegKind::Line; ps.end = pts[j];
                            p->addSegment(ps);
                        }
                    }
                    else if (segEnt->eType == Eg::EType::BEZIER)
                    {
                        auto* b = static_cast<const Eg::AprBezier*>(segEnt);
                        Eg::AprPathSeg ps; ps.kind = Eg::AprPathSegKind::Cubic; ps.c1 = b->ptCtrl0; ps.c2 = b->ptCtrl1; ps.end = b->ptEnd;
                        p->addSegment(ps);
                    }
                    else if (segEnt->eType == Eg::EType::BEZIER2)
                    {
                        auto* b = static_cast<const Eg::AprBezier2*>(segEnt);
                        Eg::AprPathSeg ps; ps.kind = Eg::AprPathSegKind::Quad; ps.c1 = b->ptCtrl; ps.end = b->ptEnd;
                        p->addSegment(ps);
                    }
                    else if (segEnt->eType == Eg::EType::ARC)
                    {
                        auto* a = static_cast<const Eg::AprArc*>(segEnt);
                        Eg::AprPathSeg ps; ps.kind = Eg::AprPathSegKind::Arc; ps.end = a->value(1.0);
                        ps.arcCenter = a->basePoint; ps.arcRadius = a->dRadius; ps.arcStartAngle = a->dStartAngle; ps.arcEndAngle = a->dEndAngle; ps.arcCCW = (a->dEndAngle >= a->dStartAngle);
                        p->addSegment(ps);
                    }
                    else
                    {
                        // fallback: flatten segment
                        auto pts = Eg::Geo2DPath::toPolyline(segEnt, Eg::GeometryContext{});
                        if (pts.size() >= 2)
                        {
                            for (size_t j = 1; j < pts.size(); ++j)
                            {
                                Eg::AprPathSeg ps; ps.kind = Eg::AprPathSegKind::Line; ps.end = pts[j]; p->addSegment(ps);
                            }
                        }
                    }
                }
                p->setLayer(e->layer()); p->setLayerId(e->layerId()); p->setOverrideColor(e->getColor());
                out.push_back(std::move(p));
                return out;
            }
            if (e->eType == Eg::EType::TEXT)
            {
                // Convert text to paths via TextConverter -> SmartLine outlines -> AprPath
                auto* text = static_cast<Eg::AprText*>(e);
                Eg::TextConverter converter;
                Eg::InputTextParam param;
                param.strText = text->textStr();
                param.strFontFamily = text->fontNameStr();
                param.dFontSize = text->dHeight;
                param.bBold = text->bBold;
                param.bItalic = text->bItalic;
                param.pos = Ut::Vec2d(text->basePoint.x(), text->basePoint.y());
                param.nAlignment = (text->hAlign == Eg::AprTextHAlign::Center) ? 1
                    : (text->hAlign == Eg::AprTextHAlign::Right)                 ? 2 : 0;
                auto lines = converter.doConvert(param);
                if (std::abs(text->dRotation) > 1e-12)
                {
                    const Ut::Mat3d rot = Ut::Mat3d::rotateAround(text->dRotation, Ut::Vec2d(text->basePoint.x(), text->basePoint.y()));
                    for (auto& line : lines) { if (line) line->transform(rot); }
                }
                for (auto& line : lines)
                {
                    if (!line) continue;
                    auto converted = convertOne(line.get());
                    for (auto& c : converted) out.push_back(std::move(c));
                }
                return out;
            }

            // Fallback: flatten any other supported shape to a polyline path
            auto pts = Eg::Geo2DPath::toPolyline(e, Eg::GeometryContext{});
            if (pts.size() >= 2)
            {
                bool closed = Eg::Geo2DPath::isClosedContour(e, Eg::GeometryContext{});
                auto p = toPathFromPolyline(pts, closed, e);
                if (p) out.push_back(std::move(p));
            }
            return out;
        };

        SceneEditBatch batch;
        int converted = 0;
        for (Eg::AprEntity* e : selected)
        {
            if (!e) continue;
            auto paths = convertOne(e);
            if (paths.empty())
                continue;
            for (auto& p : paths)
                batch.toAdd.push_back(std::move(p));
            batch.toRemove.push_back(e->id);
            ++converted;
        }
        if (converted > 0 && !batch.empty())
        {
            editService->applyEditBatch(std::move(batch), "Convert to Path");
            APR_INFOF("[EditOperationRegistry] ConvertToPath: converted %d entities", converted);
        }
    });

    Ops::declare(reg, OperationId::Edit_TextOnPath, [parentWidget] {
        if (parentWidget)
        {
            QMessageBox::information(parentWidget, QObject::tr("Text on Path"),
                QObject::tr("Text on Path is planned. Current data model does not yet store path-following text; "
                            "this command will be enabled once the text/path binding model is added."));
        }
    });

    Ops::declare(reg, OperationId::Edit_VariableText, [parentWidget] {
        if (parentWidget)
        {
            QMessageBox::information(parentWidget, QObject::tr("Variable Text"),
                QObject::tr("Variable Text is planned. It requires a variable placeholder model and render-time substitution; "
                            "the command entry is now wired for future implementation."));
        }
    });
}