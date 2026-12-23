/**
 * @file LicensingBootstrap.cpp
 * @brief 启动期授权闸门实现 — 逻辑自 CADApplicationRuntime::run 原样迁移（P2-2.7）
 */
#include "Runtime/LicensingBootstrap.h"

#include <QApplication>
#include <QCoreApplication>
#include <QFontInfo>
#include <QMessageBox>
#include <QObject>
#include <QPushButton>

#include "License/LicenseDialog.h"
#include "License/LicenseDLL.h"
#include "License/TrialManager.h"
#include "Log/AprLogger.h"
#include "UI/Services/UiFeatureGate.h"

namespace
{
    struct LicenseProbe
    {
        bool checkEnabled = false;
        bool valid = false;
        bool hasInfo = false;
        LicenseInfo info{};
    };

    // 试用/授权对话框文案（QCoreApplication::translate 的 context 键）。
    // QT_TRANSLATE_NOOP 仅作静态标记供 lupdate 提取，运行时经 translate 翻译。
    constexpr auto kTrialExpiredTitle = QT_TRANSLATE_NOOP("CADApplicationRuntime", "Trial Expired");
    constexpr auto kTrialExpiredBody =
        QT_TRANSLATE_NOOP("CADApplicationRuntime", "Your trial period has ended.\n\nPlease register to continue using the software.");
    constexpr auto kTrialVersionBody =
        QT_TRANSLATE_NOOP("CADApplicationRuntime", "Trial Version\n\nYou have %1 day(s) remaining in your trial period.\n\nYou can continue using the trial version or activate a license now.");
    constexpr auto kTrialActiveTitle = QT_TRANSLATE_NOOP("CADApplicationRuntime", "Trial Period");
    constexpr auto kRegisterNow = QT_TRANSLATE_NOOP("CADApplicationRuntime", "Register Now");
    constexpr auto kContinueTrial = QT_TRANSLATE_NOOP("CADApplicationRuntime", "Continue Trial");
    constexpr auto kExit = QT_TRANSLATE_NOOP("CADApplicationRuntime", "Exit");

    // 授权闸门提示出现在主题/字号配置加载之前，不能接全局主题字体链路。
    // 以当前应用默认字体为基线放大两档：只影响这两个启动早期提示，
    // 其余对话框仍随主题字号。用点值而非像素，高 DPI/缩放由 Qt 负责。
    void applyEarlyDialogFont(QMessageBox& box)
    {
        QFont font = QApplication::font();
        int pointSize = font.pointSize();
        if (pointSize <= 0)
        {
            pointSize = QFontInfo(font).pointSize();
        }
        if (pointSize <= 0)
        {
            // 字体以像素设置时取不到点值，保持原样比猜一个数字安全
            return;
        }
        font.setPointSize(pointSize + 2);
        box.setFont(font);
        APR_DEBUGF("[LicensingBootstrap] early dialog font: base=%dpt applied=%dpt", pointSize, font.pointSize());
    }

    // 启动早期对话框前置：在主窗口尚未创建时，QMessageBox/QDialog 以 nullptr 为 parent，
    // macOS 不会自动把它提到最前面，用户看起来像"软件没启动"。
    // 这里强制置顶 + 激活 + raise，确保对话框可见并拿到焦点。
    void presentEarlyDialog(QDialog& dlg)
    {
        dlg.setWindowFlag(Qt::WindowStaysOnTopHint, true);
        dlg.show();
        dlg.raise();
        dlg.activateWindow();
        QApplication::processEvents();
    }

    // 只读探测：不写任何持久化状态，上下文在本函数内创建并销毁
    LicenseProbe probeLicense(const LicenseConfig& config)
    {
        LicenseProbe probe;
        probe.info.structSize = sizeof(LicenseInfo);
        probe.checkEnabled = License_IsCheckEnabled() != 0;
        if (!probe.checkEnabled)
        {
            return probe;
        }

        LicenseContext* ctx = License_Create(&config);
        if (!ctx)
        {
            APR_WARN("[LicensingBootstrap] License_Create failed, treating as unlicensed");
            return probe;
        }

        probe.valid = (License_Check(ctx) == LICENSE_OK);
        if (probe.valid)
        {
            probe.hasInfo = (License_GetInfo(ctx, &probe.info) == LICENSE_OK);
        }
        License_Destroy(ctx);
        return probe;
    }

    void applyLicensedFeatures(const LicenseProbe& probe)
    {
        if (!probe.hasInfo)
        {
            APR_WARN("[LicensingBootstrap] License_GetInfo failed, feature gate stays unrestricted");
            UiFeatureGate::instance().setUnrestricted(true);
            return;
        }

        UiFeatureGate::instance().loadFromLicenseString(QString::fromUtf8(probe.info.features));
        APR_INFOF("[LicensingBootstrap] License features applied: customer='%s' expiry='%s'",
            probe.info.customerName,
            probe.info.expiryDate);
    }
}  // namespace

int LicensingBootstrap::runGate(const QString& configDir)
{
    LicenseConfig config{};
    License_ConfigInit(&config);
    const QByteArray configDirUtf8 = configDir.toUtf8();
    config.configDir = configDirUtf8.constData();

    // === Phase 0: 许可证预检 ===
    // 有效许可证或未启用校验的构建直接返回：Trial_Check() 首次调用在无记录时
    // 会写入 trial.info（Windows 还写注册表），有授权时不应产生这份状态。
    const LicenseProbe license = probeLicense(config);

    if (!license.checkEnabled)
    {
        APR_INFO("[LicensingBootstrap] License check disabled: unrestricted");
        UiFeatureGate::instance().setUnrestricted(true);
        return 0;
    }

    if (license.valid)
    {
        APR_INFO("[LicensingBootstrap] Valid license found, skipping trial checks");
        applyLicensedFeatures(license);
        return 0;
    }

    // === Phase 1: 试用期检查（仅无有效许可证时执行） ===
    Trial_SetConfigDir(configDirUtf8.constData());

    // 翻译上下文保持 "CADApplicationRuntime"：既有 .ts 翻译按该 context 键控，
    // 类迁移不改变用户可见文案的翻译归属。
    auto tr = [](const char* text) {
        return QCoreApplication::translate("CADApplicationRuntime", text);
    };

    int remainingDays = 0;
    const int trialResult = Trial_Check(&remainingDays);
    bool inTrialMode = false;  // 标记用户是否处于试用模式（未持有有效许可证）

    APR_DEBUGF("[LicensingBootstrap] Trial check: result=%d, remainingDays=%d", trialResult, remainingDays);

    if (trialResult == -1)
    {
        // 试用期已结束：必须注册或退出
        int expiredChoice = -1;  // 0=Register, 1=Exit
        QMessageBox expiredBox(QMessageBox::Warning,
            tr(kTrialExpiredTitle),
            tr(kTrialExpiredBody),
            QMessageBox::NoButton,
            nullptr);
        applyEarlyDialogFont(expiredBox);
        QPushButton* regBtn = expiredBox.addButton(tr(kRegisterNow), QMessageBox::AcceptRole);
        QPushButton* exitBtn = expiredBox.addButton(tr(kExit), QMessageBox::RejectRole);
        QObject::connect(regBtn, &QPushButton::clicked, [&expiredChoice]() {
            expiredChoice = 0;
        });
        QObject::connect(exitBtn, &QPushButton::clicked, [&expiredChoice]() {
            expiredChoice = 1;
        });
        presentEarlyDialog(expiredBox);
        expiredBox.exec();

        if (expiredChoice != 0)
        {
            APR_INFO("[LicensingBootstrap] Trial expired: user chose to exit");
            return -1;
        }

        // 用户选择注册 → 激活成功才继续，否则退出
        LicenseDialog dlg(configDir);
        presentEarlyDialog(dlg);
        if (dlg.exec() != QDialog::Accepted)
        {
            APR_WARN("[LicensingBootstrap] Trial expired: user cancelled activation, exiting");
            return -1;
        }
        APR_INFO("[LicensingBootstrap] Trial expired: user activated license successfully");
        // 激活成功，继续执行下面的 License 检查来加载 features
    }
    else if (trialResult == 0 && remainingDays > 0)
    {
        // 试用期活跃：提示剩余天数，可选择注册或继续试用
        UiFeatureGate::instance().setUnrestricted(true);
        APR_INFOF("[LicensingBootstrap] Trial active: %d days remaining", remainingDays);

        QString trialMsg = tr(kTrialVersionBody).arg(remainingDays);

        int trialChoice = -1;  // 0=Register, 1=Continue
        QMessageBox trialBox(QMessageBox::Information, tr(kTrialActiveTitle), trialMsg, QMessageBox::NoButton, nullptr);
        applyEarlyDialogFont(trialBox);
        QPushButton* regBtn = trialBox.addButton(tr(kRegisterNow), QMessageBox::AcceptRole);
        QPushButton* contBtn = trialBox.addButton(tr(kContinueTrial), QMessageBox::RejectRole);
        QObject::connect(regBtn, &QPushButton::clicked, [&trialChoice]() {
            trialChoice = 0;
        });
        QObject::connect(contBtn, &QPushButton::clicked, [&trialChoice]() {
            trialChoice = 1;
        });
        presentEarlyDialog(trialBox);
        trialBox.exec();

        APR_DEBUGF("[LicensingBootstrap] Trial dialog choice=%d", trialChoice);

        if (trialChoice == 0)
        {
            // 用户选择注册 → 激活成功则应用 License features，失败仍以试用模式继续
            LicenseDialog dlg(configDir);
            presentEarlyDialog(dlg);
            if (dlg.exec() == QDialog::Accepted)
            {
                APR_INFO("[LicensingBootstrap] Trial active: user activated license, upgrading to licensed mode");
                // 激活成功，继续执行下面的 License 检查来加载 features
            }
            else
            {
                APR_INFO("[LicensingBootstrap] Trial active: user cancelled activation, continuing in trial mode");
                inTrialMode = true;
            }
        }
        else
        {
            APR_INFO("[LicensingBootstrap] Trial active: user chose to continue trial");
            inTrialMode = true;
        }
    }
    else
    {
        // 试用期异常状态（天数为0但未过期）：按试用模式处理
        APR_WARN("[LicensingBootstrap] Trial check unexpected state, falling back to trial mode");
        inTrialMode = true;
        UiFeatureGate::instance().setUnrestricted(true);
    }

    // === Phase 2: 许可证复核（仅处理试用流程中用户点了注册的场景） ===
    if (inTrialMode)
    {
        return 0;
    }

    const LicenseProbe fresh = probeLicense(config);
    if (fresh.valid)
    {
        applyLicensedFeatures(fresh);
        return 0;
    }

    // 没有有效许可证且用户未在试用期流程中注册 → 弹出激活对话框
    APR_DEBUG("[LicensingBootstrap] License check failed, showing license dialog");
    LicenseDialog dlg(configDir);
    presentEarlyDialog(dlg);
    if (dlg.exec() != QDialog::Accepted)
    {
        APR_WARN("[LicensingBootstrap] License check rejected by user");
        return -3;
    }
    APR_DEBUG("[LicensingBootstrap] License accepted by user");

    // 激活成功后重新探测并应用 features
    const LicenseProbe activated = probeLicense(config);
    if (activated.valid)
    {
        applyLicensedFeatures(activated);
    }

    return 0;
}