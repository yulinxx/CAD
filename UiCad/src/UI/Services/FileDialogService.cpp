/**
 * @file FileDialogService.cpp
 * @brief 文件对话框服务实现
 *
 * 提供打开/保存文件对话框的封装。
 */
#include "UI/Services/FileDialogService.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QFileDialog>
#include <QWidget>

#include "FileIO/FileFormat.h"
#include "FileIO/FormatRegistry.h"
#include "Import/ImportService.h"
#include "Log/AprLogger.h"
#include "Services/ProductInfoStore.h"

// ==================== 对话框调用 ====================

QString FileDialogService::getOpenFileName(QWidget* parent, const QString& title, const QString& filter)
{
    APR_DEBUGF("[FileDialogService] getOpenFileName: title=%s, filter=%s",
        title.toUtf8().constData(),
        filter.toUtf8().constData());

    QString result;
    if (QApplication::testAttribute(Qt::AA_DontUseNativeDialogs))
    {
        // 应用显式禁用原生面板（自动化/嵌入场景）：静态辅助函数在 macOS 上不一定遵守，
        // 改用实例 API 并显式设置选项，保证可寻址的 widget 对话框。
        QFileDialog dialog(parent, title, QString(), filter);
        dialog.setOption(QFileDialog::DontUseNativeDialog, true);
        dialog.setFileMode(QFileDialog::ExistingFile);
        dialog.setAcceptMode(QFileDialog::AcceptOpen);
        if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty())
            result = dialog.selectedFiles().constFirst();
    }
    else
    {
        result = QFileDialog::getOpenFileName(parent, title, QString(), filter);
    }

    APR_DEBUGF("[FileDialogService] getOpenFileName returned: %s", result.toUtf8().constData());

    return result;
}

QString FileDialogService::getSaveFileName(QWidget* parent, const QString& title, const QString& filter)
{
    return QFileDialog::getSaveFileName(parent, title, QString(), filter);
}

// ==================== 过滤器映射 ====================

QString FileDialogService::importFilter(const QString& label, const QStringList& extensions)
{
    if (extensions.isEmpty())
    {
        return QObject::tr("All Files (*.*)");
    }

    QString wildcards;
    for (const QString& ext : extensions)
    {
        if (!wildcards.isEmpty())
        {
            wildcards += QLatin1Char(' ');
        }
        wildcards += QStringLiteral("*.") + ext;
    }
    return QStringLiteral("%1 (%2);;All Files (*.*)").arg(label, wildcards);
}

QString FileDialogService::allSupportedFilter(const QStringList& extensions)
{
    return importFilter(QObject::tr("All Supported Files"), extensions);
}

QString FileDialogService::importFilterForFormat(Fio::FileFormat fmt, const QStringList& extensions)
{
    if (extensions.isEmpty())
    {
        // 读取器未登记扩展名时退回 FormatRegistry，避免对话框失去过滤能力
        const char* filter = Fio::FormatRegistry::instance().importFilter(fmt);
        return filter ? QString::fromUtf8(filter) : QObject::tr("All Files (*.*)");
    }

    // 扩展名以读取器判据为准；格式名仍复用 FormatRegistry，避免两处维护文案
    QString label = QObject::tr("Files");
    if (const char* registryFilter = Fio::FormatRegistry::instance().importFilter(fmt))
    {
        const QString full = QString::fromUtf8(registryFilter);
        const int suffixPos = full.indexOf(QStringLiteral(" ("));
        label = suffixPos > 0 ? full.left(suffixPos) : full;
    }
    return importFilter(label, extensions);
}

QString FileDialogService::exportFilterForFormat(Fio::FileFormat fmt)
{
    // 过滤器字符串统一来自 FormatRegistry
    const char* filter = Fio::FormatRegistry::instance().exportFilter(fmt);
    return filter ? QString::fromUtf8(filter) : QObject::tr("All Files (*.*)");
}

namespace
{
    /// 产品名唯一来源：入口 main.cpp 在创建客户模块前设置 QCoreApplication 身份。
    QString productName()
    {
        const QString name = QCoreApplication::applicationName();
        return name.isEmpty() ? QStringLiteral("CAD") : name;
    }
}  // namespace

QString FileDialogService::openFileFilter()
{
    // 2D 的“打开”只允许自定义 2D 文档（.apr），其它格式走“导入”
    const QString configured = CadUi::productInfo().fileFilterName;
    if (!configured.isEmpty())
        return QObject::tr("%1 (*.apr);;All Files (*.*)").arg(configured);
    return QObject::tr("%1 2D File (*.apr);;All Files (*.*)").arg(productName());
}

QString FileDialogService::saveFileFilter()
{
    const QString configured = CadUi::productInfo().fileFilterName;
    if (!configured.isEmpty())
        return QObject::tr("%1 (*.apr);;DXF Files (*.dxf);;SVG Files (*.svg);;All Files (*.*)")
            .arg(configured);
    return QObject::tr("%1 Files (*.apr);;DXF Files (*.dxf);;SVG Files (*.svg);;All Files (*.*)")
        .arg(productName());
}

QString FileDialogService::imageImportFilter()
{
    // 位图判据唯一来源：与拖拽共用 ImportService::imageExtensions()
    return importFilter(QObject::tr("Image Files"), ImportService::imageExtensions());
}
void FileDialogService::setProductInfo(const CadUi::ProductInfo& info)
{
    CadUi::setProductInfo(info);
}
