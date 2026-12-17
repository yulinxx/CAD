# FileIO 去 Engine 化（第 1 期）：导出侧 IR + 原生格式可裁剪

- 日期：2026-12-14
- 状态：第 1 期已完成（2026-12-14）；第 2 期不做（2026-12-15 决定）
- 范围：`FileIO/`、`Engine/2D`、`Engine/3D`、`Engine/Common`（仅契约头）、`Main/Src/Export`、`Main/Src/Composition`、相关 CMake 与测试

## 1. 意图与原因

`FileIO` 的导入侧已收敛到中立 IR（`FioParseResult`），但导出侧仍直接消费 `Eg::AprEntity`，原生格式（`.apr` / `.apr3d`）的文档模型也直接持有 Engine 图元：

- 导出：`Src/Writers/*.cpp` include Engine2D 具体图元头，`switch(eType)` + `static_cast` 读子类字段；`FileIOManager::exportFile` 的公开签名出现 `Eg::AprEntity`。
- 原生：`AprDocument` / `AprDocument3D` / `AprEntitySerializer` 直接依赖 Engine2D / Engine3D；没有裁剪开关。
- 构建：`FileIO` 私有链接 `EngineCommon`、`Engine2D`、`Engine3D`，无法作为独立库复制到其它工程。

目标：FileIO 可以被复制到另一个工程，**不链接任何 Engine 模块也能编译**。

## 2. 目标 / 非目标 / 反目标

### 目标（第 1 期）

- **G1**：`FILEIO_NATIVE=OFF` 的构建链接行里没有 `EngineCommon` / `Engine2D` / `Engine3D` / protobuf。
- **G2**：DXF / SVG / PLT / IGES 四个 writer 只消费中立 `FioExportDocument`。
- **G3**：`FileIOManager` 的导出入口不再出现 `Eg::AprEntity`。
- **G4**：默认构建（`FILEIO_NATIVE=ON`）行为不变，现有测试全绿。

### 非目标（第 1 期）

- 原生格式物理迁移（第 2 期）。
- 默认构建移除 Engine 链接（第 2 期）。
- `AprDocument` / `AprDocument3D` 公共 API 改为 IR。
- 删除 `IFileParser.h` 的 `VecAprEntityPtr`。

### 反目标

- 复制一份 `FioTypes.h` 各自维护。
- 在冻结 POD 契约里引入 `std::` 容器、虚函数或跨边界异常。
- 改变 `.apr` / `.apr3d` 的二进制布局。
- FileIO 新增 Qt 依赖。

## 3. 约束

- `Engine/FioContract/FioTypes.h` 的 POD 只加不改不删不改顺序；改动同步更新 `FioTypesTest` 的 size 断言。
- 导入 IR 借用（FileIO 内部 `thread_local`）；导出 IR 由调用方持有、FileIO 借用。
- 工厂返回对象必须交回工厂释放。
- 独立构建复用 `CMake/StandaloneInit.cmake`；测试范围由 `apr_only_own_tests()` 裁剪。
- 实际验证平台：Windows + MSVC；本机 macOS 需保证 CMake 与 `otool -L` 检查可用。
- UTF-8 无 BOM、列宽 120、Allman、注释中文、日志英文。

## 4. 方案选择

### 4.1 导出契约

| 方案 | 做法 | 取舍 |
|---|---|---|
| **A（选定）** | 复用 `EntityInfo` / `IrLayerInfo` / `IrGroupInfo` + blob，新增薄壳 `FioExportDocument` | 一份契约、双向对称；导入契约需少量增补 |
| B | 新建 `FioExportTypes.h`，导出专用字段 | 导入契约不动，但多一套几何 POD 与 blob 布局 |
| C | 删除 `Writers/`，导出迁到 Engine 或取消 | 最彻底，但复用方拿不到导出 |

`FioEntityConverter` 已证明导入映射覆盖所有图元类型，导出复用同一组数值字段与 blob 布局。

### 4.2 契约头归属

保持 `Engine/Common/Include/Engine/FioContract/`，新增 header-only `FioContract` INTERFACE target。它只提供 include 路径，不产生 DLL 依赖；Engine 模块仍通过 EngineCommon 拿契约头。把契约移进 FileIO 会让 Engine 独立构建反向依赖 FileIO 的 include 路径。

### 4.3 native 处理

第 1 期加 `FILEIO_NATIVE` 开关（默认 ON），第 2 期物理迁出后删除开关。直接物理迁出会把最大风险（产品主格式）压进第 1 期。

## 5. 设计

### 5.1 契约层

`FioContract`：

```cmake
if(NOT TARGET FioContract)
    add_library(FioContract INTERFACE)
    target_include_directories(FioContract INTERFACE "${APR_ENGINE_COMMON_DIR}/Include")
endif()
```

`Fio::FioExportDocument`（`Engine/FioContract/FioExportTypes.h`）：entities / layers / groups / extensionBlob / hasBBox + bbox。所有权注释写明「调用方持有，FileIO 借用」。第 1 期不预先增补 `EntityInfo` 字段。

### 5.2 Engine 侧导出转换器

- **Engine3D** `Engine/3D/Include|Src/Export/FioExportConverter.h/.cpp`：
  - `FioExportBuffers`：`std::vector<EntityInfo> entities`、`std::vector<IrLayerInfo> layers`、`std::vector<IrGroupInfo> groups`、`std::vector<uint8_t> blob`、bbox；`view()` 生成借用视图。
  - `FioExportConverter::convertAll(const AprEntity* const*, size_t, FioExportBuffers&) -> bool`。
  - `Mesh3D` 在 3D 内构造；其它类型经函数指针交给 2D。
  - 图层按 `AprLayer*` 去重，`sourceId` 1-based；颜色、可见性、锁定从图层读。
  - 颜色策略：`entity.overrideColor()` 有值 → `Explicit` + ARGB；否则 `ByLayer` + 0。
  - bbox 累加 `entity->getBbox()`（文本 bbox 依赖字体度量，必须在 Engine 侧算）。
  - 群组第 1 期输出空表（Main 还没把 `AprGroup` 带到导出层）。
- **Engine2D** `Engine/2D/Include|Src/Export/Fio2DExportConverter.h/.cpp`：
  - `bool convertFio2DExportEntity(const AprEntity&, Fio::EntityInfo*, Fio::BinaryBlob*)`。
  - blob 指向 Engine2D `thread_local`，Engine3D 立即深拷贝。
  - 类型映射：Line/Arc/Circle/Ellipse/Point/Text/Polygon/Polyline/Bezier/Bezier2/Nurbs/Spline/SmartLine/Image/BarCode/QRCode；`PATH` / `FILL_REGION` 用 `Geo2DPath::toPolyline` 拍平；其它返回 false。
  - SmartLine 用 `kSmartSegStride = 9`；Polygon 顶点 double 平铺，bulge 单独一段。
- 注册点在 `Main/Src/Composition/ImportExportServiceSetup.cpp`，与 `set2DEntityFactory` 并列；Engine3D 不链接 Engine2D。

### 5.3 FileIO 写出侧

- 新接口 `Fio::IFileExportWriter`：

  ```cpp
  virtual bool writeDocument(const char* filePath,
                             const FioExportDocument& document,
                             char* errorBuffer, size_t errorBufferSize) = 0;
  ```

- DXF / SVG / PLT / IGES writer 实现它，删除 Engine include 与 `static_cast`。
- `NativeWriter` 暂留 `ILegacyWriter`，由 Main 的 `NativeExportWriter` 直接调用。
- `FileIOManager::exportDocument(...)` 取代两个 `exportFile(const Eg::AprEntity* const*, ...)` 重载；头文件删除 `Eg::AprEntity` 前向声明。
- Main `ExportWriterBase`：先 `FioExportConverter::convertAll`，再 `exportDocument`。
- 共享内部工具 `IrBlobReader`（`Src/Internal/`）：范围校验 + `memcpy` 读取，不假设对齐。

### 5.4 `FILEIO_NATIVE`

`option(FILEIO_NATIVE ... ON)`；OFF 时排除的源文件（构建时按 include 图校正）：

```
Src/AprDocument.cpp  Src/AprDocument3D.cpp  Src/AprSerializer.cpp
Src/AprEntitySerializer.cpp  Src/AprCryptoProvider.cpp  Src/ISyCryptoProvider.cpp
Src/DocumentRecovery.cpp  Src/Internal/DurableIO.cpp
Src/Parsers/NativeParser.cpp  Src/Writers/NativeWriter.cpp
```

- protobuf 的 `find_package` / `protobuf_generate` / `INTERFACE_APR_PROTO_GEN_DIR` 仅 ON。
- `EngineCommon` / `Engine2D` / `Engine3D` 的 include 与链接仅 ON。
- 代码闸门：`FileWriterFactory` 的 Native 注册、`FormatRegistry` 的 `.apr`/`.apr3d` 注册。
- 独立构建入口 OFF 时不 `apr_add_sibling` Engine 模块。
- 测试：OFF 时排除 native 测试文件；`DxfEngineRoundTripTests.cpp`（依赖 Engine2D 的轮廓测试）也排除。
- 已知限制：include 目录按目录导出，native 公共头文件在 OFF 时仍留在源码树，只是不编译、不链接。OFF 只面向独立库消费者；集成 CAD 构建必须 ON。

## 6. 实施顺序

1. 契约 target + `FioExportTypes.h`
2. Engine2D 导出转换器
3. Engine3D 导出转换器 + 工厂注册
4. `IrBlobReader` + `IFileExportWriter` + DXF writer
5. SVG writer
6. PLT writer
7. IGES writer
8. `FileIOManager::exportDocument` + Main 接线 + 删旧 API
9. `FILEIO_NATIVE` 开关与测试拆分
10. 双构建验收 + README

## 7. 回滚点

- 第 1–3 步纯新增，可直接 revert。
- 第 4–7 步新旧接口并存，可切回旧 writer。
- 第 8 步是切换点：revert `ExportWriterBase` 并恢复旧 `exportFile`。
- 第 9 步只加开关，默认 ON 与第 8 步等价。

## 8. 验收

- 默认构建：`ctest` 全绿；4 种外部格式的固定样本导出与改造前对比（允许浮点末位差异）；`grep Engine2D|Engine3D Src/Writers/{Dxf,Plt,Svg,Ug}` 为空；`FileIOManager.h` 无 `AprEntity`。
- 复用构建：`-DFILEIO_NATIVE=OFF` 配置、编译、测试通过；`otool -L` / `ldd` / `dumpbin /dependents` 无 Engine 与 protobuf。
- 契约：size 断言同步；所有权注释齐全。

## 9. 风险

- **导出漂移**：PATH 拍平、圆弧离散、颜色/图层取值路径改变。用固定样本对比；PATH 继续 `Geo2DPath::toPolyline` + 默认 `GeometryContext`。
- **blob 生命周期**：2D 工厂返回 Engine2D `thread_local`，Engine3D 必须立即拷贝。
- **图层语义**：去重规则必须与旧 writer 一致，否则 DXF 图层表变化。
- **双配置漂移**：第 2 期删开关前，新增 native 源文件必须同步进排除列表（显式文件名，不再套 glob）。
- **CMake 导出面**：`apr_export_imported_target` 可能把 interface target 或 protobuf 带进生成配置，需实际检查 `FileIOConfig.cmake`。

## 10. 留给 builder 的决定

- `FioContract` 是否从 `Engine/Common/Include` 移到中立目录（当前选择「先不移」）。
- DXF 文本是否需要 `text.fontFamily`（等回归样本暴露差异）。
- native 测试文件的具体拆分粒度。
- 图层去重表是否跨导出缓存（当前每次重建）。
- `FioExportDocument::groups` 是否保留（当前保留但第 1 期输出空表）。

## 11. 实施结果（2026-12-14）

第 1 期（方案 A + 1b）已全部落地，提交分布在 `FileIO`、`Engine` 两个子模块与父仓库。

**交付**

- `FioContract` interface target + `Engine/FioContract/FioExportTypes.h`（`FioExportDocument`）。
- Engine2D `convertFio2DExportEntity`、Engine3D `FioExportConverter` / `FioExportBuffers`；
  组合根注册 2D 导出工厂。
- DXF / SVG / PLT / IGES 四个 writer 改为 `IFileExportWriter` + `FioExportDocument`，
  不再 include Engine2D/Engine3D。
- `FileIOManager::exportDocument` 取代旧 `exportFile(AprEntity**)`；
  `ExportWriterBase` 先转换再导出。
- `FILEIO_NATIVE` 开关（默认 ON）；OFF 时不编译 native 源、不链接 Engine/protobuf。
- README 与 `Docs/01-当前架构/序列化架构定义.md` 已同步。

**验证**

- `FILEIO_NATIVE=ON`：FileIO 270 条 ctest 全绿；MainTests 的 Export/Fio 过滤集 144 条全绿。
- `FILEIO_NATIVE=OFF`：FileIO 194 条 ctest 全绿；`otool -L libFileIO.dylib` 无 Engine / protobuf。
- 四个 writer 源码中 `Engine2D|Engine3D|EngineCommon` 为 0；`FileIOManager.h` 中 `AprEntity` 为 0。

**与设计文字的偏差（builder 决定）**

- `FILEIO_NATIVE=OFF` 只裁剪编译与链接：`Include/FileIO` 按目录导出，native 公共头仍留在源码树。
- FileIO 核心解析器一直使用 `Ut::Vec` / `Ut::Color`，此前靠 Engine2D 传递 include；
  OFF 构建后显式依赖 `Utility`（非 Engine 模块）。
- 共享的 `IrBlobReader` / `IrGeometrySampling` / `IrNurbsEval` 放在 `Src/Internal`，
  避免四个 writer 各写一份 blob 读取与曲线采样。
- 图层名超过 255 字节在 Engine 导出转换阶段直接失败，而不是截断后交给 writer。

**未做（第 2 期，已决定不做）**

- native 文档模型物理迁出 FileIO。
- 删除 `FILEIO_NATIVE` 开关、默认构建去掉 Engine 链接。
- 清理 `IFileParser.h` 的 `VecAprEntityPtr` 与 `ILegacyTypes.h` 债务。
