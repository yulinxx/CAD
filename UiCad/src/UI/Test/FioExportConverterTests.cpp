// FioExportConverterTests —— 导出转换：Engine 图元 → 中立 IR
//
// 与 FioEntityConverterTests（导入）对称。这里同时覆盖 Engine2D 的 2D 工厂
// 与 Engine3D 的编排层（图层表、包围盒、Mesh）。

#include <gtest/gtest.h>

#include "Engine/AprEntity/AprEntity.h"
#include "Engine/Layer/AprLayer.h"

#include "Engine2D/AprEntity/AprLine.h"
#include "Engine2D/AprEntity/AprPath.h"
#include "Engine2D/AprEntity/AprPolygon.h"
#include "Engine2D/Export/Fio2DExportConverter.h"

#include "Engine3D/AprEntity/AprMeshEntity.h"
#include "Engine3D/Export/FioExportConverter.h"

#include <cstring>
#include <vector>

// ---- Engine2D 工厂 ----

TEST(Fio2DExportConverterTest, LineMapsToIrLine)
{
    Eg::AprLine line({ Ut::Vec2d(1, 2), Ut::Vec2d(5, 6) });
    Fio::EntityInfo info{};
    Fio::BinaryBlob blob{};
    ASSERT_TRUE(Eg::convertFio2DExportEntity(line, &info, &blob));
    EXPECT_EQ(info.type, Fio::EntityType::Line);
    EXPECT_DOUBLE_EQ(info.line.x1, 1.0);
    EXPECT_DOUBLE_EQ(info.line.y1, 2.0);
    EXPECT_DOUBLE_EQ(info.line.x2, 5.0);
    EXPECT_DOUBLE_EQ(info.line.y2, 6.0);
}

TEST(Fio2DExportConverterTest, ClosedPolygonVerticesGoToBlob)
{
    Eg::AprPolygon poly;
    poly.setVertices({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 0), Ut::Vec2d(10, 10) });
    Fio::EntityInfo info{};
    Fio::BinaryBlob blob{};
    ASSERT_TRUE(Eg::convertFio2DExportEntity(poly, &info, &blob));
    EXPECT_EQ(info.type, Fio::EntityType::Polygon);
    EXPECT_EQ(info.vertexCount, 3u);
    ASSERT_EQ(info.extensionDataSize, 6u * sizeof(double));
    const double* pts = reinterpret_cast<const double*>(blob.data + info.extensionDataOffset);
    EXPECT_DOUBLE_EQ(pts[0], 0.0);
    EXPECT_DOUBLE_EQ(pts[2], 10.0);
    EXPECT_DOUBLE_EQ(pts[5], 10.0);
}

TEST(Fio2DExportConverterTest, PathFlattensToPolyline)
{
    Eg::AprPath path;
    path.basePoint = Ut::Vec2d(0, 0);
    Eg::AprPathSeg seg;
    seg.kind = Eg::AprPathSegKind::Line;
    seg.end = Ut::Vec2d(10, 0);
    path.addSegment(seg);

    Fio::EntityInfo info{};
    Fio::BinaryBlob blob{};
    ASSERT_TRUE(Eg::convertFio2DExportEntity(path, &info, &blob));
    EXPECT_EQ(info.type, Fio::EntityType::Polyline);
    EXPECT_GE(info.vertexCount, 2u);
}

TEST(Fio2DExportConverterTest, InvalidEntityFailsWithFalse)
{
    // 空 Path 没有任何可离散的几何 → 转换失败，而不是产出空壳图元。
    Eg::AprPath path;
    Fio::EntityInfo info{};
    Fio::BinaryBlob blob{};
    EXPECT_FALSE(Eg::convertFio2DExportEntity(path, &info, &blob));
}

// ---- Engine3D 编排层 ----

class FioExportConverterTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        Eg::FioExportConverter::set2DExportFactory(&Eg::convertFio2DExportEntity);
    }
};

TEST_F(FioExportConverterTest, LayerTableIsDeduplicatedByPointer)
{
    Eg::AprLayer layer(1, "CUT");
    Eg::AprLine a({ Ut::Vec2d(0, 0), Ut::Vec2d(1, 0) });
    Eg::AprLine b({ Ut::Vec2d(0, 1), Ut::Vec2d(1, 1) });
    a.setLayer(&layer);
    b.setLayer(&layer);

    const Eg::AprEntity* raw[] = { &a, &b };
    Eg::FioExportBuffers buffers;
    ASSERT_TRUE(Eg::FioExportConverter::convertAll(raw, 2, buffers));
    ASSERT_EQ(buffers.layers.size(), 1u);
    EXPECT_STREQ(buffers.layers[0].name, "CUT");
    EXPECT_EQ(buffers.entities[0].layerSourceId, 1u);
    EXPECT_EQ(buffers.entities[1].layerSourceId, 1u);
}

TEST_F(FioExportConverterTest, EntityWithoutLayerGetsSourceIdZero)
{
    Eg::AprLine line({ Ut::Vec2d(0, 0), Ut::Vec2d(1, 0) });
    const Eg::AprEntity* raw[] = { &line };
    Eg::FioExportBuffers buffers;
    ASSERT_TRUE(Eg::FioExportConverter::convertAll(raw, 1, buffers));
    EXPECT_TRUE(buffers.layers.empty());
    EXPECT_EQ(buffers.entities[0].layerSourceId, 0u);
}

TEST_F(FioExportConverterTest, BBoxCoversAllEntities)
{
    Eg::AprLine line({ Ut::Vec2d(-2, -3), Ut::Vec2d(4, 5) });
    const Eg::AprEntity* raw[] = { &line };
    Eg::FioExportBuffers buffers;
    ASSERT_TRUE(Eg::FioExportConverter::convertAll(raw, 1, buffers));
    ASSERT_TRUE(buffers.hasBBox);
    EXPECT_DOUBLE_EQ(buffers.minX, -2.0);
    EXPECT_DOUBLE_EQ(buffers.minY, -3.0);
    EXPECT_DOUBLE_EQ(buffers.maxX, 4.0);
    EXPECT_DOUBLE_EQ(buffers.maxY, 5.0);
    EXPECT_TRUE(buffers.view().hasBBox);
}

TEST_F(FioExportConverterTest, MeshMapsToMesh3D)
{
    Eg::AprMeshEntity mesh;
    mesh.vertices = { Ut::Vec3f(0, 0, 0), Ut::Vec3f(1, 0, 0), Ut::Vec3f(0, 1, 0) };
    mesh.normals = { Ut::Vec3f(0, 0, 1), Ut::Vec3f(0, 0, 1), Ut::Vec3f(0, 0, 1) };

    const Eg::AprEntity* raw[] = { &mesh };
    Eg::FioExportBuffers buffers;
    ASSERT_TRUE(Eg::FioExportConverter::convertAll(raw, 1, buffers));
    ASSERT_EQ(buffers.entities.size(), 1u);
    EXPECT_EQ(buffers.entities[0].type, Fio::EntityType::Mesh3D);
    EXPECT_EQ(buffers.entities[0].meshVertCount, 3u);
}

TEST_F(FioExportConverterTest, NullEntityIsSkipped)
{
    const Eg::AprEntity* raw[] = { nullptr };
    Eg::FioExportBuffers buffers;
    EXPECT_TRUE(Eg::FioExportConverter::convertAll(raw, 1, buffers));
    EXPECT_TRUE(buffers.entities.empty());
}
