/**
 * @file ExportWriterBase.cpp
 * @brief 导出写入器基类实现
 *
 * 提供导出功能的基础实现。
 */
#include "ExportWriterBase.h"

#include <utility>
#include <vector>

#include "FileIO/FileIOManager.h"
#include "Log/AprLogger.h"
#include "Engine/AprEntity/AprEntity.h"
#include "Engine3D/Export/FioExportConverter.h"

ExportWriterBase::ExportWriterBase(
    Fio::FileFormat format, QStringList extensions, QString formatName, QString defaultExtension)
    : m_format(format)
    , m_extensions(std::move(extensions))
    , m_formatName(std::move(formatName))
    , m_defaultExtension(std::move(defaultExtension))
{
}

Fio::FileFormat ExportWriterBase::format() const
{
    return m_format;
}

QStringList ExportWriterBase::supportedExtensions() const
{
    return m_extensions;
}

QString ExportWriterBase::formatName() const
{
    return m_formatName;
}

QString ExportWriterBase::defaultExtension() const
{
    return m_defaultExtension;
}

Fio::FileFormat ExportWriterBase::resolveFormat(const Fio::VecAprEntityPtr& /*entities*/) const
{
    return m_format;
}

QString ExportWriterBase::successMessage() const
{
    return QStringLiteral("%1 export successful").arg(m_formatName);
}

ExportResult ExportWriterBase::write(const ExportContext& context, const Fio::VecAprEntityPtr& entities)
{
    Fio::FileIOManager fileIO;

    std::vector<const Eg::AprEntity*> raw;
    raw.reserve(entities.size());
    for (const auto& entity : entities)
    {
        raw.push_back(entity.get());
    }

    // Engine 图元 → 中立 IR：具体子类字段的读取与图层表/包围盒都在 Engine 侧完成，
    // FileIO 只负责按格式序列化。
    Eg::FioExportBuffers buffers;
    if (!Eg::FioExportConverter::convertAll(raw.data(), raw.size(), buffers))
    {
        const QString msg = QStringLiteral("%1 export failed: IR conversion error").arg(m_formatName);
        APR_ERRORF("[%s] Failed: %s", m_formatName.toUtf8().constData(), msg.toUtf8().constData());
        return ExportResult::fail(msg);
    }

    const Fio::FileFormat fmt = resolveFormat(entities);
    const Fio::FioExportDocument document = buffers.view();

    char errBuf[1024] = { 0 };
    const bool ok = fileIO.exportDocument(
        context.targetPath.toUtf8().toStdString().c_str(), fmt, document, errBuf, sizeof(errBuf));

    if (!ok)
    {
        QString msg = QString::fromUtf8(errBuf);
        APR_ERRORF("[%s] Failed: %s", m_formatName.toUtf8().constData(), msg.toUtf8().constData());
        return ExportResult::fail(msg);
    }

    return ExportResult::ok(successMessage(), static_cast<int>(entities.size()));
}