#include "Assembly/Host/ThemeController.h"

#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStringList>
#include <QStyle>

#include "UiShell/Contract/HostContext.h"

namespace AA
{
    namespace
    {
        // 读样式表
        QString readStyleSheet(const QString& path)
        {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                return QString();

            return QString::fromUtf8(file.readAll());
        }
    }  // namespace

    QPalette ThemeController::paletteFor(const QString& themeId)
    {
        // System 跟随系统外观：使用系统标准调色板即可。
        if (themeId == QLatin1String(ThemeId::System))
        {
            return QApplication::style()->standardPalette();
        }

        // 深色系（Dark / HighContrast / Slate）。Slate 基于浅色 QSS 叠加差异，
        // 但其语义是深色主题，需给出深色调色板以免 palette 与样式割裂。
        if (themeId == QLatin1String(ThemeId::Dark)
            || themeId == QLatin1String(ThemeId::HighContrast)
            || themeId == QLatin1String(ThemeId::Slate))
        {
            QPalette palette;
            palette.setColor(QPalette::Window, QColor(QStringLiteral("#1b212a")));
            palette.setColor(QPalette::WindowText, QColor(QStringLiteral("#e6ebf2")));
            palette.setColor(QPalette::Base, QColor(QStringLiteral("#1b222c")));
            palette.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#202834")));
            palette.setColor(QPalette::Text, QColor(QStringLiteral("#e6ebf2")));
            palette.setColor(QPalette::Button, QColor(QStringLiteral("#2a3341")));
            palette.setColor(QPalette::ButtonText, QColor(QStringLiteral("#e6ebf2")));
            palette.setColor(QPalette::Highlight, QColor(QStringLiteral("#2f4a6b")));
            palette.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#ffffff")));
            palette.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#202834")));
            palette.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#e6ebf2")));
            palette.setColor(QPalette::Disabled, QPalette::WindowText, QColor(QStringLiteral("#6b7684")));
            palette.setColor(QPalette::Disabled, QPalette::Text, QColor(QStringLiteral("#6b7684")));
            palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(QStringLiteral("#6b7684")));
            return palette;
        }

        // 浅色系（Light / Blue 等）：显式给出浅色调色板。
        // 不能退回 style()->standardPalette()——macOS 深色模式下系统标准调色板是深色的，
        // 会导致“选了浅色皮肤但实际调色板仍是深色”，进而让画布/面板无法切到浅色。
        QPalette palette;
        palette.setColor(QPalette::Window, QColor(QStringLiteral("#f5f7fa")));
        palette.setColor(QPalette::WindowText, QColor(QStringLiteral("#1f2937")));
        palette.setColor(QPalette::Base, QColor(QStringLiteral("#ffffff")));
        palette.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#f9fafb")));
        palette.setColor(QPalette::Text, QColor(QStringLiteral("#1f2937")));
        palette.setColor(QPalette::Button, QColor(QStringLiteral("#ffffff")));
        palette.setColor(QPalette::ButtonText, QColor(QStringLiteral("#1f2937")));
        palette.setColor(QPalette::Highlight, QColor(QStringLiteral("#3b82f6")));
        palette.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#ffffff")));
        palette.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#1f2937")));
        palette.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#ffffff")));
        palette.setColor(QPalette::Disabled, QPalette::WindowText, QColor(QStringLiteral("#9ca3af")));
        palette.setColor(QPalette::Disabled, QPalette::Text, QColor(QStringLiteral("#9ca3af")));
        palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(QStringLiteral("#9ca3af")));
        return palette;
    }

    bool ThemeController::apply(const QString& themeId,
                                const QString& customPrefix,
                                const QString& profileDir)
    {
        auto* app = qobject_cast<QApplication*>(QCoreApplication::instance());
        if (!app)
            return false;

        // 派生皮肤（blue / slate / system / high_contrast）先套基础皮肤，
        // 再叠加差异规则；三层来源都遵循同一顺序，后写入的优先级更高。
        const QString baseId = ThemeCatalog::baseId(themeId);
        const QStringList ids = (baseId == themeId)
            ? QStringList{ themeId } : QStringList{ baseId, themeId };
        QStringList sheets;

        for (const QString& id : ids)
        {
            const QString frameworkSheet = readStyleSheet(
                QStringLiteral(":/UiShell/styles/") + id + QStringLiteral(".qss"));
            if (!frameworkSheet.isEmpty())
                sheets.append(frameworkSheet);
        }

        if (!customPrefix.isEmpty())
        {
            QString strPrefix = customPrefix;
            if (!strPrefix.startsWith(QLatin1Char(':')))
                strPrefix.prepend(QLatin1Char(':'));

            for (const QString& id : ids)
            {
                const QString customerSheet = readStyleSheet(
                    strPrefix + QStringLiteral("/styles/") + id + QStringLiteral(".qss"));
                if (!customerSheet.isEmpty())
                    sheets.append(customerSheet);
            }
        }

        // 外置 profile：<profileDir>/styles/<id>.qss 覆盖内置与客户 qrc 皮肤。
        if (!profileDir.isEmpty())
        {
            for (const QString& id : ids)
            {
                const QString externalSheet = readStyleSheet(
                    QDir(profileDir).absoluteFilePath(
                        QStringLiteral("styles/") + id + QStringLiteral(".qss")));
                if (!externalSheet.isEmpty())
                    sheets.append(externalSheet);
            }
        }

        if (sheets.isEmpty())
            return false;

        // 先换调色板再换样式表,两处颜色成对维护
        app->setPalette(paletteFor(themeId));
        app->setStyleSheet(sheets.join(QStringLiteral("\n")));
        // 记录当前皮肤 id：晚于本次切换创建的控件（如按文档懒创建的 2D 视口）
        // 收不到 notifyHostContext，需要能自行读到当前值。
        app->setProperty(ThemeProperty::ShellThemeId, themeId);
        return true;
    }
}  // namespace AA