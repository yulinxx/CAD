#pragma once

#include <QObject>
#include <QString>

#include "LaserParams.h"
#include "ports/ILaserProcessPort.h"

namespace AprX
{
    enum class LaserJobState
    {
        Idle,
        Ready,
        Running,
        Paused,
        Stopped,
        Error
    };

    inline const char* laserJobStateId(LaserJobState state)
    {
        switch (state)
        {
        case LaserJobState::Running: return "running";
        case LaserJobState::Paused: return "paused";
        case LaserJobState::Stopped: return "stopped";
        case LaserJobState::Error: return "error";
        case LaserJobState::Ready: return "ready";
        case LaserJobState::Idle: return "idle";
        }
        return "idle";
    }

    // 加工状态机（单一职责）：只管状态迁移合法性与参数校验，不碰控件、不碰硬件细节。
    // 迁移规则：Idle/Ready -> Running(start)；Running <-> Paused；Running/Paused -> Stopped(stop)；
    // 任意态急停 -> Error（锁存，必须先 resetError 回 Idle）；下发失败 -> Error 并保留 errorText。
    class LaserJobController final : public QObject
    {
        Q_OBJECT
        Q_PROPERTY(QString state READ stateText NOTIFY stateChanged)
        Q_PROPERTY(bool canStart READ canStart NOTIFY stateChanged)
        Q_PROPERTY(bool canPause READ canPause NOTIFY stateChanged)
        Q_PROPERTY(bool canResume READ canResume NOTIFY stateChanged)
        Q_PROPERTY(bool canStop READ canStop NOTIFY stateChanged)
        Q_PROPERTY(QString errorText READ errorText NOTIFY errorTextChanged)
        Q_PROPERTY(int powerPercent READ powerPercent WRITE setPowerPercent NOTIFY paramsChanged)
        Q_PROPERTY(double speedMmPerSec READ speedMmPerSec WRITE setSpeedMmPerSec NOTIFY paramsChanged)
        Q_PROPERTY(int passes READ passes WRITE setPasses NOTIFY paramsChanged)
        Q_PROPERTY(double focusMm READ focusMm WRITE setFocusMm NOTIFY paramsChanged)
        Q_PROPERTY(bool airAssist READ airAssist WRITE setAirAssist NOTIFY paramsChanged)

    public:
        explicit LaserJobController(ILaserProcessPort* port, QObject* parent = nullptr);

        LaserJobState state() const { return m_state; }
        QString stateText() const { return QString::fromLatin1(laserJobStateId(m_state)); }
        bool canStart() const { return m_state == LaserJobState::Idle || m_state == LaserJobState::Ready || m_state == LaserJobState::Stopped; }
        bool canPause() const { return m_state == LaserJobState::Running; }
        bool canResume() const { return m_state == LaserJobState::Paused; }
        bool canStop() const { return m_state == LaserJobState::Running || m_state == LaserJobState::Paused; }
        const QString& errorText() const { return m_errorText; }

        const LaserParams& params() const { return m_params; }
        int powerPercent() const { return m_params.powerPercent; }
        double speedMmPerSec() const { return m_params.speedMmPerSec; }
        int passes() const { return m_params.passes; }
        double focusMm() const { return m_params.focusMm; }
        bool airAssist() const { return m_params.airAssist; }

        void setPowerPercent(int value);
        void setSpeedMmPerSec(double value);
        void setPasses(int value);
        void setFocusMm(double value);
        void setAirAssist(bool value);

        bool start();
        bool pause();
        bool resume();
        bool stop();
        bool emergencyStop();
        bool preview();
        void resetError();

        // 预估加工时长（秒）：当前只有参数级粗估（周长未知时按 passes 比例给出相对值），
        // 真实路径长度由 Phase 2 的 CAM 结果注入；这里只做纯参数计算，不假装精确。
        double estimatedSeconds(double pathLengthMm) const;

    signals:
        void stateChanged();
        void paramsChanged();
        void errorTextChanged();
        void statusMessage(const QString& text);

    private:
        bool callPort(bool (ILaserProcessPort::*method)(QString*), const char* action);

        ILaserProcessPort* m_port = nullptr;
        LaserParams m_params;
        LaserJobState m_state = LaserJobState::Ready;
        QString m_errorText;
    };
}  // namespace AprX
