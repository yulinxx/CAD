# FileIO 去 Engine 化（第 1 期）实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 让 FileIO 的外部格式导出只消费中立 IR，并新增 `FILEIO_NATIVE` 开关，使复用方可以构建一个不链接任何 Engine 模块的 FileIO。

**Architecture:** 复用导入侧的 POD 契约（`EntityInfo` / `IrLayerInfo` / `IrGroupInfo` + extensionBlob），新增薄壳 `FioExportDocument`；Engine2D/Engine3D 各出一个导出转换器（函数指针注入，保持 3D 不依赖 2D）；FileIO 的 DXF/SVG/PLT/IGES writer 改为 IR 消费；原生格式（`.apr`/`.apr3d`）由 `FILEIO_NATIVE` 开关裁剪，第 2 期再物理迁出。

**Tech Stack:** C++17、CMake 4.3、GTest、libdxfrw、NanoSVG、protobuf-lite（仅 native）。

**Spec:** `Docs/superpowers/specs/2026-12-14-fileio-engine-free-export-ir-design.md`

## 完成记录（2026-12-14）

10 个任务全部完成；第 2 期（native 迁出、删开关）已由项目方于 2026-12-15 决定不做。

- ON 构建：FileIO 270 条 ctest 全绿；MainTests Export/Fio 过滤集 144 条全绿。
- OFF 构建：FileIO 194 条 ctest 全绿；`otool -L` 无 Engine / protobuf 依赖。
- 实际代码与计划文字的差异见设计文档 §11「与设计文字的偏差」。
- 计划中的复选框保留原样，作为当时的任务分解记录，不代表逐步执行轨迹。

## Global Constraints

- 跨 DLL 契约 `Engine/FioContract/FioTypes.h` 只加不改不删不改顺序；改动同步更新 `FioTypesTest` 的 size 断言。
- FileIO 不引入 Qt；不新增第三方依赖。
- `FILEIO_NATIVE=ON` 是默认值；`OFF` 时 `libFileIO` 不得链接 `EngineCommon` / `Engine2D` / `Engine3D` / protobuf。
- 导入 IR 是借用（FileIO 内部 `thread_local`）；导出 IR 是调用方持有、FileIO 借用。两种所有权都要在头文件注释里写明。
- 工厂返回的对象必须交回工厂释放，不跨模块 `delete`。
- 编码 UTF-8 无 BOM；列宽 120；Allman 大括号；注释中文、日志英文。
- 每个任务结束时默认构建必须可编译，现有测试不退化。

## Review Focus

- 空图元列表导出：旧 writer 返回失败 `"No entities to export"`；新 IR 路径必须保持同样行为，不能解引用空指针。
- 图元没有图层（`layer() == nullptr`）：图层表为空或回退 `"0"`、颜色回退黑色，不能崩溃。
- 超长图层名（UTF-8 超过 255 字节）：DXF 必须继续拒绝并给出可读错误，不能静默写坏。
- 隐藏图层与图元覆盖色：DXF LAYER 表 70 组码、颜色 420/62 组码必须保持往返。
- 畸形 blob（`offset + size` 越界、段数与声明不符）：writer 必须拒绝并报错，不能越界读。

---

### Task 1: 契约层（`FioContract` target + `FioExportDocument`）

**Files:**
- Create: `Engine/Common/Include/Engine/FioContract/FioExportTypes.h`
- Modify: `FileIO/FileIO/CMakeLists.txt`（在 `find_package` 之前定义 `FioContract`；`PUBLIC_LINK_LIBRARIES` 增加它）
- Test: `FileIO/FileIO/Test/FioTypesTests.cpp`

**Interfaces:**
- Produces: `Fio::FioExportDocument`（Task 4–8 的 writer 与 Task 8 的 `FileIOManager` 使用）。

- [ ] **Step 1: 写失败测试**

在 `FioTypesTests.cpp` 加：

```cpp
TEST(FioTypesTest, ExportDocumentIsPOD)
{
    EXPECT_TRUE(std::is_trivially_copyable_v<Fio::FioExportDocument>);
    EXPECT_TRUE(std::is_standard_layout_v<Fio::FioExportDocument>);
    const Fio::FioExportDocument doc{};
    EXPECT_EQ(doc.entityCount, 0u);
    EXPECT_EQ(doc.extensionBlob.data, nullptr);
    EXPECT_FALSE(doc.hasBBox);
}
```

- [ ] **Step 2: 运行确认失败**

Run: `cmake --build FileIO/build && ctest --test-dir FileIO/build -R FioTypesTest --output-on-failure`
Expected: 编译失败，`Fio::FioExportDocument` 未定义。

- [ ] **Step 3: 新建 `Engine/FioContract/FioExportTypes.h`**

内容：`#pragma once`、`#include "Engine/FioContract/FioTypes.h"`，定义：

```cpp
namespace Fio
{
    /// 导出输入（纯 POD，借用）。
    /// 所有权：所有指针由调用方（Engine 导出转换器）持有，必须活到写出函数返回；
    /// FileIO 不释放、不跨调用保存。
    struct FioExportDocument
    {
        const EntityInfo* entities = nullptr;
        uint32_t entityCount = 0;
        const IrLayerInfo* layers = nullptr;
        uint32_t layerCount = 0;
        const IrGroupInfo* groups = nullptr;
        uint32_t groupCount = 0;
        BinaryBlob extensionBlob{};

        bool hasBBox = false;
        double bboxMinX = 0.0;
        double bboxMinY = 0.0;
        double bboxMaxX = 0.0;
        double bboxMaxY = 0.0;
    };
}  // namespace Fio
```

- [ ] **Step 4: 在 `FileIO/FileIO/CMakeLists.txt` 定义 interface target**

放在 `find_package(...)` 之前：

```cmake
if(NOT TARGET FioContract)
    add_library(FioContract INTERFACE)
    target_include_directories(FioContract INTERFACE "${APR_ENGINE_COMMON_DIR}/Include")
endif()
```

`PUBLIC_LINK_LIBRARIES` 改为 `Log FioContract`。不产生任何 DLL 依赖。

- [ ] **Step 5: 重新配置并运行**

Run: `cmake -S FileIO -B FileIO/build && cmake --build FileIO/build && ctest --test-dir FileIO/build -R FioTypesTest --output-on-failure`
Expected: PASS。

- [ ] **Step 6: 提交**

```bash
git add Engine/Common/Include/Engine/FioContract/FioExportTypes.h FileIO/FileIO/CMakeLists.txt FileIO/FileIO/Test/FioTypesTests.cpp
git commit -m "feat(fileio): add FioExportDocument POD contract and FioContract interface target"
```

---

### Task 2: Engine2D 导出转换器

**Files:**
- Create: `Engine/2D/Include/Engine2D/Export/Fio2DExportConverter.h`
- Create: `Engine/2D/Src/Export/Fio2DExportConverter.cpp`
- Test: `Main/Src/UI/Test/FioExportConverterTests.cpp`（新建；Main 测试目录自动收录）

**Interfaces:**
- Consumes: `Fio::EntityInfo`、`Fio::BinaryBlob`（Task 1）。
- Produces: `Eg::convertFio2DExportEntity(const Eg::AprEntity&, Fio::EntityInfo*, Fio::BinaryBlob*) -> bool`；Task 3 的 `Entity2DExportFactory` 必须与此签名完全一致。

- [ ] **Step 1: 写失败测试**

`FioExportConverterTests.cpp` 先只测 2D：

```cpp
TEST(Fio2DExportConverterTest, LineMapsToIrLine)
{
    Eg::AprLine line({ Ut::Vec2d(1, 2), Ut::Vec2d(5, 6) });
    Fio::EntityInfo info{};
    Fio::BinaryBlob blob{};
    ASSERT_TRUE(Eg::convertFio2DExportEntity(line, &info, &blob));
    EXPECT_EQ(info.type, Fio::EntityType::Line);
    EXPECT_DOUBLE_EQ(info.line.x1, 1.0);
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
    EXPECT_DOUBLE_EQ(pts[2], 10.0);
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

TEST(Fio2DExportConverterTest, UnsupportedEntityFailsWithFalse)
{
    Eg::AprEntity base;
    base.eType = Eg::EType::GROUP;
    Fio::EntityInfo info{};
    Fio::BinaryBlob blob{};
    EXPECT_FALSE(Eg::convertFio2DExportEntity(base, &info, &blob));
}
```

文件头需要 include `Engine2D/Export/Fio2DExportConverter.h` 与对应图元头，并 `#include <gtest/gtest.h>`。

- [ ] **Step 2: 运行确认失败**

Run: `cmake --build build && ctest --test-dir build -R Fio2DExportConverter --output-on-failure`
（集成构建目录按本机实际配置；若尚未配置集成构建，先用 `FileIO/build` 的独立构建跑 FileIO 测试，Main 测试随集成构建。）
Expected: 编译失败，头文件不存在。

- [ ] **Step 3: 实现头文件**

```cpp
namespace Eg
{
    /// 把单个 Engine2D 图元映射为中立 IR。
    /// @param outBlob 指向 Engine2D 内部 thread_local 缓冲，仅在下一次调用前有效；
    ///                调用方必须立即深拷贝。
    ENGINE2D_API bool convertFio2DExportEntity(const Eg::AprEntity& entity,
                                               Fio::EntityInfo* outInfo,
                                               Fio::BinaryBlob* outBlob);
}
```

- [ ] **Step 4: 实现 `Fio2DExportConverter.cpp`**

- `thread_local std::vector<uint8_t> t_blob;`，每次调用 `clear()`。
- 先填 `*outInfo = Fio::EntityInfo{}`，`outInfo->type` 按下表，`sourceId` 由上层（Task 3）分配，这里保持 0。
- 映射表（读数值字段，不跨 DLL 传子类）：
  - `LINE`：取 `pointRef()`；1 点 → `Point`；2 点及以上 → `Line`，只取首尾两点。
  - `ARC` / `CIRCLE` / `ELLIPSE`：`basePoint`、`dRadius`、`dRadiusX/Y`、`dRotation`、`dStartAngle`、`dEndAngle`。
  - `POLYGON`：`vertices()` 写入 blob（double 平铺），`vertexCount` = 点数；`bClosed` → `Polygon`，否则 `Polyline`；`bulges()` 非空时写 `bulgeDataOffset/Size`（每点 8 字节）。
  - `BEZIER` / `BEZIER2`：`basePoint`、`ptCtrl0/1`、`ptEnd`（二次用 `ptCtrl`）。
  - `NURBS` / `SPLINE`：`nDegree`、控制点写入 blob，随后节点、权重；填 `nurbsCtrlPtCount` / `nurbsKnotCount`。
  - `SMARTLINE`：遍历 `segment(i)`，每段按 `kSmartSegStride = 9` 个 double 写入：`[kind][p0.x,p0.y][p1.x,p1.y][p2.x,p2.y][p3.x,p3.y]`；kind 用 `Fio::SmartSegKind`。
  - `TEXT`：`basePoint`、`textStr()` 截断到 255 字节并保证 NUL、`dHeight`、`dRotation`。
  - `IMAGE`、`BAR_CODE`、`QR_CODE`：按 `FioTypes.h` 对应字段与 blob 布局填写。
  - `PATH` / `FILL_REGION`：`Eg::Geo2DPath::toPolyline(&entity, Eg::GeometryContext{})` → `Polyline`，`bClosed` 时置 `Polygon`。
  - 其它：记 warning，返回 `false`。
- 公共字段：`name` 从 `entity.name()`；`visible = entity.visible()`；`locked = entity.locked()`；`lineWidth` 暂无来源则保持默认 `1.0`。
- 颜色：`entity.overrideColor()` 有值 → `colorPolicy = Explicit`、`color = ARGB(override)`；否则 `colorPolicy = ByLayer`、`color = 0`。
- 结束时 `*outBlob = { t_blob.data(), t_blob.size() }`。

- [ ] **Step 5: 运行测试**

Run: `ctest --test-dir build -R Fio2DExportConverter --output-on-failure`
Expected: PASS。

- [ ] **Step 6: 提交**

```bash
git add Engine/2D/Include/Engine2D/Export/Fio2DExportConverter.h Engine/2D/Src/Export/Fio2DExportConverter.cpp Main/Src/UI/Test/FioExportConverterTests.cpp
git commit -m "feat(engine2d): add IR export converter for 2D entities"
```

---

### Task 3: Engine3D 导出转换器（buffers / 图层 / bbox / Mesh）

**Files:**
- Create: `Engine/3D/Include/Engine3D/Export/FioExportConverter.h`
- Create: `Engine/3D/Src/Export/FioExportConverter.cpp`
- Modify: `Main/Src/UI/Test/FioExportConverterTests.cpp`
- Modify: `Main/Src/Composition/ImportExportServiceSetup.cpp`（注册 2D 导出工厂）

**Interfaces:**
- Consumes: `Eg::convertFio2DExportEntity`（Task 2）。
- Produces: `Eg::FioExportBuffers`、`Eg::FioExportConverter::set2DExportFactory`、`Eg::FioExportConverter::convertAll`；Task 8 使用。

- [ ] **Step 1: 追加失败测试**

在 `FioExportConverterTests.cpp` 加一个 fixture，`SetUp()` 里 `Eg::FioExportConverter::set2DExportFactory(&Eg::convertFio2DExportEntity);`：

```cpp
TEST(FioExportConverterTest, LayerTableIsDeduplicatedByPointer)
{
    Eg::AprLayer layer(1, "CUT");
    Eg::AprLine a({ Ut::Vec2d(0, 0), Ut::Vec2d(1, 0) });
    Eg::AprLine b({ Ut::Vec2d(0, 1), Ut::Vec2d(1, 1) });
    a.setLayer(&layer);
    b.setLayer(&layer);
    const Eg::AprEntity* raw[] = { &a, &b };
    Eg::FioExportBuffers buffers;
    ASSERT_TRUE(Eg::FioExportConverter::convertAll(raw, 2, buffers));
    EXPECT_EQ(buffers.layers.size(), 1u);
    EXPECT_STREQ(buffers.layers[0].name, "CUT");
    EXPECT_EQ(buffers.entities[0].layerSourceId, 1u);
    EXPECT_EQ(buffers.entities[1].layerSourceId, 1u);
}

TEST(FioExportConverterTest, EntityWithoutLayerGetsSourceIdZero)
{
    Eg::AprLine line({ Ut::Vec2d(0, 0), Ut::Vec2d(1, 0) });
    const Eg::AprEntity* raw[] = { &line };
    Eg::FioExportBuffers buffers;
    ASSERT_TRUE(Eg::FioExportConverter::convertAll(raw, 1, buffers));
    EXPECT_TRUE(buffers.layers.empty());
    EXPECT_EQ(buffers.entities[0].layerSourceId, 0u);
}

TEST(FioExportConverterTest, BBoxCoversAllEntities)
{
    Eg::AprLine line({ Ut::Vec2d(-2, -3), Ut::Vec2d(4, 5) });
    const Eg::AprEntity* raw[] = { &line };
    Eg::FioExportBuffers buffers;
    ASSERT_TRUE(Eg::FioExportConverter::convertAll(raw, 1, buffers));
    ASSERT_TRUE(buffers.hasBBox);
    EXPECT_DOUBLE_EQ(buffers.minX, -2.0);
    EXPECT_DOUBLE_EQ(buffers.maxY, 5.0);
    EXPECT_TRUE(buffers.view().hasBBox);
}

TEST(FioExportConverterTest, MeshMapsToMesh3D)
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

TEST(FioExportConverterTest, NullEntityIsSkipped)
{
    const Eg::AprEntity* raw[] = { nullptr };
    Eg::FioExportBuffers buffers;
    EXPECT_TRUE(Eg::FioExportConverter::convertAll(raw, 1, buffers));
    EXPECT_TRUE(buffers.entities.empty());
}
```

- [ ] **Step 2: 运行确认失败**

Run: `ctest --test-dir build -R FioExportConverter --output-on-failure`
Expected: 编译失败，`FioExportBuffers` 未定义。

- [ ] **Step 3: 实现头文件**

```cpp
namespace Eg
{
    struct FioExportBuffers
    {
        std::vector<Fio::EntityInfo> entities;
        std::vector<Fio::IrLayerInfo> layers;
        std::vector<Fio::IrGroupInfo> groups;
        std::vector<uint8_t> blob;
        bool hasBBox = false;
        double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;

        Fio::FioExportDocument view() const;
    };

    class ENGINE3D_API FioExportConverter
    {
    public:
        using Entity2DExportFactory = bool (*)(const Eg::AprEntity& entity,
                                              Fio::EntityInfo* outInfo,
                                              Fio::BinaryBlob* outBlob);
        static void set2DExportFactory(Entity2DExportFactory factory);
        /// 空指针条目跳过；任一非空图元转换失败则整体失败。
        static bool convertAll(const Eg::AprEntity* const* entities, size_t count, FioExportBuffers& out);
    };
}
```

- [ ] **Step 4: 实现 `FioExportConverter.cpp`**

- 2D 工厂存匿名命名空间静态变量；未注册→error log 并返回 `false`。
- 每个条目：
  - `nullptr` → 跳过。
  - `Mesh3D`（`AprMeshEntity`）→ `EntityType::Mesh3D`，`meshVertCount = vertices.size()`，blob 为 `[vertices xyz float][normals xyz float]`，`meshTriCount = vertices.size() / 3`。
  - 其它 → 调 2D 工厂；返回的 blob 立即 `out.blob.insert(out.blob.end(), blob.data, blob.data + blob.size)`，并把 `extensionDataOffset` 改写为插入前的位置。
- `sourceId` 按 `i + 1` 顺序分配。
- 图层：`std::unordered_map<const Eg::AprLayer*, uint32_t>` 按指针去重；`sourceId` 1-based；`name` 用 `strncpy` 截断；`color` 从 `layer->getColor()` 转 ARGB；`visible/locked` 从图层读。
- bbox：`entity->getBbox()` 累加。
- `view()`：返回指向 buffers 的 `FioExportDocument`，`extensionBlob = { blob.data(), blob.size() }`。

- [ ] **Step 5: 注册工厂**

`ImportExportServiceSetup.cpp` 在 `set2DEntityFactory` 之后：

```cpp
Eg::FioExportConverter::set2DExportFactory(&Eg::convertFio2DExportEntity);
```

- [ ] **Step 6: 运行测试**

Run: `ctest --test-dir build -R FioExportConverter --output-on-failure`
Expected: PASS。

- [ ] **Step 7: 提交**

```bash
git add Engine/3D/Include/Engine3D/Export/FioExportConverter.h Engine/3D/Src/Export/FioExportConverter.cpp Main/Src/UI/Test/FioExportConverterTests.cpp Main/Src/Composition/ImportExportServiceSetup.cpp
git commit -m "feat(engine3d): add IR export converter with layer table and bbox"
```

---

### Task 4: 共享 blob 读取器 + DXF writer IR 化

**Files:**
- Create: `FileIO/FileIO/Src/Internal/IrBlobReader.h`
- Create: `FileIO/FileIO/Include/FileIO/IFileExportWriter.h`
- Create: `FileIO/FileIO/Src/IFileExportWriter.cpp`
- Modify: `FileIO/FileIO/Include/FileIO/Writers/DxfFileWriter.h`
- Modify: `FileIO/FileIO/Src/Writers/DxfFileWriter.cpp`
- Modify: `FileIO/FileIO/Test/DxfEncodingRoundTripTests.cpp`
- Modify: `FileIO/FileIO/Test/DxfEntityTests.cpp`（`BulgeRoundTripsThroughDxfWriter` 改为 IR 输入）
- Create: `FileIO/FileIO/Test/DxfEngineRoundTripTests.cpp`（把依赖 Engine2D 的轮廓测试搬过去）
- Test: `FileIO/FileIO/Test/IrBlobReaderTests.cpp`（新建）

**Interfaces:**
- Consumes: `Fio::FioExportDocument`（Task 1）。
- Produces: `Fio::IFileExportWriter`（Task 5–7 的 writer 共用）、`Fio::IrBlobReader`（Task 5–7 共用）。

- [ ] **Step 1: 写失败的 blob 读取器测试**

`IrBlobReaderTests.cpp`：

```cpp
TEST(IrBlobReaderTest, RejectsOutOfRange)
{
    const double data[] = { 1.0, 2.0 };
    Fio::BinaryBlob blob{ reinterpret_cast<uint8_t*>(const_cast<double*>(data)), sizeof(data) };
    Fio::IrBlobReader exact(blob, 8, 8);      // 8 + 8 == 16，刚好合法
    Fio::IrBlobReader outOfRange(blob, 8, 9); // 8 + 9 > 16
    EXPECT_TRUE(exact.valid());
    EXPECT_FALSE(outOfRange.valid());
}

TEST(IrBlobReaderTest, ReadsUnalignedDoubleWithoutUB)
{
    uint8_t raw[17] = {};
    const double value = 42.5;
    std::memcpy(raw + 1, &value, sizeof(value));
    Fio::BinaryBlob blob{ raw, sizeof(raw) };
    Fio::IrBlobReader reader(blob, 1, 8);
    ASSERT_TRUE(reader.valid());
    double out = 0.0;
    ASSERT_TRUE(reader.readDouble(0, out));
    EXPECT_DOUBLE_EQ(out, 42.5);
}
```

- [ ] **Step 2: 运行确认失败**

Run: `cmake --build FileIO/build && ctest --test-dir FileIO/build -R IrBlobReader --output-on-failure`
Expected: 编译失败，`IrBlobReader` 未定义。

- [ ] **Step 3: 实现 `IrBlobReader`**

`Src/Internal/IrBlobReader.h`（header-only，FileIO 内部）：

```cpp
namespace Fio
{
    class IrBlobReader
    {
    public:
        IrBlobReader(const BinaryBlob& blob, uint32_t offset, uint32_t size);
        bool valid() const;
        size_t doubleCount() const;
        bool readDouble(size_t index, double& out) const;
        bool readFloat(size_t byteOffset, size_t floatCount, float* out) const;
    private:
        const uint8_t* m_data = nullptr;
        size_t m_size = 0;
    };
}
```

`valid()` 用 `size_t` 相加判断 `offset + size <= blob.size`；读取一律 `std::memcpy`（不假设对齐）。

- [ ] **Step 4: 定义 `IFileExportWriter`**

```cpp
namespace Fio
{
    class FILEIO_API IFileExportWriter
    {
    public:
        virtual ~IFileExportWriter();
        virtual bool writeDocument(const char* filePath,
                                   const FioExportDocument& document,
                                   char* errorBuffer,
                                   size_t errorBufferSize) = 0;
    };
}
```

析构在 `Src/IFileExportWriter.cpp` 定义。

- [ ] **Step 5: 写 DXF 失败测试（IR 输入）**

在 `DxfTestUtils.h` 加辅助：

```cpp
inline Fio::FioExportDocument makeExportDoc(const std::vector<Fio::EntityInfo>& entities,
                                            const std::vector<Fio::IrLayerInfo>& layers,
                                            const std::vector<uint8_t>& blob)
{
    Fio::FioExportDocument doc;
    doc.entities = entities.data();
    doc.entityCount = static_cast<uint32_t>(entities.size());
    doc.layers = layers.data();
    doc.layerCount = static_cast<uint32_t>(layers.size());
    doc.extensionBlob = { const_cast<uint8_t*>(blob.data()), blob.size() };
    return doc;
}
```

把 `ChineseLayerNamesRoundTripExactly`、`ChineseTextContentRoundTrips`、`HiddenLayerVisibilityRoundTrips`、`LayerNameByteLimitIsEnforcedBeforeWriting` 改为构造 IR：

- 图层：`IrLayerInfo{ sourceId=1, name="切割层", color=0xFFFF0000, visible=true }`。
- 线：`EntityInfo{ sourceId=1, type=Line, layerSourceId=1, line={0,0,10,0} }`。
- 文本：`type=Text`、`text = { x, y, "中文文字", h, a }`。
- 隐藏图层：`visible=false`。
- 超长图层名：`name` 填 255 字节（通过）与 256 字节（失败，错误信息含 "Layer name too long"）。

写法：`Fio::DxfFileWriter writer; char err[512]; ASSERT_TRUE(writer.writeDocument(path.c_str(), doc, err, sizeof(err))) << err;`
随后仍用 `Fio::DxfParser` 读回断言。

另加一条：

```cpp
TEST(DxfEncodingRoundTripTest, EmptyDocumentIsRejected)
{
    Fio::DxfFileWriter writer;
    Fio::FioExportDocument doc{};
    char err[512] = {};
    EXPECT_FALSE(writer.writeDocument("empty.dxf", doc, err, sizeof(err)));
    EXPECT_NE(std::string(err).find("No entities"), std::string::npos);
}
```

把 `OpenPathStaysOpenAfterRoundTripAndProducesNoOutOfBoundRings` 原样移到 `DxfEngineRoundTripTests.cpp`（仍用 Engine2D 轮廓填充，`FILEIO_NATIVE=OFF` 时整个文件不参与测试构建）。

`DxfEntityTests.BulgeRoundTripsThroughDxfWriter` 改为 IR 输入（不再构造 `AprPolygon`）：`EntityType::Polygon`、`vertexCount=2`、blob = 两个顶点 double + bulge 段（`bulgeDataOffset` 指向第二个 8 字节，`bulgeDataSize=2*8`，值 `{1.0, 0.0}`）；其余断言（组码 42/90/70、读回 bulge）保持不变。

- [ ] **Step 6: 运行确认失败**

Run: `cmake --build FileIO/build && ctest --test-dir FileIO/build -R 'DxfEncodingRoundTrip|DxfEntityTest.BulgeRoundTripsThroughDxfWriter' --output-on-failure`
Expected: 编译失败，`writeDocument` 不存在 / `writer.write` 已删除。

- [ ] **Step 7: 改造 `DxfFileWriter`**

- 头文件：`class FILEIO_API DxfFileWriter : public IFileWriter, public IFileExportWriter`，删除 `ILegacyTypes.h`。
- 实现：
  - 空图元 → `"No entities to export"`。
  - 建立 `sourceId → IrLayerInfo*` 索引；`layerSourceId` 找不到且非 0 → 错误。
  - 图层名长度校验改为读 `IrLayerInfo::name`（255 字节上限、UTF-8 截断规则保持）。
  - LAYER 表：遍历 `document.layers`，颜色用 `IrLayerInfo::color`，可见性写 70 组码。
  - 实体分派：`switch (info.type)`，数值字段直接读 `info.line/arc/circle/...`；多边形/折线/扁线读 `IrBlobReader`。
  - 颜色：`colorPolicy == Explicit && color != 0` 时写 420/62 覆盖色；否则随层。
  - 文本：读 `info.text.text`，编码逻辑沿用现有 `isAsciiText` 分支。
  - 兜底：未知类型/非法 blob → 记 warning 并跳过该图元；全部被跳过仍算失败（与空文档一致）。
- 删除所有 `Engine2D/*`、`Engine/Layer/*` include 与 `static_cast`。

- [ ] **Step 8: 运行测试**

Run: `cmake --build FileIO/build && ctest --test-dir FileIO/build -R 'DxfEncodingRoundTrip|IrBlobReader' --output-on-failure`
Expected: PASS。

- [ ] **Step 9: 提交**

```bash
git add FileIO/FileIO/Src/Internal/IrBlobReader.h FileIO/FileIO/Include/FileIO/IFileExportWriter.h FileIO/FileIO/Src/IFileExportWriter.cpp FileIO/FileIO/Include/FileIO/Writers/DxfFileWriter.h FileIO/FileIO/Src/Writers/DxfFileWriter.cpp FileIO/FileIO/Test/DxfEncodingRoundTripTests.cpp FileIO/FileIO/Test/DxfEngineRoundTripTests.cpp FileIO/FileIO/Test/IrBlobReaderTests.cpp FileIO/FileIO/Test/DxfTestUtils.h
git commit -m "refactor(fileio): make DXF writer consume neutral IR"
```

---

### Task 5: SVG writer IR 化

**Files:**
- Modify: `FileIO/FileIO/Include/FileIO/Writers/SvgWriter.h`
- Modify: `FileIO/FileIO/Src/Writers/SvgWriter.cpp`
- Create: `FileIO/FileIO/Test/SvgWriterTests.cpp`

**Interfaces:**
- Consumes: `IFileExportWriter`、`IrBlobReader`（Task 4）。
- Produces: `SvgWriter::writeDocument`。

- [ ] **Step 1: 写失败测试**

```cpp
TEST(SvgWriterTest, WritesPolylineAndCircleFromIr)
{
    std::vector<Fio::EntityInfo> entities(2);
    entities[0].type = Fio::EntityType::Line;
    entities[0].line = { 0, 0, 10, 0 };
    entities[1].type = Fio::EntityType::Circle;
    entities[1].circle = { 5, 5, 2 };
    std::vector<Fio::IrLayerInfo> layers(1);
    std::vector<uint8_t> blob;
    const Fio::FioExportDocument doc = makeExportDoc(entities, layers, blob);

    Fio::SvgWriter writer;
    char err[512] = {};
    const std::string path = tempPath("svg_writer_ir.svg");
    ASSERT_TRUE(writer.writeDocument(path.c_str(), doc, err, sizeof(err))) << err;
    const std::string text = readAll(path);
    EXPECT_NE(text.find("<polyline"), std::string::npos);
    EXPECT_NE(text.find("<circle"), std::string::npos);
}
```

- [ ] **Step 2: 运行确认失败**

Run: `cmake --build FileIO/build && ctest --test-dir FileIO/build -R SvgWriterTest --output-on-failure`
Expected: 编译失败。

- [ ] **Step 3: 改造实现**

- 头文件改继承 `IFileWriter, IFileExportWriter`，删除 `ILegacyTypes.h`。
- bbox：`document.hasBBox` 时直接用；否则遍历数值几何退化为默认 100×100（与旧行为一致）。
- `switch (info.type)` 读取数值；`SMARTLINE` 用 `IrBlobReader` 逐段读。
- 颜色：`Explicit` 用 `info.color` 转 `#RRGGBB`；`ByLayer` 用图层色；都没有 → `#000000`。
- 坐标翻转（`offsetY - pt.y()`）与线宽保持现状。
- 删除 Engine2D / AprLayer include。

- [ ] **Step 4: 运行测试**

Run: `ctest --test-dir FileIO/build -R SvgWriterTest --output-on-failure`
Expected: PASS。

- [ ] **Step 5: 提交**

```bash
git add FileIO/FileIO/Include/FileIO/Writers/SvgWriter.h FileIO/FileIO/Src/Writers/SvgWriter.cpp FileIO/FileIO/Test/SvgWriterTests.cpp
git commit -m "refactor(fileio): make SVG writer consume neutral IR"
```

---

### Task 6: PLT writer IR 化

**Files:**
- Modify: `FileIO/FileIO/Include/FileIO/Writers/PltWriter.h`
- Modify: `FileIO/FileIO/Src/Writers/PltWriter.cpp`
- Create: `FileIO/FileIO/Test/PltWriterTests.cpp`

**Interfaces:**
- Consumes: `IFileExportWriter`、`IrBlobReader`（Task 4）。
- Produces: `PltWriter::writeDocument`。

- [ ] **Step 1: 写失败测试**

```cpp
TEST(PltWriterTest, LineBecomesPenDownMove)
{
    std::vector<Fio::EntityInfo> entities(1);
    entities[0].type = Fio::EntityType::Line;
    entities[0].line = { 0, 0, 10, 5 };
    std::vector<Fio::IrLayerInfo> layers;
    std::vector<uint8_t> blob;
    const Fio::FioExportDocument doc = makeExportDoc(entities, layers, blob);

    Fio::PltWriter writer;
    char err[512] = {};
    const std::string path = tempPath("plt_writer_ir.plt");
    ASSERT_TRUE(writer.writeDocument(path.c_str(), doc, err, sizeof(err))) << err;
    const std::string text = readAll(path);
    EXPECT_NE(text.find("PU"), std::string::npos);
    EXPECT_NE(text.find("PD"), std::string::npos);
    EXPECT_NE(text.find("PA"), std::string::npos);
}
```

- [ ] **Step 2: 运行确认失败**

Run: `cmake --build FileIO/build && ctest --test-dir FileIO/build -R PltWriterTest --output-on-failure`
Expected: 编译失败。

- [ ] **Step 3: 改造实现**

- 头文件：`IFileWriter, IFileExportWriter`；删除 `ILegacyTypes.h`。
- 逐类型映射沿用旧 `switch`，数据源改成 `EntityInfo` + `IrBlobReader`。
- 圆/圆弧离散段数保持 20；多边形顶点从 blob 读。
- 删除 Engine2D include。

- [ ] **Step 4: 运行测试**

Run: `ctest --test-dir FileIO/build -R PltWriterTest --output-on-failure`
Expected: PASS。

- [ ] **Step 5: 提交**

```bash
git add FileIO/FileIO/Include/FileIO/Writers/PltWriter.h FileIO/FileIO/Src/Writers/PltWriter.cpp FileIO/FileIO/Test/PltWriterTests.cpp
git commit -m "refactor(fileio): make PLT writer consume neutral IR"
```

---

### Task 7: IGES（UG）writer IR 化

**Files:**
- Modify: `FileIO/FileIO/Include/FileIO/Writers/UgWriter.h`
- Modify: `FileIO/FileIO/Src/Writers/UgWriter.cpp`
- Create: `FileIO/FileIO/Test/UgWriterTests.cpp`

**Interfaces:**
- Consumes: `IFileExportWriter`、`IrBlobReader`（Task 4）。
- Produces: `UgWriter::writeDocument`。

- [ ] **Step 1: 写失败测试**

```cpp
TEST(UgWriterTest, LineAndCircleProduceIgesSections)
{
    std::vector<Fio::EntityInfo> entities(2);
    entities[0].type = Fio::EntityType::Line;
    entities[0].line = { 0, 0, 10, 0 };
    entities[1].type = Fio::EntityType::Circle;
    entities[1].circle = { 0, 0, 3 };
    std::vector<Fio::IrLayerInfo> layers;
    std::vector<uint8_t> blob;
    const Fio::FioExportDocument doc = makeExportDoc(entities, layers, blob);

    Fio::UgWriter writer;
    char err[512] = {};
    const std::string path = tempPath("ug_writer_ir.igs");
    ASSERT_TRUE(writer.writeDocument(path.c_str(), doc, err, sizeof(err))) << err;
    const std::string text = readAll(path);
    EXPECT_EQ(text.back(), '\n');
    EXPECT_NE(text.find(",S      1"), std::string::npos);
    EXPECT_NE(text.find(",G      1"), std::string::npos);
    EXPECT_NE(text.find(",D      1"), std::string::npos);
}
```

- [ ] **Step 2: 运行确认失败**

Run: `cmake --build FileIO/build && ctest --test-dir FileIO/build -R UgWriterTest --output-on-failure`
Expected: 编译失败。

- [ ] **Step 3: 改造实现**

- 头文件：`IFileWriter, IFileExportWriter`；删除 `ILegacyTypes.h`。
- 旧的图元分派改成 `EntityInfo`；SPLINE/BEZIER 离散段数保持现状（20）。
- 多边形/扁线顶点从 blob 读。
- 删除 Engine2D include。

- [ ] **Step 4: 运行测试**

Run: `ctest --test-dir FileIO/build -R UgWriterTest --output-on-failure`
Expected: PASS。

- [ ] **Step 5: 提交**

```bash
git add FileIO/FileIO/Include/FileIO/Writers/UgWriter.h FileIO/FileIO/Src/Writers/UgWriter.cpp FileIO/FileIO/Test/UgWriterTests.cpp
git commit -m "refactor(fileio): make IGES writer consume neutral IR"
```

---

### Task 8: `FileIOManager::exportDocument` + Main 接线 + 删除旧导出 API

**Files:**
- Modify: `FileIO/FileIO/Include/FileIO/FileIOManager.h`
- Modify: `FileIO/FileIO/Src/FileIOManager.cpp`
- Modify: `FileIO/Example/main.cpp`
- Modify: `Main/Src/Export/Writers/ExportWriterBase.cpp`

**Interfaces:**
- Consumes: `Fio::FioExportDocument`（Task 1）、`Eg::FioExportConverter`（Task 3）、`IFileExportWriter`（Task 4）。
- Produces: `FileIOManager::exportDocument(const char*, FileFormat, const FioExportDocument&, char*, size_t) -> bool`。

- [ ] **Step 1: 写失败测试**

在 `FileIORegressionTests.cpp` 加（不依赖 native 类型）：

```cpp
TEST(FileIORegressionTest, ExportDocument_UnsupportedFormatFails)
{
    Fio::FileIOManager manager;
    Fio::FioExportDocument doc{};
    char err[256] = {};
    EXPECT_FALSE(manager.exportDocument("x.dxf", Fio::FileFormat::PDF, doc, err, sizeof(err)));
    EXPECT_NE(std::string(err).find("No writer"), std::string::npos);
}

TEST(FileIORegressionTest, ExportDocument_EmptyDocumentFails)
{
    Fio::FileIOManager manager;
    Fio::FioExportDocument doc{};
    char err[256] = {};
    EXPECT_FALSE(manager.exportDocument("x.dxf", Fio::FileFormat::DXF, doc, err, sizeof(err)));
    EXPECT_NE(std::string(err).find("No entities"), std::string::npos);
}
```

- [ ] **Step 2: 运行确认失败**

Run: `cmake --build FileIO/build && ctest --test-dir FileIO/build -R ExportDocument --output-on-failure`
Expected: 编译失败，`exportDocument` 不存在。

- [ ] **Step 3: 实现 `FileIOManager::exportDocument`**

- 校验路径非空。
- `FileWriterFactory::hasWriter/createWriter`；`dynamic_cast<IFileExportWriter*>`，失败写 `"Writer does not support IR export interface"`。
- 调 `writeDocument(filePath, document, errorBuffer, errorBufferSize)`，触发 `m_exportCallback`。
- `destroyWriter` 在所有分支调用。
- 删除两个 `exportFile(const Eg::AprEntity* const*, ...)` 重载、头文件里的 `namespace Eg { struct AprEntity; }`，以及实现里不再需要的 `#include "Engine/AprEntity/AprEntity.h"` 与 `<memory>`（若确无其它使用）。

- [ ] **Step 4: 改 `ExportWriterBase`**

先 `#include "Engine3D/Export/FioExportConverter.h"`，然后：

```cpp
Eg::FioExportBuffers buffers;
std::vector<const Eg::AprEntity*> raw;
raw.reserve(entities.size());
for (const auto& entity : entities) { raw.push_back(entity.get()); }
if (!Eg::FioExportConverter::convertAll(raw.data(), raw.size(), buffers))
{
    return ExportResult::fail(QStringLiteral("%1 export failed: IR conversion error").arg(m_formatName));
}
const Fio::FioExportDocument doc = buffers.view();
const bool ok = fileIO.exportDocument(context.targetPath.toUtf8().constData(), fmt, doc, errBuf, sizeof(errBuf));
```

- [ ] **Step 5: 改 `Example/main.cpp`**

空文档示例改为 `manager.exportDocument("AprFileIOExample_out.dxf", Fio::FileFormat::DXF, Fio::FioExportDocument{}, exportError, sizeof(exportError))`，并注释说明空文档会失败（保持原示例语义：演示 API）。

- [ ] **Step 6: 全量构建与测试**

Run: `cmake --build FileIO/build && ctest --test-dir FileIO/build --output-on-failure`
Run: `cmake --build build && ctest --test-dir build -R 'Export|FioExport' --output-on-failure`
Expected: 全绿。

- [ ] **Step 7: 提交**

```bash
git add FileIO/FileIO/Include/FileIO/FileIOManager.h FileIO/FileIO/Src/FileIOManager.cpp FileIO/Example/main.cpp Main/Src/Export/Writers/ExportWriterBase.cpp FileIO/FileIO/Test/FileIORegressionTests.cpp
git commit -m "refactor(fileio): replace legacy entity export API with IR exportDocument"
```

---

### Task 9: `FILEIO_NATIVE` 开关

**Files:**
- Modify: `FileIO/FileIO/CMakeLists.txt`
- Modify: `FileIO/CMakeLists.txt`（独立构建入口）
- Modify: `FileIO/FileIO/Src/FileWriterFactory.cpp`
- Modify: `FileIO/FileIO/Src/FormatRegistry.cpp`
- Modify: `FileIO/FileIO/Test/CMakeLists.txt`

**Interfaces:**
- Produces: CMake 选项 `FILEIO_NATIVE`（默认 `ON`），编译定义 `FILEIO_NATIVE=$<BOOL:...>`。

**Note（builder 的决定）：** `Include/FileIO` 是按目录整体导出的，所以 `FILEIO_NATIVE=OFF` 只是不编译 native 源码、不链接 Engine/protobuf，native 的公共头文件仍留在源码树里（文档已说明它们是 optional）。`OFF` 只面向独立复用的库消费者；集成 CAD 构建（Main/UI 使用 native）必须保持 `ON`。

- [ ] **Step 1: 在 `FileIO/FileIO/CMakeLists.txt` 加选项与条件**

```cmake
option(FILEIO_NATIVE "Build native .apr/.apr3d support (requires Engine + protobuf)" ON)
```

- 源文件 glob 之后：

```cmake
if(NOT FILEIO_NATIVE)
    list(FILTER LIB_SOURCES EXCLUDE REGEX "/Src/(AprDocument|AprDocument3D|AprSerializer|AprEntitySerializer|AprCryptoProvider|ISyCryptoProvider|DocumentRecovery)\\.cpp$")
    list(FILTER LIB_SOURCES EXCLUDE REGEX "/Src/Internal/DurableIO\\.cpp$")
    list(FILTER LIB_SOURCES EXCLUDE REGEX "/Src/(Parsers/NativeParser|Writers/NativeWriter)\\.cpp$")
endif()
```

- `protobuf` 的 `find_package`、`protobuf_generate`、`INTERFACE_APR_PROTO_GEN_DIR` 全部放进 `if(FILEIO_NATIVE)`。
- `PRIVATE_LINK_LIBRARIES`：`FILEIO_NATIVE` 时加 `EngineCommon Engine2D Engine3D protobuf::libprotobuf-lite`；否则只有核心第三方库。
- `PRIVATE_INCLUDE_DIRS` 中的 Engine2D / Engine3D 路径放进 `if(FILEIO_NATIVE)`。
- `PUBLIC_INCLUDE_DIRS` 中的 `APR_ENGINE_COMMON_DIR` 两项只在 `FILEIO_NATIVE` 时保留；OFF 时契约头由 `FioContract` 提供。
- 始终 `target_compile_definitions(FileIO PRIVATE FILEIO_NATIVE=$<BOOL:${FILEIO_NATIVE}>)`。

- [ ] **Step 2: 代码闸门**

`FileWriterFactory.cpp`：

```cpp
#if FILEIO_NATIVE
#include "FileIO/Writers/NativeWriter.h"
#endif
...
#if FILEIO_NATIVE
    registerWriter(FileFormat::Native, ...);
    registerWriter(FileFormat::Native3D, ...);
#endif
```

同时删除该文件里未使用的 `#include "Engine/AprEntity/AprEntity.h"`。

`FormatRegistry.cpp` 的 `.apr` / `.apr3d` 注册同样包进 `#if FILEIO_NATIVE`。

- [ ] **Step 3: 独立构建入口**

`FileIO/CMakeLists.txt`，在兄弟模块之前：

```cmake
if(NOT DEFINED FILEIO_NATIVE)
    option(FILEIO_NATIVE "Build native .apr/.apr3d support (requires Engine + protobuf)" ON)
endif()
...
if(FILEIO_NATIVE)
    apr_add_sibling(EngineCommon "${APR_ENGINE_COMMON_DIR}")
    apr_add_sibling(Engine2D "${APR_ENGINE_2D_DIR}")
    apr_add_sibling(Engine3D "${APR_ENGINE_3D_DIR}")
endif()
```

内层 `FileIO/FileIO/CMakeLists.txt` 同样用 `option(...)`（已定义时是无操作），保证集成构建与独立构建读同一个缓存变量。

- [ ] **Step 4: 测试 CMake 条件**

`FileIO/FileIO/Test/CMakeLists.txt`：

```cmake
if(FILEIO_NATIVE)
    target_link_libraries(FileIOTests PRIVATE Engine2D Engine3D)
    target_include_directories(FileIOTests PRIVATE "${APR_ENGINE_2D_DIR}/Include" "${APR_ENGINE_3D_DIR}/Include")
    target_sources(FileIOTests PRIVATE "${FILEIO_PROTO_GEN_DIR}/AprDocument.pb.cc")
else()
    list(FILTER FILEIO_TEST_SOURCES EXCLUDE REGEX "(AprSerializerTests|DocumentRecoveryTests|DurableSaveTests|ProcessModelSnapshotTests|DxfEngineRoundTripTests)\\.cpp$")
endif()
target_compile_definitions(FileIOTests PRIVATE FILEIO_NATIVE=$<BOOL:${FILEIO_NATIVE}>)
```

注意 `FILEIO_TEST_SOURCES` 是 glob 结果，过滤必须发生在 `add_executable` 之前。

- [ ] **Step 4b: 拆分文件内的 native 用例**

`FileIORegressionTests.cpp` 与 `ParserCorrectnessTests.cpp` 里引用 `AprDocument` / `AprSerializer` / `NativeParser` / `ProcessModel` 的用例（`Serialization_*`、`AprDocument_*`、`SaveLoad*`、`LoadFrom*`、`SaveTo*`、`MultipleLayers*`、`CompleteMetadata*` 以及 ParserCorrectness 中的 native 段）原样移到新文件 `NativeDocumentRegressionTests.cpp`，并把该文件加入 Step 4 的 OFF 排除列表。

判定标准：`FILEIO_NATIVE=OFF` 下 `grep -rn 'AprDocument\\|AprSerializer\\|NativeParser\\|ProcessModel' FileIO/FileIO/Test` 只剩被排除的文件。

- [ ] **Step 5: 默认构建（ON）不退化**

Run: `cmake -S FileIO -B FileIO/build -DFILEIO_NATIVE=ON && cmake --build FileIO/build && ctest --test-dir FileIO/build --output-on-failure`
Expected: 全绿。

- [ ] **Step 6: 提交**

```bash
git add FileIO/FileIO/CMakeLists.txt FileIO/CMakeLists.txt FileIO/FileIO/Src/FileWriterFactory.cpp FileIO/FileIO/Src/FormatRegistry.cpp FileIO/FileIO/Test/CMakeLists.txt FileIO/FileIO/Test/NativeDocumentRegressionTests.cpp FileIO/FileIO/Test/FileIORegressionTests.cpp FileIO/FileIO/Test/ParserCorrectnessTests.cpp
git commit -m "build(fileio): add FILEIO_NATIVE option to trim native format support"
```

---

### Task 10: 无 Engine 构建验收 + README

**Files:**
- Modify: `FileIO/README.md`
- Test: 无新增用例；执行验收命令。

**Interfaces:**
- Consumes: Task 9 的 `FILEIO_NATIVE`。

- [ ] **Step 1: 配置并构建无 Engine 版本**

Run: `cmake -S FileIO -B FileIO/build-noengine -DFILEIO_NATIVE=OFF -DBUILD_FILEIO_EXAMPLE=ON`
Expected: configure 成功，日志中不出现 Engine2D / Engine3D sibling。

- [ ] **Step 2: 编译与测试**

Run: `cmake --build FileIO/build-noengine && ctest --test-dir FileIO/build-noengine --output-on-failure`
Expected: 全绿。

- [ ] **Step 3: 检查链接依赖**

Run: `otool -L $(find FileIO/build-noengine -name 'libFileIO*.dylib' | head -1) | grep -E 'Engine|protobuf'`
Expected: 无输出（退出码 1）。

- [ ] **Step 4: 检查源码耦合**

Run: `grep -rn 'Engine2D\\|Engine3D\\|EngineCommon' FileIO/FileIO/Src/Writers/{DxfFileWriter,PltWriter,SvgWriter,UgWriter}.cpp`
Expected: 无输出。

Run: `grep -n 'AprEntity' FileIO/FileIO/Include/FileIO/FileIOManager.h`
Expected: 无输出。

- [ ] **Step 5: 更新 README**

- §1 目录结构：新增 `IFileExportWriter.h`、`Fio2DExportConverter` / `FioExportConverter` 的说明。
- §2 架构图：导出侧改为 `AprEntity → FioExportConverter → FioExportDocument → IFileExportWriter`。
- §7 依赖表：加一行 `FILEIO_NATIVE`（OFF 时无 Engine / protobuf）。
- §8 构建：加 `cmake -S FileIO -B FileIO/build -DFILEIO_NATIVE=OFF`。
- §11 P2：把“导出侧改吃 IR”标记为第 1 期已完成；native 迁移保留为下一步。

- [ ] **Step 6: 提交**

```bash
git add FileIO/README.md
git commit -m "docs(fileio): document IR export path and FILEIO_NATIVE build"
```
