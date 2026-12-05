/**
 * @file EntityPolygonPropertyTests.cpp
 * @brief (c) 隐藏不可调字段：Sides/Circumradius 仅参数化正多边形显示
 *
 * 物化多边形（含 PolygonTool 画出的正多边形）改 nSides/dCircumRadius 不改变几何，
 * 不应以“可编辑”字段暴露；参数化正多边形则显示可编辑 Sides/Circumradius。
 */
#include <gtest/gtest.h>

#include "Engine2D/AprEntity/AprPolygon.h"
#include "UI/Dlg/PropertyItem.h"
#include "UI2D/Dlg/Entity2DPropertyProvider.h"
#include "Ut/Vec.h"

#include <cmath>
#include <vector>

namespace
{
    std::vector<Ut::Vec2d> hexagon(double r)
    {
        std::vector<Ut::Vec2d> v;
        for (int i = 0; i < 6; ++i)
        {
            const double a = 2.0 * M_PI * i / 6.0;
            v.emplace_back(r * std::cos(a), r * std::sin(a));
        }
        return v;
    }

    bool hasProperty(
        const QList<PropertyItem>& items, const QString& category, const QString& name, bool* editable = nullptr)
    {
        for (const PropertyItem& it : items)
        {
            if (it.category == category && it.name == name)
            {
                if (editable)
                {
                    *editable = it.editable;
                }
                return true;
            }
        }
        return false;
    }
}  // namespace

TEST(EntityPolygonPropertyTest, MaterializedRegularPolygonHidesSidesAndCircumradius)
{
    Eg::AprPolygon poly;
    poly.setVertices(hexagon(10.0));  // 物化正多边形：nSides=0,dCircum=0,m_vVertices!=0
    poly.bClosed = true;

    Entity2DPropertyProvider provider(&poly);
    const QList<PropertyItem> props = provider.collectProperties();

    // 物化：不再显示会“设置没效果”的可编辑字段
    EXPECT_FALSE(hasProperty(props, QStringLiteral("Geometry"), QStringLiteral("Sides")));
    EXPECT_FALSE(hasProperty(props, QStringLiteral("Geometry"), QStringLiteral("Circumradius")));
    // 仍保留只读 Vertex Count + 可编辑 Vertices
    bool vertexCountEditable = true;
    EXPECT_TRUE(hasProperty(props, QStringLiteral("Geometry"), QStringLiteral("Vertex Count"), &vertexCountEditable));
    EXPECT_FALSE(vertexCountEditable);
    EXPECT_TRUE(hasProperty(props, QStringLiteral("Geometry"), QStringLiteral("Vertices")));
    // 形状不受影响
    EXPECT_EQ(poly.vertices().size(), 6u);
}

TEST(EntityPolygonPropertyTest, ParametricRegularPolygonShowsSidesAndCircumradius)
{
    Eg::AprPolygon poly;
    poly.basePoint = Ut::Vec2d(0.0, 0.0);
    poly.nSides = 6;
    poly.dCircumRadius = 10.0;
    poly.bClosed = true;
    ASSERT_TRUE(poly.isParametric());
    ASSERT_TRUE(poly.vertices().empty() || poly.vertices().size() == 6u);  // 不依赖显式顶点

    Entity2DPropertyProvider provider(&poly);
    const QList<PropertyItem> props = provider.collectProperties();

    bool sidesEditable = false;
    bool circumEditable = false;
    EXPECT_TRUE(hasProperty(props, QStringLiteral("Geometry"), QStringLiteral("Sides"), &sidesEditable));
    EXPECT_TRUE(sidesEditable);
    EXPECT_TRUE(hasProperty(props, QStringLiteral("Geometry"), QStringLiteral("Circumradius"), &circumEditable));
    EXPECT_TRUE(circumEditable);
    // Vertex Count 只读；Vertices 仍可编辑
    EXPECT_TRUE(hasProperty(props, QStringLiteral("Geometry"), QStringLiteral("Vertex Count")));
    EXPECT_TRUE(hasProperty(props, QStringLiteral("Geometry"), QStringLiteral("Vertices")));
}
