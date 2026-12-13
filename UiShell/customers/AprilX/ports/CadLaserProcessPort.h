#pragma once

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include <QString>

#include "ILaserProcessPort.h"

class ApplicationCompositionRoot;
class DeviceHost;
class ProcessingJobService;
class EmergencyStopController;

namespace AprX
{
    class DocumentSceneStore;

    // 真实激光端口（Phase 2b）：把 LaserParams 映射为 ToolpathJobSpec，
    // 通过 ProcessingJobService 走 CAM 编译 + Hardware 下发；急停同时通知
    // DeviceHost / EmergencyStopController。
    class CadLaserProcessPort final : public ILaserProcessPort
    {
    public:
        void attach(ApplicationCompositionRoot* root);
        void setSceneStore(DocumentSceneStore* store) { m_sceneStore = store; }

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
    };
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
