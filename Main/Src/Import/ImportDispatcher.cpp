/**
 * @file ImportDispatcher.cpp
 * @brief 导入调度器实现
 */
#include "ImportDispatcher.h"
#include "Log/AprLogger.h"
#include "FileIO/FormatRegistry.h"

#include <chrono>

#include <QCoreApplication>
#include <QFileInfo>

void ImportDispatcher::registerReader(std::unique_ptr<IImportReader> reader)
{
    if (!reader)
    {
        APR_WARN("[ImportDispatcher] registerReader ignored: null reader");
        return;
    }

    Fio::FileFormat fmt = reader->format();
    const QString formatName = reader->formatName();

    // 同格式重复注册会静默覆盖先注册者，这里必须留痕：注册顺序决定最终生效的读取器
    auto existing = m_formatMap.find(fmt);
    if (existing != m_formatMap.end())
    {
        APR_WARNF("[ImportDispatcher] Reader for format=%d already registered ('%s'), overriding with '%s'",
            static_cast<int>(fmt),
            existing->second->formatName().toUtf8().constData(),
            formatName.toUtf8().constData());
    }

    m_formatMap[fmt] = reader.get();
    m_readers.push_back(std::move(reader));
}

ImportResult ImportDispatcher::dispatch(const ImportContext& context, Fio::VecAprEntityPtr& outEntities)
{
    // 文件存在性检查
    QFileInfo fi(context.sourcePath);
    if (!fi.exists())
    {
        QString msg = QCoreApplication::translate("ImportDispatcher", "File not found: %1").arg(context.sourcePath);
        APR_ERRORF("[ImportDispatcher] %s", msg.toUtf8().constData());
        return ImportResult::fail(msg, ImportErrorType::FileNotFound);
    }

    // 如果未指定格式，自动检测
    Fio::FileFormat fmt = context.format;
    if (fmt == Fio::FileFormat::Unknown)
    {
        fmt = detectFormat(context.sourcePath);
    }

    if (fmt == Fio::FileFormat::Unknown)
    {
        QString msg =
            QCoreApplication::translate("ImportDispatcher", "Unsupported file format: %1").arg(fi.suffix().toUpper());
        APR_ERRORF("[ImportDispatcher] %s", msg.toUtf8().constData());
        return ImportResult::fail(msg, ImportErrorType::FormatNotSupported);
    }

    IImportReader* reader = findReader(fmt);
    if (!reader)
    {
        QString msg = QCoreApplication::translate("ImportDispatcher", "No reader registered for format=%1")
                          .arg(static_cast<int>(fmt));
        APR_ERRORF("[ImportDispatcher] %s (suffix='%s', %zu reader(s) registered)",
            msg.toUtf8().constData(),
            fi.suffix().toUtf8().constData(),
            m_readers.size());
        return ImportResult::fail(msg, ImportErrorType::FormatNotSupported);
    }

    // 构造完整上下文（注入检测到的格式）
    ImportContext fullCtx = context;
    fullCtx.format = fmt;

    const auto startTime = std::chrono::steady_clock::now();
    ImportResult result = reader->read(fullCtx, outEntities);
    const auto elapsedMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startTime).count();

    // 读取结果
    if (result.success)
    {
        // 导入成功
    }
    else
    {
        APR_ERRORF("[ImportDispatcher] Reader '%s' failed after %lld ms: errorType=%d, message=%s",
            reader->formatName().toUtf8().constData(),
            static_cast<long long>(elapsedMs),
            static_cast<int>(result.errorType),
            result.message.toUtf8().constData());
    }

    return result;
}

Fio::FileFormat ImportDispatcher::detectFormat(const QString& filePath)
{
    return Fio::FormatRegistry::instance().detectFormat(filePath.toUtf8().constData());
}

QStringList ImportDispatcher::supportedExtensions() const
{
    QStringList exts;
    for (const auto& r : m_readers)
    {
        exts.append(r->supportedExtensions());
    }
    return exts;
}

QStringList ImportDispatcher::supportedExtensions(const QString& workbenchId) const
{
    QStringList exts;

    const bool is2DWorkbench = (workbenchId == QStringLiteral("2D"));
    const bool is3DWorkbench = (workbenchId == QStringLiteral("3D"));

    for (const auto& r : m_readers)
    {
        // 逐扩展名判定维度：原生 .apr/.apr3d 由同一读取器承载，但 2D/3D 工作台
        // 只应看到各自对应的后缀。
        for (const QString& ext : r->supportedExtensions())
        {
            const ImportDimension dim = r->dimensionForExtension(ext);

            // 判断该扩展名是否与当前工作台兼容
            bool compatible = false;
            if (dim == ImportDimension::Both)
            {
                // 通用格式（如图片、Native 同时支持 2D/3D）总是兼容
                compatible = true;
            }
            else if (is2DWorkbench && dim == ImportDimension::Dim2D)
            {
                compatible = true;
            }
            else if (is3DWorkbench && dim == ImportDimension::Dim3D)
            {
                compatible = true;
            }

            if (compatible)
            {
                exts.append(ext);
            }
        }
    }

    return exts;
}

QStringList ImportDispatcher::extensionsForFormat(Fio::FileFormat format) const
{
    const IImportReader* reader = findReader(format);
    return reader ? reader->supportedExtensions() : QStringList();
}

bool ImportDispatcher::canImport(const QString& filePath, QString* reasonOut) const
{
    Fio::FileFormat fmt = detectFormat(filePath);
    if (findReader(fmt) == nullptr)
    {
        const QString reason =
            QStringLiteral("No reader available (format not supported or not registered): %1").arg(filePath);
        if (reasonOut)
        {
            *reasonOut = reason;
        }
        APR_DEBUGF("[ImportDispatcher] canImport=false: %s", reason.toUtf8().constData());
        return false;
    }
    return true;
}

bool ImportDispatcher::canImport(const QString& filePath, const QString& workbenchId, QString* reasonOut) const
{
    // 先检查是否可以被任何读取器导入
    QString reason;
    if (!canImport(filePath, &reason))
    {
        if (reasonOut)
        {
            *reasonOut = reason;
        }
        return false;
    }

    // 根据工作台过滤
    const QStringList exts = supportedExtensions(workbenchId);
    const QString ext = QFileInfo(filePath).suffix().toLower();
    if (!exts.contains(ext))
    {
        const QString reason2 =
            QStringLiteral("Workbench %1 does not support extension .%2: %3").arg(workbenchId, ext, filePath);
        if (reasonOut)
        {
            *reasonOut = reason2;
        }
        APR_DEBUGF("[ImportDispatcher] canImport=false: %s", reason2.toUtf8().constData());
        return false;
    }
    return true;
}

IImportReader* ImportDispatcher::findReader(Fio::FileFormat format) const
{
    auto it = m_formatMap.find(format);
    return (it != m_formatMap.end()) ? it->second : nullptr;
}