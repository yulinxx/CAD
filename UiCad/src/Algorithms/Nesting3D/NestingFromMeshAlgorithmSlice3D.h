#pragma once

// 4g 批 6：网格套料（3D）迁移到新算法服务（逐文档 3D 宿主）。
// 命令层（主线程）收参 + 网格适配为零件；compute 在工作线程求解；
// 完成回调在主线程经 MeshNestingResultApplier3D 落库（内部压撤销记录）。
// April 的 MainWindow3D 入口是 UI 自有总线，另行迁移。

#include <functional>
#include <memory>
#include <vector>

#include "UiShell/Contract/AlgorithmTypes.h"
#include "UiCad/Algorithms.h"

#include "UI/Algorithm/NestingEngine.h"

class QWidget;
class OperationBus3D;

#if BUILD_UI3D
struct OperationContext3D;
struct OperationRequest3D;
struct OperationResult3D;
#endif

namespace Eg
{
class SceneManager3D;
}

namespace CadUi
{
class IAlgorithmHost;
class Services;
}

namespace CadUi
{
inline constexpr char kNestingFromMeshAlgorithmId[] = "3d.nesting_from_mesh";

class NestingFromMeshInputPayload final : public AA::AlgorithmPayload
{
public:
    Eg::NestingParameters params;
    std::vector<Eg::NestingPartInput> parts;
    std::vector<qint64> meshIds;
};

class NestingFromMeshOutputPayload final : public AA::AlgorithmPayload
{
public:
    std::vector<Eg::NestingPartInput> parts;
    std::vector<qint64> meshIds;
    Eg::NestingJobResult result;
};

AA::AlgorithmResult computeNestingFromMesh(const AA::AlgorithmRequest& request,
    const CadUi::AlgorithmComputeContext& context);

// 在 3D 操作总线上注册 Algo_NestingFromMesh（由逐文档操作绑定调用）。
void registerNestingFromMeshOperation(OperationBus3D& bus, CadUi::IAlgorithmHost& host,
    QWidget* parentWidget, const QString& documentId);

void attachNestingFromMeshAlgorithm(CadUi::Services& services);

// 3D 操作上下文版提交入口（逐文档操作与 MainWindow3D 钩子共用）。
// 返回 true 表示已处理（result 已填写）。
#if BUILD_UI3D
bool submitNestingFromMesh(OperationContext3D& ctx, CadUi::IAlgorithmHost& host,
    QWidget* parentWidget, const QString& documentId, OperationResult3D& result);
#endif
} // namespace CadUi
