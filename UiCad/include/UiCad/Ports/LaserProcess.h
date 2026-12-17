#pragma once

#include <QString>

namespace Eg
{
class SceneManager;
} // namespace Eg

class LayerManager;

namespace CadUi
{
// 一次激光加工作业的值参数：客户只填这些字段，UiCad 内部把它们映射到
// Hardware 的 ToolpathJobSpec（工艺默认值、机器坐标系等由适配层补齐）。
struct LaserJobSpec
{
    QString jobId;
    double powerPercent = 0.0;
    double speedMmPerSec = 0.0;
    int passes = 1;
    double focusOffsetMm = 0.0;
};

// 加工作业控制端口：Runtime 装配后由 UiCad 提供实现，客户只经 Services 取用。
// 与硬件无关的抽象：客户不需要包含 ProcessingJobService/DeviceHost 头。
class ILaserJobService
{
public:
    virtual ~ILaserJobService() = default;

    // 组合根是否已提供加工作业服务；未 build() 时为 false。
    virtual bool isAvailable() const = 0;

    virtual bool startJob(const Eg::SceneManager& scene, const LayerManager* layers,
                          const LaserJobSpec& spec, QString& error) = 0;
    virtual bool pauseJob(QString& error) = 0;
    virtual bool resumeJob(QString& error) = 0;
    virtual bool abortJob(QString& error) = 0;
    virtual bool isRunning() const = 0;
    virtual bool isPaused() const = 0;

    // 安全优先的急停入口：关光、停机械并锁存控制器，不依赖作业是否仍在运行。
    virtual void requestEmergencyStop() = 0;
};

// 用 CAM 编译一次预览刀路（不产生设备运动，也不启动加工作业服务）。
// 成功返回 true 并清空 error；失败时 error 为可直接展示的原因。
// CAM 不可用的构建返回 false。
bool compileLaserPreview(const Eg::SceneManager& scene, const LayerManager* layers,
                         const LaserJobSpec& spec, QString& error);
} // namespace CadUi
