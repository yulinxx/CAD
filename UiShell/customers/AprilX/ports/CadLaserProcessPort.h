#pragma once

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include <functional>

#include <QString>

#include "ILaserProcessPort.h"

class ApplicationCompositionRoot;
class DeviceHost;
class ProcessingJobService;
class EmergencyStopController;
class LayerManager;
struct ToolpathJobSpec;

namespace Eg
{
    class SceneManager;
}

namespace AprX
{
    class DocumentSceneStore;

    // 加工服务的窄转发接口：桌面实现直接转发 ProcessingJobService，
    // 测试可注入记录来源场景的桩，不需要装配硬件。
    class ILaserJobTransport
    {
    public:
        virtual ~ILaserJobTransport() = default;
        virtual bool startJob(const Eg::SceneManager& scene, const LayerManager* layers,
                              const ToolpathJobSpec& spec, QString& error) = 0;
        virtual bool pauseJob(QString& error) = 0;
        virtual bool resumeJob(QString& error) = 0;
        virtual bool abortJob(QString& error) = 0;
        virtual bool isRunning() const = 0;
        virtual bool isPaused() const = 0;
    };

    using LaserPreviewCompiler = std::function<bool(
        const Eg::SceneManager& scene, const LayerManager* layers,
        const ToolpathJobSpec& spec, QString& error)>;

    // 真实激光端口（Phase 2b）：把 LaserParams 映射为 ToolpathJobSpec，
    // 通过 ProcessingJobService 走 CAM 编译 + Hardware 下发；急停同时通知
    // DeviceHost / EmergencyStopController。
    class CadLaserProcessPort final : public ILaserProcessPort
    {
    public:
        void attach(ApplicationCompositionRoot* root);
        void setSceneStore(DocumentSceneStore* store) { m_sceneStore = store; }
        void setJobTransport(ILaserJobTransport* transport) { m_jobTransport = transport; }
        void setPreviewCompiler(LaserPreviewCompiler compiler) { m_previewCompiler = std::move(compiler); }

        bool isConnected() const override;
        bool startJob(const LaserParams& params, QString* error = nullptr) override;
        bool pauseJob(QString* error = nullptr) override;
        bool resumeJob(QString* error = nullptr) override;
        bool stopJob(QString* error = nullptr) override;
        bool emergencyStop(QString* error = nullptr) override;
        bool previewJob(const LaserParams& params, QString* error = nullptr) override;

    private:
        ApplicationCompositionRoot* m_root = nullptr;
        DocumentSceneStore* m_sceneStore = nullptr;
        ILaserJobTransport* m_jobTransport = nullptr;
        LaserPreviewCompiler m_previewCompiler;
    };
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
