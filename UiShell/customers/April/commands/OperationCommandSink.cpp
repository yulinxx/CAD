#include "OperationCommandSink.h"

#include <QApplication>
#include <QCoreApplication>
#include <QFileDialog>
#include <QVariantMap>

#include "Import/ImportOptions.h"
#include "Import/ImportResult.h"
#include "Import/ImportService.h"
#include "Log/AprLogger.h"
#include "UI2D/Operation/CommandCatalog.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Operation/OperationRouting.h"
#include "UiDialogs/AboutDialogs.h"
#include "UiShell/Assembly/IShellRuntime.h"

#if BUILD_UI3D
#include "UI3D/Operation/CommandCatalog3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#include "UI3D/Operation/OperationDispatch3D.h"
#endif

namespace
{
    struct ImportSpec
    {
        const char* command;
        const char* title;
        const char* filter;
    };

    const ImportSpec* findImportSpec(const QString& commandId)
    {
        static const ImportSpec specs[] = {
            { "file.import_all", "Import", "All Supported (*.*)" },
            { "file.import_model", "Import 3D Model", "3D Models (*.obj *.stl *.step *.stp *.iges *.igs)" },
            { "file.import_dxf", "Import DXF", "DXF (*.dxf)" },
            { "file.import_plt", "Import PLT", "PLT (*.plt *.hpgl)" },
            { "file.import_svg", "Import SVG", "SVG (*.svg)" },
            { "file.import_pdf", "Import PDF", "PDF (*.pdf)" },
            { "file.import_ai", "Import AI", "AI (*.ai)" },
            { "file.import_ug", "Import UG", "UG (*.prt)" },
            { "file.import_image", "Import Image", "Images (*.png *.jpg *.jpeg *.bmp *.gif *.tif *.tiff *.webp)" },
            { "file.import_step", "Import STEP", "STEP (*.step *.stp)" },
            { "file.import_obj", "Import OBJ", "OBJ (*.obj)" },
            { "file.import_stl", "Import STL", "STL (*.stl)" },
        };
        for (const ImportSpec& s : specs)
        {
            if (commandId == QLatin1String(s.command))
                return &s;
        }
        return nullptr;
    }

    bool isImportCommand(const QString& commandId)
    {
        return findImportSpec(commandId) != nullptr;
    }

    bool isShellCommand(const QString& commandId)
    {
        return commandId.startsWith(QLatin1String("theme."))
            || commandId.startsWith(QLatin1String("language."))
            || commandId == QLatin1String("help.about")
            || commandId == QLatin1String("view.switch_to_2d")
            || commandId == QLatin1String("view.switch_to_3d");
    }

    QString themeIdOf(const QString& commandId)
    {
        const QString name = commandId.mid(QStringLiteral("theme.").size());
        if (name == QLatin1String("dark"))
            return QStringLiteral("dark");
        if (name == QLatin1String("blue"))
            return QStringLiteral("blue");
        if (name == QLatin1String("slate"))
            return QStringLiteral("slate");
        if (name == QLatin1String("highcontrast"))
            return QStringLiteral("high_contrast");
        if (name == QLatin1String("system"))
            return QStringLiteral("system");
        return QStringLiteral("light");  // light / default / unknown
    }

    bool tryDispatchImport(const QString& commandId, ImportService* importService)
    {
        if (!importService)
            return false;

        const ImportSpec* spec = findImportSpec(commandId);
        if (!spec)
            return false;

        const QString path = QFileDialog::getOpenFileName(
            QApplication::activeWindow(), QString::fromUtf8(spec->title), QString(), QString::fromUtf8(spec->filter));
        if (path.isEmpty())
            return true; // 用户取消也算已处理

        ImportOptions opts;
        opts.importAsNewDocument = false;
        opts.autoFit = true;
        const ImportResult result = importService->importFile(path, opts);
        if (!result.success)
            APR_WARNF("[OperationCommandSink] Import failed: %s", result.message.toUtf8().constData());
        return true;
    }
}  // namespace

namespace Apr
{
    bool OperationCommandSink::isShellHandledCommand(const QString& commandId)
    {
        return isShellCommand(commandId) || isImportCommand(commandId);
    }

    void OperationCommandSink::setThreeD(bool is3D)
    {
        m_threeD = is3D;
        if (m_shellRuntime)
            m_shellRuntime->setActiveWorkbenchId(is3D ? QStringLiteral("3D") : QStringLiteral("2D"));
    }

    void OperationCommandSink::dispatch(const QString& commandId, const QVariantMap& params)
    {
        AA::IShellRuntime* runtime = m_shellRuntime;

        if (commandId.startsWith(QLatin1String("theme.")))
        {
            if (runtime)
                runtime->switchTheme(themeIdOf(commandId));
            return;
        }
        if (commandId.startsWith(QLatin1String("language.")))
        {
            if (runtime)
                runtime->switchLanguage(commandId.mid(QStringLiteral("language.").size()));
            return;
        }
        if (commandId == QLatin1String("help.about"))
        {
            if (runtime)
                runtime->openDialog(QString::fromLatin1(AA::about::kAboutDlgId), nullptr);
            return;
        }
        if (commandId == QLatin1String("view.switch_to_2d") || commandId == QLatin1String("view.switch_to_3d"))
        {
            if (!m_workbenchSwitch)
            {
                APR_WARNF("[OperationCommandSink] Workbench switch has no host: %s", qPrintable(commandId));
                return;
            }
            setThreeD(commandId == QLatin1String("view.switch_to_3d"));
            // Single owner: the command sink changes customer state first, then asks
            // the shell (which owns the widget tree) to mount the new viewport once.
            m_workbenchSwitch(commandId);
            if (runtime)
                runtime->refreshCenterView();
            return;
        }

#if BUILD_UI3D
        if (m_threeD && m_bus3D)
        {
            const OperationId3D op3d = CommandCatalog3D::operationForCommandId(commandId);
            if (op3d != OperationId3D::None && m_bus3D->hasOperation(op3d))
            {
                runOperation3D(m_bus3D, op3d, OperationSource3D::Menu, params);
                return;
            }
        }
#endif
        // 3D 工作台下没有 3D 对应的命令（对齐/镜像/复制等 2D 编辑）不能落到隐藏的 2D 场景上。
        if (m_threeD)
        {
            if (tryDispatchImport(commandId, m_importService))
                return;
            APR_WARNF("[OperationCommandSink] Command not available in 3D: %s", qPrintable(commandId));
            return;
        }

        if (!m_bus)
        {
#if BUILD_UI3D
            if (m_bus3D)
            {
                const OperationId3D op3d = CommandCatalog3D::operationForCommandId(commandId);
                if (op3d != OperationId3D::None && m_bus3D->hasOperation(op3d))
                {
                    runOperation3D(m_bus3D, op3d, OperationSource3D::Menu, params);
                    return;
                }
            }
#endif
            if (tryDispatchImport(commandId, m_importService))
                return;
            APR_WARNF("[OperationCommandSink] Cannot dispatch command without OperationBus: %s",
                qPrintable(commandId));
            return;
        }

        // 与旧 Workbench2D::dispatchCommand 同一条路径：先按 MenuActionId 路由，
        // 以便旋转/对齐等参数不被丢弃；无法定位菜单项时回退到 OperationId。
        const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(commandId);
        if (menuId != static_cast<UI::MenuActionId>(0))
        {
            OperationRouting::dispatch(menuId, m_bus, OperationSource::Menu, params);
            return;
        }
        const OperationId operation = CommandCatalog::operationForCommandId(commandId);
        if (operation == OperationId::None)
        {
#if BUILD_UI3D
            if (m_bus3D)
            {
                const OperationId3D op3d = CommandCatalog3D::operationForCommandId(commandId);
                if (op3d != OperationId3D::None && m_bus3D->hasOperation(op3d))
                {
                    runOperation3D(m_bus3D, op3d, OperationSource3D::Menu, params);
                    return;
                }
            }
#endif
            if (tryDispatchImport(commandId, m_importService))
                return;
            APR_WARNF("[OperationCommandSink] Unknown command: %s", qPrintable(commandId));
            return;
        }
        m_bus->run(operation, params, OperationSource::Menu);
    }

    bool OperationCommandSink::isRegistered(const QString& commandId) const
    {
        if (isShellCommand(commandId))
            return true;
        if (CommandCatalog::operationForCommandId(commandId) != OperationId::None)
            return true;
#if BUILD_UI3D
        if (CommandCatalog3D::operationForCommandId(commandId) != OperationId3D::None)
            return true;
#endif
        return false;
    }
}  // namespace Apr
