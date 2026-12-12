/**
 * @file tst3DToolbarProfile.cpp
 * @brief 3D 顶部工具栏 profile 契约回归（S4）。
 *
 * 覆盖：
 *  - commands3D 覆盖 CommandCatalog3D 中声明为 Toolbar 的全部命令；
 *  - 每条命令都能在 3D 目录解析，且不含 2D-only 命令；
 *  - 分隔符不悬空（首尾/连续）；
 *  - 勾选态命令在 profile 中显式 checkable；
 *  - 2D 专属左右工具面板在 profile 中显式限定 ["2D"]。
 */

#include <QtTest/QtTest>

#include <QByteArray>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QStringList>

#include "UI2D/Operation/CommandCatalog.h"
#include "UI3D/Operation/CommandCatalog3D.h"

namespace
{
    constexpr const char* kSeparator = "separator";

    QJsonObject loadProfile()
    {
        QFile file(QString::fromLatin1(APRIL_PROFILE_PATH));
        if (!file.open(QIODevice::ReadOnly))
            return {};
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        return doc.isObject() ? doc.object() : QJsonObject{};
    }

    QJsonObject findPanel(const QJsonArray& panels, const QString& id)
    {
        for (const QJsonValue& value : panels)
        {
            const QJsonObject panel = value.toObject();
            if (panel.value(QStringLiteral("id")).toString() == id)
                return panel;
        }
        return {};
    }

    QStringList commands3DOf(const QJsonObject& panel)
    {
        QStringList commands;
        const QJsonObject props = panel.value(QStringLiteral("props")).toObject();
        for (const QJsonValue& value : props.value(QStringLiteral("commands3D")).toArray())
        {
            if (value.isString())
                commands.append(value.toString());
        }
        return commands;
    }

    void collectCheckableFlags(const QJsonArray& nodes, QHash<QString, bool>& flags)
    {
        for (const QJsonValue& value : nodes)
        {
            const QJsonObject node = value.toObject();
            if (node.value(QStringLiteral("type")).toString() == QStringLiteral("command"))
            {
                const QString id = node.value(QStringLiteral("commandId")).toString();
                // Commands 目录与菜单一样 first-wins；这里复用同一口径。
                if (!id.isEmpty() && !flags.contains(id))
                    flags.insert(id, node.value(QStringLiteral("checkable")).toBool(false));
            }
            const QJsonValue children = node.value(QStringLiteral("children"));
            if (children.isArray())
                collectCheckableFlags(children.toArray(), flags);
        }
    }

    QStringList workbenchesOf(const QJsonObject& panel)
    {
        QStringList workbenches;
        for (const QJsonValue& value : panel.value(QStringLiteral("workbenches")).toArray())
        {
            if (value.isString())
                workbenches.append(value.toString());
        }
        return workbenches;
    }
}  // namespace

class ThreeDToolbarProfileTest final : public QObject
{
    Q_OBJECT

private slots:
    void commandsCoverAllToolbarSurfaces();
    void separatorsAreWellFormed();
    void commandsResolveIn3DCatalogAndExclude2DOnly();
    void toggleCommandsAreCheckable();
    void twoDOnlyToolPanelsStayHiddenIn3D();
};

void ThreeDToolbarProfileTest::commandsCoverAllToolbarSurfaces()
{
    const QJsonObject profile = loadProfile();
    QVERIFY(!profile.isEmpty());

    const QJsonObject toolbar = findPanel(profile.value(QStringLiteral("panels")).toArray(),
        QStringLiteral("editToolbar"));
    QVERIFY2(!toolbar.isEmpty(), "profile must declare the editToolbar panel");

    const QStringList commands = commands3DOf(toolbar);
    QVERIFY2(commands.size() > 3, "3D toolbar must no longer be the fixed three commands");
    QVERIFY2(commands.contains(QStringLiteral("edit.select_all")), "3D toolbar must keep selection commands");
    QVERIFY2(commands.contains(QStringLiteral("edit.transform_translate")), "3D toolbar must expose transform modes");
    QVERIFY2(commands.contains(QStringLiteral("view.wireframe")), "3D toolbar must expose display toggles");
    QVERIFY2(commands.contains(QStringLiteral("file.import_model")), "3D toolbar must expose model import");

    // 目录里声明为 Toolbar 的命令必须全部出现在 profile 中。
    for (const CommandEntry3D& entry : CommandCatalog3D::commands())
    {
        if (!entry.shortcutId || !Cmd::hasSurface(entry.surfaces, CommandSurface3DValues::Toolbar))
            continue;
        const QString id = QString::fromUtf8(entry.shortcutId);
        QVERIFY2(commands.contains(id),
            qPrintable(QStringLiteral("3D toolbar profile is missing Toolbar command: %1").arg(id)));
    }
}

void ThreeDToolbarProfileTest::separatorsAreWellFormed()
{
    const QJsonObject profile = loadProfile();
    const QJsonObject toolbar = findPanel(profile.value(QStringLiteral("panels")).toArray(),
        QStringLiteral("editToolbar"));
    QVERIFY(!toolbar.isEmpty());

    const QStringList commands = commands3DOf(toolbar);
    QVERIFY(!commands.isEmpty());
    QVERIFY2(commands.first() != QLatin1String(kSeparator), "3D toolbar must not start with a separator");
    QVERIFY2(commands.last() != QLatin1String(kSeparator), "3D toolbar must not end with a separator");

    for (int i = 1; i < commands.size(); ++i)
    {
        const bool bothSeparators = commands.at(i - 1) == QLatin1String(kSeparator)
            && commands.at(i) == QLatin1String(kSeparator);
        QVERIFY2(!bothSeparators,
            qPrintable(QStringLiteral("3D toolbar has consecutive separators at index %1").arg(i)));
    }
}

void ThreeDToolbarProfileTest::commandsResolveIn3DCatalogAndExclude2DOnly()
{
    const QJsonObject profile = loadProfile();
    const QJsonObject toolbar = findPanel(profile.value(QStringLiteral("panels")).toArray(),
        QStringLiteral("editToolbar"));
    QVERIFY(!toolbar.isEmpty());

    for (const QString& commandId : commands3DOf(toolbar))
    {
        if (commandId == QLatin1String(kSeparator))
            continue;

#ifndef ENABLE_GEOMODELCORE
        // BUILD_GEOMODELCORE=OFF 的构建里 UI3D 目录不注册 3D 建模命令；
        // profile 仍按产品完整能力声明，规划器会按目录过滤。这里只校验其余命令。
        if (commandId.startsWith(QLatin1String("model.")))
            continue;
#endif

        const CommandEntry3D* entry = CommandCatalog3D::findByOperation(
            CommandCatalog3D::operationForCommandId(commandId));
        QVERIFY2(entry != nullptr && entry->operationId != OperationId3D::None,
            qPrintable(QStringLiteral("3D toolbar command is not in CommandCatalog3D: %1").arg(commandId)));

        // 2D-only 命令（2D 有、3D 没有）不得混入 3D 工具栏。
        const bool is2DOnly = CommandCatalog::operationForCommandId(commandId) != OperationId::None
            && CommandCatalog3D::operationForCommandId(commandId) == OperationId3D::None;
        QVERIFY2(!is2DOnly,
            qPrintable(QStringLiteral("2D-only command leaked into 3D toolbar: %1").arg(commandId)));
    }

    const QStringList commands = commands3DOf(toolbar);
    const QStringList forbidden2DOnly = {
        QStringLiteral("edit.mirror_horizontal"),
        QStringLiteral("edit.mirror_vertical"),
        QStringLiteral("edit.copy"),
        QStringLiteral("edit.paste"),
        QStringLiteral("view.zoom_fit"),
        QStringLiteral("view.layer_manager"),
        QStringLiteral("edit.align_left"),
    };
    for (const QString& commandId : forbidden2DOnly)
        QVERIFY2(!commands.contains(commandId),
            qPrintable(QStringLiteral("2D-only command declared in 3D toolbar: %1").arg(commandId)));
}

void ThreeDToolbarProfileTest::toggleCommandsAreCheckable()
{
    const QJsonObject profile = loadProfile();
    QHash<QString, bool> flags;
    collectCheckableFlags(profile.value(QStringLiteral("menus")).toArray(), flags);

    const QStringList toggleCommands = {
        QStringLiteral("view.wireframe"),
        QStringLiteral("view.grid"),
        QStringLiteral("view.bbox"),
        QStringLiteral("view.floor"),
        QStringLiteral("view.toolpath_xray"),
        QStringLiteral("edit.transform_translate"),
        QStringLiteral("edit.transform_rotate"),
        QStringLiteral("edit.transform_scale"),
    };
    for (const QString& commandId : toggleCommands)
    {
        QVERIFY2(flags.contains(commandId),
            qPrintable(QStringLiteral("toggle command must appear in menus: %1").arg(commandId)));
        QVERIFY2(flags.value(commandId),
            qPrintable(QStringLiteral("toggle command must declare checkable: %1").arg(commandId)));
    }
}

void ThreeDToolbarProfileTest::twoDOnlyToolPanelsStayHiddenIn3D()
{
    const QJsonObject profile = loadProfile();
    const QJsonArray panels = profile.value(QStringLiteral("panels")).toArray();

    for (const QString& panelId : { QStringLiteral("drawTools"), QStringLiteral("layers") })
    {
        const QJsonObject panel = findPanel(panels, panelId);
        QVERIFY2(!panel.isEmpty(), qPrintable(QStringLiteral("missing 2D-only panel: %1").arg(panelId)));
        QCOMPARE(workbenchesOf(panel), QStringList{ QStringLiteral("2D") });
    }
}

QTEST_GUILESS_MAIN(ThreeDToolbarProfileTest)

#include "tst3DToolbarProfile.moc"
