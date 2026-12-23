#pragma once

// 4g 批 4：填充（线/色块/同心环/螺旋）迁移到新算法服务。
// 命令层（主线程）收参 + 克隆快照；compute 在工作线程对克隆做填充计算；
// applier 在主线程按原语义写场景（图层、填充属性、单条撤销记录）。

#include <QString>
#include <QWidget>

#include <functional>
#include <vector>

#include "UiShell/Contract/AlgorithmTypes.h"
#include "UiCad/Algorithms.h"

#include "Engine/AprEntity/AprEntity.h"
#include "Engine/Scene/RenderSnapshot.h"
#include "Engine2D/Algorithm/Fill/FillParameters.h"
#include "Engine2D/Algorithm/FillColor/FillRegionDataDefine.h"
#include "Engine2D/Geometry/Geo2DOffset.h"
#include "Engine2D/Geometry/NarrowStripCenterline.h"

namespace Eg
{
class SceneManager;
}

namespace CadUi
{
class IAlgorithmHost;
class Services;
}

namespace CadUi
{
inline constexpr char kFillAlgorithmId[] = "2d.fill";
inline constexpr char kFillColorAlgorithmId[] = "2d.fill_color";

// 主线程快照 + 已定参数。
class FillInputPayload final : public AA::AlgorithmPayload
{
public:
    Eg::SceneSnapshot snapshot;
    std::vector<Eg::EntityId> sourceIds;
    FillTaskParams params;
};

// 计算结果（工作线程产出，apply 段消费）。
class FillOutputPayload final : public AA::AlgorithmPayload
{
public:
    FillTaskParams params;
    std::vector<Eg::EntityId> sourceIds;
    std::vector<std::vector<Ut::Vec2d>> hatchLines;
    Eg::FillRegionList regions;
    std::vector<Eg::Geo2DRingLayer> contourLayers;
    std::vector<std::vector<Ut::Vec2d>> contourCenterlines;
    std::vector<std::vector<Ut::Vec2d>> contourAnnulusCenterlines;
    Eg::NarrowStripFallbackStats fallbackStats;
    double contourLength = 0.0;
    std::vector<std::vector<Ut::Vec2d>> spiralPaths;
    double spiralLength = 0.0;
    int spiralJumps = 0;
    bool computeOk = true;
    int openPathsSkipped = 0;
};

// 纯计算：按 params.style 分派到四个填充内核（只读快照克隆）。
AA::AlgorithmResult computeFill(const AA::AlgorithmRequest& request,
    const CadUi::AlgorithmComputeContext& context);

// 命令层入口：校验选择 → 收参 → 快照 → 经进度宿主提交。返回是否已受理（取消算已处理）。
// forceColorStyle=true 时锁定色块填充（FillColor2D 入口语义）。
bool runFillOperation(CadUi::IAlgorithmHost& host, Eg::SceneManager* scene, QWidget* parent,
    const QString& documentId, bool forceColorStyle,
    std::function<void(const AA::AlgorithmResult&)> onFinished = {});

void attachFillAlgorithm(CadUi::Services& services);
} // namespace CadUi
