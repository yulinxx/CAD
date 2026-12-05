/**
 * @file EntityPropertySelectionRegressionTests.cpp
 * @brief 属性面板编辑后的拾取回归测试
 *
 * 复现：在属性页把 "Start Point" / "Center" 改到新位置后，图元已经画到新位置，
 * 但场景空间索引仍是旧 AABB，导致在新位置点选不到。
 *
 * 这些用例走真实的 EntityPropertyEditSession2D -> Entity2DPropertyProvider 链路，
 * 断言编辑完成后 queryByPoint 能命中新位置、撤销后又能回到旧位置。
 */

#include <gtest/gtest.h>

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/SceneWriteGateway.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Edit/UndoRedoManager.h"
#include "Engine2D/AprEntity/AprCircle.h"
#include "Engine2D/AprEntity/AprLine.h"

#include "UI/Dlg/PropertyItem.h"
#include "UI2D/Service/EntityPropertyEditSession2D.h"

#include <memory>
#include <vector>

namespace
{
    PropertyItem epsrPointItem(const QString& category, const QString& name)
    {
        PropertyItem item;
        item.category = category;
        item.name = name;
        item.editable = true;
        item.editType = PropertyEditType::Point2d;
        return item;
    }

    bool epsrContains(const Eg::VecAprEntityPtr& hits, Eg::EntityId id)
    {
        for (const Eg::AprEntity* entity : hits)
        {
            if (entity && entity->id == id)
            {
                return true;
            }
        }
        return false;
    }
}  // namespace

TEST(EntityPropertySelectionRegressionTest, MoveLineStartPointThenPickAtNewPosition)
{
    Eg::SceneManager scene;
    UndoRedoManager undo(&scene);
    SceneEditService edit(&scene, &undo);

    auto line = std::make_unique<Eg::AprLine>();
    line->setPointVector({ Ut::Vec2d(0.0, 0.0), Ut::Vec2d(10.0, 0.0) });
    const Eg::EntityId id = line->id;
    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    ASSERT_TRUE(epsrContains(scene.queryByPoint(Ut::Vec2d(0.0, 0.0), 0.5), id));

    EntityPropertyEditSession2D session(&edit, { id });
    ASSERT_TRUE(session.editPointAt(
        epsrPointItem(QStringLiteral("General"), QStringLiteral("Start Point")), 0, QPointF(100.0, 100.0)));

    // 索引必须随几何一起更新：新位置可选、旧位置不再误选。
    EXPECT_TRUE(epsrContains(scene.queryByPoint(Ut::Vec2d(100.0, 100.0), 0.5), id));
    EXPECT_FALSE(epsrContains(scene.queryByPoint(Ut::Vec2d(0.0, 0.0), 0.5), id));

    // 撤销同样要恢复索引，否则撤销后旧位置又选不中。
    undo.undo();
    EXPECT_TRUE(epsrContains(scene.queryByPoint(Ut::Vec2d(0.0, 0.0), 0.5), id));
    EXPECT_FALSE(epsrContains(scene.queryByPoint(Ut::Vec2d(100.0, 100.0), 0.5), id));
}

TEST(EntityPropertySelectionRegressionTest, MoveCircleCenterThenPickAtNewCircumference)
{
    Eg::SceneManager scene;
    UndoRedoManager undo(&scene);
    SceneEditService edit(&scene, &undo);

    auto circle = std::make_unique<Eg::AprCircle>();
    circle->basePoint = Ut::Vec2d(0.0, 0.0);
    circle->dRadius = 5.0;
    const Eg::EntityId id = circle->id;
    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(circle));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    ASSERT_TRUE(epsrContains(scene.queryByPoint(Ut::Vec2d(5.0, 0.0), 0.5), id));

    EntityPropertyEditSession2D session(&edit, { id });
    ASSERT_TRUE(session.editPointAt(
        epsrPointItem(QStringLiteral("General"), QStringLiteral("Center")), 0, QPointF(100.0, 100.0)));

    EXPECT_TRUE(epsrContains(scene.queryByPoint(Ut::Vec2d(105.0, 100.0), 0.5), id));
    EXPECT_FALSE(epsrContains(scene.queryByPoint(Ut::Vec2d(5.0, 0.0), 0.5), id));
}
