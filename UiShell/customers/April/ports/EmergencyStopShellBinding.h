#pragma once

#include <QMetaObject>
#include <QObject>

#include <memory>

#include "UiShell/Export.h"

class EmergencyStopController;
class OperationBus;

namespace AA
{
    class IShellRuntime;
}  // namespace AA

namespace Apr
{
    class EmergencyStopOverlay;

    // 急停浮层 → UiShell 宿主窗口的窄接线。
    // CustomerModule 只持有本适配器，不直接依赖 UiShell Assembly 头；
    // 状态机语义、只读判定仍由 EmergencyStopController 持有。
    // 内部实现不跨 DLL 导出；测试直接编译客户源文件使用。
    class EmergencyStopShellBinding final : public QObject
    {
    public:
        explicit EmergencyStopShellBinding(QObject* parent = nullptr);
        ~EmergencyStopShellBinding() override;

        EmergencyStopShellBinding(const EmergencyStopShellBinding&) = delete;
        EmergencyStopShellBinding& operator=(const EmergencyStopShellBinding&) = delete;

        void attach(AA::IShellRuntime* runtime,
                    EmergencyStopController* safety,
                    OperationBus* bus);
        void detach();

        EmergencyStopOverlay* overlay() const;

    private:
        bool attachToHost();
        void attachWhenHostReady();

        std::unique_ptr<EmergencyStopOverlay> m_overlay;
        QMetaObject::Connection m_stateConnection;
        AA::IShellRuntime* m_runtime = nullptr;
        EmergencyStopController* m_safety = nullptr;
        bool m_attached = false;
    };
}  // namespace Apr
