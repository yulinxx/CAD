#pragma once

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include <functional>

#include <QString>

#include "ILaserProcessPort.h"
#include "UiCad/ActiveSceneAccess.h"
#include "UiCad/Ports/LaserProcess.h"

namespace CadUi
{
    class Runtime;
    class Services;
}

class LayerManager;

namespace Eg
{
    class SceneManager;
}

namespace AprX
{

    // 加工服务的窄转发接口：桌面实现直接转发 ProcessingJobService，
    // 测试可注入记录来源场景的桩，不需要装配硬件。
    class ILaserJobTransport
    {
    public:
        virtual ~ILaserJobTransport() = default;
        virtual bool startJob(const Eg::SceneManager& scene, const LayerManager* layers,
                              const CadUi::LaserJobSpec& spec, QString& error) = 0;
        virtual bool pauseJob(QString& error) = 0;
        virtual bool resumeJob(QString& error) = 0;
        virtual bool abortJob(QString& error) = 0;
        virtual bool isRunning() const = 0;
        virtual bool isPaused() const = 0;
    };

    // 生产传输：把客户端口接到 UiCad::Services 的加工作业域。
    // CustomerModule 在 Runtime 装配后注入；测试仍可换成记录型桩。
    class CadLaserJobTransport final : public ILaserJobTransport
    {
    public:
        void attach(CadUi::Services& services) { m_services = &services; }
        bool isConnected() const;

        bool startJob(const Eg::SceneManager& scene, const LayerManager* layers,
                      const CadUi::LaserJobSpec& spec, QString& error) override;
        bool pauseJob(QString& error) override;
        bool resumeJob(QString& error) override;
        bool abortJob(QString& error) override;
        bool isRunning() const override;
        bool isPaused() const override;

    private:
        CadUi::Services* m_services = nullptr;
    };

    using LaserPreviewCompiler = std::function<bool(
        const Eg::SceneManager& scene, const LayerManager* layers,
        const CadUi::LaserJobSpec& spec, QString& error)>;

    // 真实激光端口（Phase 2b）：把 LaserParams 映射为 UiCad 的 LaserJobSpec，
    // 通过 ProcessingJobService 走 CAM 编译 + Hardware 下发；急停同时通知
    // DeviceHost / EmergencyStopController。
    class CadLaserProcessPort final : public ILaserProcessPort
    {
    public:
        void attach(CadUi::Runtime& runtime);
        // B2：活动场景访问口——生产由 attach() 从 services 取，测试经此 setter 注入 fake。
        void setActiveSceneAccess(CadUi::IActiveSceneAccess* access) { m_sceneAccess = access; }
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
        CadUi::ILaserJobService* jobService() const;

        CadUi::Services* m_services = nullptr;
        CadUi::IActiveSceneAccess* m_sceneAccess = nullptr;
        ILaserJobTransport* m_jobTransport = nullptr;
        LaserPreviewCompiler m_previewCompiler;
    };
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
