#pragma once
/**
 * @file QmlTheme.h
 * @brief AprilX QML 主题 id 的实际外观解析
 */
#include <QApplication>
#include <QPalette>
#include <QString>

namespace AprX
{
    /**
     * @brief 把名义皮肤 id 解析成 QML 实际应使用的深浅色 id
     *
     * 与 C++ 画布（RenderWidget::setCanvasTheme）同一条规则：主题 id 只说明
     * 名义上选了哪套皮肤，最终以窗口实际的 QPalette 为准。调色板是深色时，
     * QML 的 Theme.qml 也必须按深色取色，否则会出现「窗口是深色的、
     * QML 面板却是浅色的」。
     *
     * 只在 palette 为深色时改写；显式选 dark/high_contrast 时原值本就表示深色。
     */
    inline QString effectiveThemeId(const QString& themeId)
    {
        if (QApplication::palette().color(QPalette::Window).lightness() < 128)
        {
            return QStringLiteral("dark");
        }
        return themeId;
    }
}  // namespace AprX
