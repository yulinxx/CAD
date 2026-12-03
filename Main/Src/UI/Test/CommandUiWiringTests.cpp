/**
 * @file CommandUiWiringTests.cpp
 * @brief 命令 UI 接线回归测试 — 顶部工具栏 actionId ↔ 命令目录的解析一致性
 *
 * 回归防护：顶部工具栏若用一张手写的 actionId → MenuActionId 映射表，
 * 漏掉六个对齐命令就会让对齐按钮走"回退创建非托管 QAction"分支，
 * enabled 恒为配置默认值 true —— 无论选中几个、是否锁定，对齐按钮始终可点。
 *
 * actionId 统一为 CommandCatalog 的命令 id，由 CommandCatalog::menuIdForCommandId 解析。
 * 本测试锁定这条解析链：ToolBarContext::Default 里的每个 id 都必须解析出有效 MenuActionId，
 * 且对齐命令必须携带"两个及以上且未锁定"的启用规则。
 */

#include <gtest/gtest.h>

#include "UI2D/Operation/CommandActionHub.h"
#include "UI2D/Operation/CommandCatalog.h"
#include "UI2D/Operation/IOperation.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Manager/UnitManager.h"
#include "UI2D/Manager/UnitSelectionMenu.h"
#include "UI2D/DrawTools/ToolManager.h"
#include "UI2D/ViewWidget/ToolInitializer.h"
#include "Engine2D/Core/SceneManager.h"
#include "UI/Menu/MenuActionId.h"
#include "UI/ClientConfig/UiClientConfigBase.h"
#include "UI/ClientConfig/UiConfigLoader.h"
#include "UI/ClientConfig/UiConfigSelfCheck.h"
#include "UI/Widgets/DrawToolBarWidget.h"
#include "RenderWidget.h"

#include "panels/AprilWorkbench.h"
#include "ports/DrawToolSwitchRegistry.h"
#include "ports/ICadViewport.h"

#include "UI/Workbench/WorkbenchMenuManager.h"

#if BUILD_UI3D
    #include "UI3D/Operation/CommandActionHub3D.h"
    #include "UI3D/Operation/CommandCatalog3D.h"
    #include "UI3D/Render3D/RenderWidget3D.h"
#endif

#include <QAction>
#include <QKeySequence>
#include <memory>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QString>
#include <QStringList>
#include <QToolButton>
#include <QVector>

#include <utility>

namespace
{
    /// 与 Workbench2D::createToolbars 中 ToolBarContext::Default 注册的 actionId 列表保持一致
    QStringList defaultContextCommandIds()
    {
        return {
            QStringLiteral("edit.undo"),
            QStringLiteral("edit.redo"),
            QStringLiteral("edit.mirror_horizontal"),
            QStringLiteral("edit.mirror_vertical"),
            QStringLiteral("edit.align_left"),
            QStringLiteral("edit.align_right"),
            QStringLiteral("edit.align_center_h"),
            QStringLiteral("edit.align_top"),
            QStringLiteral("edit.align_bottom"),
            QStringLiteral("edit.align_center_v"),
            QStringLiteral("edit.select_all"),
            QStringLiteral("edit.invert_selection"),
            QStringLiteral("edit.deselect"),
            QStringLiteral("edit.copy"),
            QStringLiteral("edit.paste"),
            QStringLiteral("edit.delete"),
            QStringLiteral("edit.group"),
        };
    }

    // Narrow fake of the customer viewport port. The production workbench and
    // DrawToolSwitchRegistry are compiled into MainTests; only the old rendering
    // viewport is replaced, so the shipped wiring is what runs in these tests.
    class RecordingCadViewport final : public Apr::ICadViewport
    {
    public:
        explicit RecordingCadViewport(QWidget* parent)
            : m_widget(new QWidget(parent))
        {
        }

        QWidget* widget() override { return m_widget; }

        void setPositionCallback(PositionCallback callback) override
        {
            m_positionCallback = std::move(callback);
        }

        void resetView() override {}
        void zoomToSelection() override {}
        bool supportsDrawing() const override { return true; }
        bool supportsMeasure() const override { return true; }
        bool supportsActiveTool() const override { return true; }
        bool setDrawingEnabled(bool) override { return true; }
        bool setMeasureMode(bool) override { return true; }

        bool setActiveTool(const QString& toolName) override
        {
            activeTool = toolName;
            return true;
        }

        void emitPosition(double x, double y)
        {
            if (m_positionCallback)
                m_positionCallback(x, y);
        }

        QString activeTool;

    private:
        QWidget* m_widget = nullptr;
        PositionCallback m_positionCallback;
    };

    class FakeViewportFactory final : public Apr::IViewportFactory
    {
    public:
        std::unique_ptr<Apr::ICadViewport> create2D(QWidget* parent) override
        {
            auto viewport = std::make_unique<RecordingCadViewport>(parent);
            m_viewport = viewport.get();
            return viewport;
        }

        std::unique_ptr<Apr::ICadViewport> create3D(QWidget*) override { return nullptr; }

        RecordingCadViewport* viewport() const { return m_viewport; }

    private:
        RecordingCadViewport* m_viewport = nullptr;
    };
}  // namespace

TEST(CommandUiWiringTest, DefaultToolBarContextIdsAllResolveToMenuActionId)
{
    for (const QString& commandId : defaultContextCommandIds())
    {
        const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(commandId);
        EXPECT_NE(static_cast<int>(menuId), 0)
            << "top toolbar command id cannot be resolved; the button degrades to an unmanaged QAction (enable state no longer synced): " << commandId.toStdString();
    }
}

TEST(CommandUiWiringTest, DefaultToolBarContextIdsAllHaveCatalogEntry)
{
    for (const QString& commandId : defaultContextCommandIds())
    {
        const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(commandId);
        const CommandEntry2D* entry = CommandCatalog::findByMenuId(menuId);
        ASSERT_NE(entry, nullptr) << "command catalog is missing an entry: " << commandId.toStdString();
        EXPECT_TRUE(hasSurface(entry->surfaces, CommandSurface2DValues::TopToolbar))
            << "command does not declare the TopToolbar surface; the toolbar will skip it: " << commandId.toStdString();
    }
}

TEST(CommandUiWiringTest, AlignCommandsRequireUnlockedMultiSelection)
{
    // 用户可见规则：单选时对齐不可用，两个及以上且均未锁定才可用
    const QStringList alignIds = {
        QStringLiteral("edit.align_left"),
        QStringLiteral("edit.align_right"),
        QStringLiteral("edit.align_center_h"),
        QStringLiteral("edit.align_top"),
        QStringLiteral("edit.align_bottom"),
        QStringLiteral("edit.align_center_v"),
    };

    for (const QString& commandId : alignIds)
    {
        const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(commandId);
        const CommandEntry2D* entry = CommandCatalog::findByMenuId(menuId);
        ASSERT_NE(entry, nullptr) << commandId.toStdString();
        EXPECT_EQ(entry->enableRule, Cmd::RequiresUnlockedMultiSelection) << commandId.toStdString();
    }
}

TEST(CommandUiWiringTest, DeleteRequiresUnlockedSelection)
{
    // 用户可见规则：选中且未锁定才允许删除
    const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(QStringLiteral("edit.delete"));
    const CommandEntry2D* entry = CommandCatalog::findByMenuId(menuId);
    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(entry->enableRule, Cmd::RequiresUnlockedSelection);
}

TEST(CommandUiWiringTest, PathModifyCommandsResolveAndRequireTwoUnlocked)
{
    // 修剪/延伸/圆角/倒角都作用于「两个图元」：无参调用时由 CoreOperationRegistry
    // 取当前选中的前两个，因此启用规则必须是「两个且均未锁定」，
    // 否则单选时菜单可点但操作静默返回（用户看到的是"点了没反应"）。
    const QStringList modifyIds = {
        QStringLiteral("edit.trim"),
        QStringLiteral("edit.extend"),
        QStringLiteral("edit.fillet"),
        QStringLiteral("edit.chamfer"),
    };

    for (const QString& commandId : modifyIds)
    {
        // edit.* 前缀才参与启用态刷新：2d.* 会被 menuIdForCommandId 短路成 0
        const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(commandId);
        EXPECT_NE(static_cast<int>(menuId), 0) << commandId.toStdString();

        const CommandEntry2D* entry = CommandCatalog::findByMenuId(menuId);
        ASSERT_NE(entry, nullptr) << commandId.toStdString();
        EXPECT_EQ(entry->enableRule, Cmd::RequiresUnlockedMultiSelection) << commandId.toStdString();
        EXPECT_NE(CommandCatalog::operationForCommandId(commandId), OperationId::None) << commandId.toStdString();
    }
}

TEST(CommandUiWiringTest, LegacyTwoDPrefixAliasesForEditCommandsAreGone)
{
    // 同一功能不留两套命令 id：这批 2d.* 曾与 edit.* 同义（或是 trim/extend/fillet/chamfer
    // 的旧名），已随目录条目改名一并删除。留着会绕过启用态刷新（2d. 前缀短路成 0）。
    const QStringList retiredIds = {
        QStringLiteral("2d.move"),
        QStringLiteral("2d.copy"),
        QStringLiteral("2d.rotate"),
        QStringLiteral("2d.scale"),
        QStringLiteral("2d.mirror"),
        QStringLiteral("2d.delete"),
        QStringLiteral("2d.trim"),
        QStringLiteral("2d.extend"),
        QStringLiteral("2d.fillet"),
        QStringLiteral("2d.chamfer"),
    };

    for (const QString& commandId : retiredIds)
    {
        EXPECT_EQ(CommandCatalog::operationForCommandId(commandId), OperationId::None) << commandId.toStdString();
    }
}

TEST(CommandUiWiringTest, CatalogShortcutIdsResolveBackToOwnMenuId)
{
    // 目录是 actionId 的唯一真值源：凡声明了 shortcutId 的条目，
    // 反向解析必须回到自己的 menuId（防止 precise[] 之类的第二张表产生漂移）
    for (const CommandEntry2D& entry : CommandCatalog::commands())
    {
        if (!entry.shortcutId)
        {
            continue;
        }
        const QString commandId = QString::fromUtf8(entry.shortcutId);
        const UI::MenuActionId resolved = CommandCatalog::menuIdForCommandId(commandId);
        EXPECT_EQ(static_cast<int>(resolved), static_cast<int>(entry.menuId))
            << "shortcutId reverse resolution drift: " << commandId.toStdString();
    }
}

// ---- 菜单栏启用态接线 ----
// 菜单项（config-driven 由 UiLayoutBuilder 建、legacy 由 addMenuAction 建）是独立于
// 命令中枢的 QAction，中枢的 refreshActionStates 触达不到。
// WorkbenchMenuManager::refreshCommandStates 按 property("commandId") →
// menuIdForCommandId → findByMenuId → enableRule 的链路统一刷新，
// 因此这条链路上任一环断裂都会让菜单项恢复"永远可点"。

namespace
{
    /// base.json Edit 菜单中带启用条件的命令，与用户可见规则一一对应
    struct MenuRuleExpectation
    {
        const char* commandId;
        CmdCond expectedRule;
    };

    QVector<MenuRuleExpectation> menuBarEditRuleExpectations()
    {
        return {
            { "edit.undo", Cmd::RequiresUndo },
            { "edit.redo", Cmd::RequiresRedo },
            { "edit.cut", Cmd::RequiresUnlockedSelection },
            { "edit.copy", Cmd::RequiresUnlockedSelection },
            { "edit.paste", Cmd::RequiresClipboard },
            { "edit.paste_text", Cmd::RequiresClipboard },
            { "edit.paste_image", Cmd::RequiresClipboard },
            { "edit.delete", Cmd::RequiresUnlockedSelection },
            { "edit.align_left", Cmd::RequiresUnlockedMultiSelection },
            { "edit.align_right", Cmd::RequiresUnlockedMultiSelection },
            { "edit.align_center_h", Cmd::RequiresUnlockedMultiSelection },
            { "edit.align_top", Cmd::RequiresUnlockedMultiSelection },
            { "edit.align_bottom", Cmd::RequiresUnlockedMultiSelection },
            { "edit.align_center_v", Cmd::RequiresUnlockedMultiSelection },
        };
    }
}  // namespace

TEST(CommandUiWiringTest, MenuBarEditCommandsResolveAndCarryExpectedRules)
{
    for (const MenuRuleExpectation& expectation : menuBarEditRuleExpectations())
    {
        const QString commandId = QString::fromUtf8(expectation.commandId);
        const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(commandId);
        ASSERT_NE(static_cast<int>(menuId), 0)
            << "menu item commandId failed to resolve; menu bar refresh will skip it (restores always enabled): " << commandId.toStdString();

        const CommandEntry2D* entry = CommandCatalog::findByMenuId(menuId);
        ASSERT_NE(entry, nullptr) << commandId.toStdString();
        EXPECT_EQ(entry->enableRule, expectation.expectedRule) << commandId.toStdString();
    }
}

TEST(CommandUiWiringTest, MenuBarEditCommandRulesAreNotAlways)
{
    // refreshCommandStates 对规则为 Always 的条目不写 enabled（避免与全局置灰互相打架）。
    // 因此这些命令一旦被误标成 Always，菜单项会静默恢复"永远可点"且不报错。
    for (const MenuRuleExpectation& expectation : menuBarEditRuleExpectations())
    {
        const QString commandId = QString::fromUtf8(expectation.commandId);
        const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(commandId);
        const CommandEntry2D* entry = CommandCatalog::findByMenuId(menuId);
        ASSERT_NE(entry, nullptr) << commandId.toStdString();
        EXPECT_NE(entry->enableRule, Cmd::Always) << "a rule of Always is skipped by menu bar refresh: " << commandId.toStdString();
    }
}

TEST(CommandUiWiringTest, MenuBarEditCommandsDeclareMenuSurface)
{
    // 菜单栏项与顶部工具栏项共享同一份目录条目；条目必须声明 Menu 暴露面，
    // 否则右键菜单等按 surface 过滤的构建路径会漏掉它，与菜单栏出现不一致。
    for (const MenuRuleExpectation& expectation : menuBarEditRuleExpectations())
    {
        const QString commandId = QString::fromUtf8(expectation.commandId);
        const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(commandId);
        const CommandEntry2D* entry = CommandCatalog::findByMenuId(menuId);
        ASSERT_NE(entry, nullptr) << commandId.toStdString();
        EXPECT_TRUE(hasSurface(entry->surfaces, CommandSurface2DValues::Menu)) << commandId.toStdString();
    }
}

// ---- 单位勾选态联动（View ▸ Unit 的 mm/cm/inch 互斥回填） ----
// WorkbenchMenuManager::refreshConfiguredMenuState 按 UnitManager::displayUnit 经
// UnitSelectionMenu::commandIdForUnit 映射到唯一命令 id 后回填，而不是按「2D 恒勾 mm」硬编码。
// 下面锁定这条映射与「恰好一个勾选」的行为，防止回归成
// 「mm 恒勾、cm/inch 恒不勾」的错勾。

TEST(UnitMenuStateTest, CommandIdForUnitMapsEverySelectableUnitUniquely)
{
    EXPECT_EQ(UnitSelectionMenu::commandIdForUnit(UnitManager::Unit::Millimeter),
        QStringLiteral("view.unit_mm"));
    EXPECT_EQ(UnitSelectionMenu::commandIdForUnit(UnitManager::Unit::Centimeter),
        QStringLiteral("view.unit_cm"));
    EXPECT_EQ(UnitSelectionMenu::commandIdForUnit(UnitManager::Unit::Inch),
        QStringLiteral("view.unit_inch"));

    // 未暴露为菜单项的单位应反查为空，否则 refreshConfiguredMenuState 会勾不中任何一项
    EXPECT_TRUE(UnitSelectionMenu::commandIdForUnit(UnitManager::Unit::Meter).isEmpty());
    EXPECT_TRUE(UnitSelectionMenu::commandIdForUnit(UnitManager::Unit::Mil).isEmpty());
    EXPECT_TRUE(UnitSelectionMenu::commandIdForUnit(UnitManager::Unit::Pixel).isEmpty());
}

TEST(UnitMenuStateTest, PopulateChecksExactlyOneActionMatchingGivenUnit)
{
    using Unit = UnitManager::Unit;
    const QList<Unit> units = { Unit::Millimeter, Unit::Centimeter, Unit::Inch };

    for (const Unit unit : units)
    {
        QMenu menu;
        UnitSelectionMenu::populate(&menu, unit, [](const QString&) {});

        QList<QAction*> unitActions;
        for (QAction* action : menu.actions())
        {
            const QString cmdId = action->property("commandId").toString();
            if (cmdId == QStringLiteral("view.unit_mm") || cmdId == QStringLiteral("view.unit_cm") ||
                cmdId == QStringLiteral("view.unit_inch"))
            {
                unitActions.append(action);
            }
        }
        ASSERT_EQ(unitActions.size(), 3) << "all three unit actions mm/cm/inch must exist";

        const QString expectedCmd = UnitSelectionMenu::commandIdForUnit(unit);
        int checkedCount = 0;
        for (QAction* action : unitActions)
        {
            if (action->isChecked())
            {
                ++checkedCount;
                EXPECT_EQ(action->property("commandId").toString(), expectedCmd)
                    << "the checked unit must match the passed displayUnit";
            }
        }
        EXPECT_EQ(checkedCount, 1) << "exactly one unit must be checked";
    }
}

// ---- 外部构建 QAction 树的启用态应用（配置化菜单栏 / 配置化右键菜单） ----
// 视口右键菜单在客户配置声明了 contextMenus["canvas.2d"] 时走
// UiLayoutBuilder 构建的临时 QAction，不在中枢的动作表里，也不在菜单栏遍历范围内。
// 若不做启用态应用，空选 / 选中锁定图元时右键的 Cut / Copy / Delete / Paste 仍是亮态，
// 与同名工具栏按钮的灰显直接矛盾。

namespace
{
    /// 模拟 UiLayoutBuilder::bindAction / addMenuAction 的产物：只带 commandId 属性的裸 QAction
    QAction* addConfiguredAction(QMenu* menu, const char* commandId)
    {
        QAction* action = menu->addAction(QString::fromUtf8(commandId));
        action->setProperty("commandId", QString::fromUtf8(commandId));
        return action;
    }

    CommandUiSnapshot makeSnapshot(int selectionCount, bool lockedEntity, bool hasClipboard)
    {
        CommandUiSnapshot snapshot;
        snapshot.selectionCount = selectionCount;
        snapshot.hasSelection = selectionCount > 0;
        snapshot.anyLockedEntity = lockedEntity;
        snapshot.hasClipboard = hasClipboard;
        return snapshot;
    }
}  // namespace

TEST(CommandUiWiringTest, ApplySnapshotToMenu_EmptySelectionDisablesEditCommands)
{
    QMenu menu;
    QAction* cut = addConfiguredAction(&menu, "edit.cut");
    QAction* copy = addConfiguredAction(&menu, "edit.copy");
    QAction* del = addConfiguredAction(&menu, "edit.delete");
    QAction* paste = addConfiguredAction(&menu, "edit.paste");

    CommandActionHub::applySnapshotToMenu(&menu, makeSnapshot(0, false, false));

    EXPECT_FALSE(cut->isEnabled());
    EXPECT_FALSE(copy->isEnabled());
    EXPECT_FALSE(del->isEnabled());
    EXPECT_FALSE(paste->isEnabled());
}

TEST(CommandUiWiringTest, ApplySnapshotToMenu_ClipboardOnlyGatesPaste)
{
    QMenu menu;
    QAction* del = addConfiguredAction(&menu, "edit.delete");
    QAction* paste = addConfiguredAction(&menu, "edit.paste");

    // 无选中但剪贴板有内容：Paste 可用，Delete 不可用
    CommandActionHub::applySnapshotToMenu(&menu, makeSnapshot(0, false, true));

    EXPECT_TRUE(paste->isEnabled());
    EXPECT_FALSE(del->isEnabled());
}

TEST(CommandUiWiringTest, ApplySnapshotToMenu_ClipboardGatesPasteTextAndImage)
{
    // 回归背景：edit.paste_text / edit.paste_image 若只在别名表里、没有目录条目，
    // menuIdForCommandId 返回 0，applySnapshotToAction 在 menuId==0 处早退，
    // 两者恒 enabled —— 空剪贴板时仍可点，点了只落一行 WARN。
    QMenu menu;
    QAction* pasteText = addConfiguredAction(&menu, "edit.paste_text");
    QAction* pasteImage = addConfiguredAction(&menu, "edit.paste_image");

    // 剪贴板为空：两项都应灰显
    CommandActionHub::applySnapshotToMenu(&menu, makeSnapshot(0, false, false));
    EXPECT_FALSE(pasteText->isEnabled());
    EXPECT_FALSE(pasteImage->isEnabled());

    // 剪贴板有内容：两项都应可用
    CommandActionHub::applySnapshotToMenu(&menu, makeSnapshot(0, false, true));
    EXPECT_TRUE(pasteText->isEnabled());
    EXPECT_TRUE(pasteImage->isEnabled());
}

TEST(CommandUiWiringTest, ApplySnapshotToMenu_AlignRequiresTwoUnlocked)
{
    QMenu menu;
    QAction* del = addConfiguredAction(&menu, "edit.delete");
    // 对齐在真实配置里位于 Transform/Align 子菜单，这里一并验证递归
    QMenu* alignMenu = menu.addMenu(QStringLiteral("Align"));
    QAction* alignLeft = addConfiguredAction(alignMenu, "edit.align_left");

    // 单选未锁定：删除可用，对齐不可用
    CommandActionHub::applySnapshotToMenu(&menu, makeSnapshot(1, false, false));
    EXPECT_TRUE(del->isEnabled());
    EXPECT_FALSE(alignLeft->isEnabled());

    // 两个未锁定：都可用
    CommandActionHub::applySnapshotToMenu(&menu, makeSnapshot(2, false, false));
    EXPECT_TRUE(del->isEnabled());
    EXPECT_TRUE(alignLeft->isEnabled());

    // 两个但含锁定图元：都不可用
    CommandActionHub::applySnapshotToMenu(&menu, makeSnapshot(2, true, false));
    EXPECT_FALSE(del->isEnabled());
    EXPECT_FALSE(alignLeft->isEnabled());
}

TEST(CommandUiWiringTest, ApplySnapshotToMenu_KeepsUnavailableCommandsDisabled)
{
    // 命令未注册 → UiLayoutBuilder::bindAction 构建期永久禁用并打 commandUnavailable。
    // 这是"功能没实现"，快照即便满足条件也不得把它点亮。
    QMenu menu;
    QAction* del = addConfiguredAction(&menu, "edit.delete");
    del->setEnabled(false);
    del->setProperty("commandUnavailable", true);

    CommandActionHub::applySnapshotToMenu(&menu, makeSnapshot(1, false, false));

    EXPECT_FALSE(del->isEnabled());
}

TEST(CommandUiWiringTest, ApplySnapshotToMenu_LeavesUnrelatedActionsUntouched)
{
    QMenu menu;
    // 无 commandId（分隔符替代项 / 纯 UI 项）与解析不到目录条目的 id 都应原样保留
    QAction* plain = menu.addAction(QStringLiteral("No command id"));
    QAction* unknown = addConfiguredAction(&menu, "totally.unknown.command");
    QAction* directOp = addConfiguredAction(&menu, "2d.draw_line");  // 2d.* 前缀由目录显式返回 0

    CommandActionHub::applySnapshotToMenu(&menu, makeSnapshot(0, false, false));

    EXPECT_TRUE(plain->isEnabled());
    EXPECT_TRUE(unknown->isEnabled());
    EXPECT_TRUE(directOp->isEnabled());
}

#if BUILD_UI3D

// ---- 2D / 3D 工作台切换 — 启用态不得残留、不得串台 ----
// 1) 切换工作台时若 WorkbenchMenuManager::m_workbench 未同步（WorkbenchWindow 只换了
//    m_workbench），菜单派发目标、commandAvailable 判定、workbenchKind 过滤会全部停留在
//    上一个工作台上，3D 下点菜单会走 2D 操作总线。triggerWorkbench 通过 setWorkbench 修正。
// 2) 3D 的配置化菜单栏需要启用态刷新（与 2D 侧的 refreshCommandStates 同等），
//    否则空选时 Delete / 布尔运算仍是亮态。
//    CommandActionHub3D::applySnapshotTo* + refreshCommandStates3D 负责覆盖。
// 两条链路共用 property("commandId") → 各自目录 → enableRule 的结构，因此
// "同一 id 在对侧目录解析不到"是防串台的关键数据契约：一个 3D 快照打到 2D 菜单树上
// 只能是 no-op，绝不能把 2D 项点亮或点灭。

namespace
{
    CommandUiSnapshot3D makeSnapshot3D(int selectionCount, bool lockedEntity)
    {
        CommandUiSnapshot3D snapshot;
        snapshot.selectionCount = selectionCount;
        snapshot.hasSelection = selectionCount > 0;
        snapshot.anyLockedEntity = lockedEntity;
        return snapshot;
    }
}  // namespace

TEST(CommandUiWiringTest, Switch3D_ApplySnapshotToMenuGatesEditCommandsBySelection)
{
    // 只用无条件编译的 3D 命令：model.boolean_* / file.export_step 等挂在
    // ENABLE_GEOMODELCORE / GMC_ENABLE_STEP_IO 下，关掉时目录里没有条目，
    // 应用器会按"解析不到就不管"跳过 —— 那是正确行为，不该拿来断言灰显。
    QMenu menu;
    QAction* del = addConfiguredAction(&menu, "edit.delete");
    QAction* clearSel = addConfiguredAction(&menu, "edit.clear_selection");
    QMenu* transformMenu = menu.addMenu(QStringLiteral("Transform"));
    QAction* translate = addConfiguredAction(transformMenu, "edit.transform_translate");

    CommandActionHub3D::applySnapshotToMenu(&menu, makeSnapshot3D(0, false));
    EXPECT_FALSE(del->isEnabled());
    EXPECT_FALSE(clearSel->isEnabled());
    EXPECT_FALSE(translate->isEnabled());

    CommandActionHub3D::applySnapshotToMenu(&menu, makeSnapshot3D(2, false));
    EXPECT_TRUE(del->isEnabled());
    EXPECT_TRUE(clearSel->isEnabled());
    EXPECT_TRUE(translate->isEnabled());

    // 锁定态只拦 RequiresUnlockedSelection，不影响 RequiresSelection
    CommandActionHub3D::applySnapshotToMenu(&menu, makeSnapshot3D(2, true));
    EXPECT_FALSE(del->isEnabled());
    EXPECT_FALSE(translate->isEnabled());
    EXPECT_TRUE(clearSel->isEnabled());
}

TEST(CommandUiWiringTest, Switch_TwoDimensionalOnlyCommandsDoNotResolveIn3DCatalog)
{
    // 2D 独有命令在 3D 目录里必须解析落空，否则 3D 快照会去改 2D 菜单项的启用态
    const QStringList twoDOnlyIds = {
        QStringLiteral("edit.align_left"),
        QStringLiteral("edit.align_center_v"),
        QStringLiteral("edit.group"),
        QStringLiteral("edit.mirror_horizontal"),
    };
    for (const QString& commandId : twoDOnlyIds)
    {
        EXPECT_EQ(CommandCatalog3D::operationForCommandId(commandId), OperationId3D::None)
            << "a 2D command resolved in the 3D catalog; after switching the two sides overwrite each other's enable state: " << commandId.toStdString();
    }
}

TEST(CommandUiWiringTest, Switch_ThreeDimensionalOnlyCommandsDoNotResolveIn2DCatalog)
{
    const QStringList threeDOnlyIds = {
        QStringLiteral("model.boolean_fuse"),
        QStringLiteral("model.split_half_x"),
        QStringLiteral("file.export_stl"),
        QStringLiteral("algo.relief_engraving_mesh"),
    };
    for (const QString& commandId : threeDOnlyIds)
    {
        EXPECT_EQ(static_cast<int>(CommandCatalog::menuIdForCommandId(commandId)), 0)
            << "a 3D command resolved in the 2D catalog; after switching the two sides overwrite each other's enable state: " << commandId.toStdString();
    }
}

TEST(CommandUiWiringTest, Switch_CrossWorkbenchSnapshotIsNoOpOnForeignMenu)
{
    // 行为侧对应上面两条数据契约：3D 快照打到 2D 菜单树 / 2D 快照打到 3D 菜单树都必须是 no-op。
    // 先置成 false，再用对侧快照刷新 —— 若被误认领，会被"满足条件"点亮。
    QMenu twoDMenu;
    QAction* alignLeft = addConfiguredAction(&twoDMenu, "edit.align_left");
    alignLeft->setEnabled(false);
    CommandActionHub3D::applySnapshotToMenu(&twoDMenu, makeSnapshot3D(2, false));
    EXPECT_FALSE(alignLeft->isEnabled());

    QMenu threeDMenu;
    QAction* translate = addConfiguredAction(&threeDMenu, "edit.transform_translate");
    translate->setEnabled(false);
    CommandActionHub::applySnapshotToMenu(&threeDMenu, makeSnapshot(2, false, true));
    EXPECT_FALSE(translate->isEnabled());
}

TEST(CommandUiWiringTest, Switch_SharedCommandIdsCarrySameRuleInBothCatalogs)
{
    // undo / redo / delete 在两个目录里都有条目。规则若不一致，同一份选择状态下
    // 切换工作台会看到自相矛盾的灰显（例如 2D 灰、3D 亮）。
    const QStringList sharedIds = {
        QStringLiteral("edit.undo"),
        QStringLiteral("edit.redo"),
        QStringLiteral("edit.delete"),
    };
    for (const QString& commandId : sharedIds)
    {
        const CommandEntry2D* entry2D = CommandCatalog::findByMenuId(CommandCatalog::menuIdForCommandId(commandId));
        const CommandEntry3D* entry3D =
            CommandCatalog3D::findByOperation(CommandCatalog3D::operationForCommandId(commandId));
        ASSERT_NE(entry2D, nullptr) << commandId.toStdString();
        ASSERT_NE(entry3D, nullptr) << commandId.toStdString();
        EXPECT_EQ(static_cast<int>(entry2D->enableRule), static_cast<int>(entry3D->enableRule))
            << "enable rules differ between the two sides for the same command name: " << commandId.toStdString();
    }
}

#endif  // BUILD_UI3D

// ---- 契约校验：客户 JSON 里出现的每个 commandId，都必须能在其所属工作台的命令目录里解析。 ----
// 解析不出来的后果不是报错而是静默失效：UiLayoutBuilder::bindAction 不会接 lambda
// （见 isCommandRegistered 门控），按钮/菜单项照常显示但永久点不动。
// 这里把它变成编译后必跑的断言。
namespace
{
    /// 一条待校验的配置引用：命令 id + 定位路径 + 生效工作台
    ///
    /// 结构与遍历都取自产品代码（UiConfigSelfCheck）：启动自检与本测试必须用同一份
    /// 遍历，否则"测试过了但运行期自检漏报"这种偏差会重新长出来。
    using ConfigCommandRef = UiConfigCommandRef;

    /// 收集一份配置里全部命令引用（菜单 + 工具栏 + 右键菜单 + 快捷键）
    QVector<ConfigCommandRef> collectAllCommandRefs(const UiConfigData& config)
    {
        return UiConfigSelfCheck::collectCommandRefs(config);
    }

    bool resolvableIn2D(const QString& commandId)
    {
        return CommandCatalog::operationForCommandId(commandId) != OperationId::None;
    }

    bool resolvableIn3D(const QString& commandId)
    {
#if BUILD_UI3D
        return CommandCatalog3D::operationForCommandId(commandId) != OperationId3D::None;
#else
        Q_UNUSED(commandId);
        return true;  // 未编译 3D 时无法校验，视为通过
#endif
    }

    /// 3D 目录里被 ENABLE_GEOMODELCORE 编译门控的命令。
    /// JSON 是编译无关的，始终声明这些项；关掉 OCCT 时它们从目录里消失属于预期，
    /// 不是接线漏洞。判据跟着同一个宏走，不额外维护开关。
    bool gatedOutOf3DCatalog(const QString& commandId)
    {
#if BUILD_UI3D && !defined(ENABLE_GEOMODELCORE)
        static const QStringList kGeoModelOnly = {
            QStringLiteral("file.import_step"),
            QStringLiteral("file.export_step"),
            QStringLiteral("file.open_step"),
            QStringLiteral("file.save_brep_step"),
            QStringLiteral("file.save_brep_step_as"),
            QStringLiteral("model.make_box"),
            QStringLiteral("model.make_sphere"),
            QStringLiteral("model.make_cylinder"),
            QStringLiteral("model.boolean_fuse"),
            QStringLiteral("model.boolean_cut"),
            QStringLiteral("model.split_half_x"),
            QStringLiteral("model.split_half_y"),
            QStringLiteral("model.split_half_z"),
            QStringLiteral("model.split_by_pick_plane"),
        };

        return kGeoModelOnly.contains(commandId);
#else
        Q_UNUSED(commandId);
        return false;
#endif
    }

    /// 返回该引用未满足契约的原因；满足则返回空串
    QString contractViolation(const ConfigCommandRef& ref)
    {
        // 窗口级命令（工作台切换 / 主题 / 语言）刻意不进命令目录，由 MenuDispatcher 短路，
        // 判定复用 WorkbenchMenuManager 的同一个谓词，避免测试里再抄一份名单。
        if (WorkbenchMenuManager::isWindowLevelCommand(ref.commandId))
        {
            return QString();
        }

        const bool wants2D = ref.workbenches.isEmpty() || ref.workbenches.contains(QLatin1String("2D"));
        const bool wants3D = ref.workbenches.isEmpty() || ref.workbenches.contains(QLatin1String("3D"));

        if (ref.workbenches.isEmpty())
        {
            // 未声明工作台：至少一侧能解析即可（快捷键节与 global 工具栏走这条）
            return (resolvableIn2D(ref.commandId) || resolvableIn3D(ref.commandId))
                ? QString()
                : QStringLiteral("Cannot resolve in either catalog");
        }

        QStringList missing;
        if (wants2D && !resolvableIn2D(ref.commandId))
        {
            missing << QStringLiteral("CommandCatalog(2D)");
        }
        if (wants3D && !resolvableIn3D(ref.commandId) && !gatedOutOf3DCatalog(ref.commandId))
        {
            missing << QStringLiteral("CommandCatalog3D");
        }
        return missing.isEmpty() ? QString() : QStringLiteral("Cannot resolve: ") + missing.join(QLatin1String(", "));
    }

    /// 客户配置资源路径列表（configs.qrc 已把它们编进测试二进制）
    QStringList allClientConfigPaths()
    {
        return {
            QStringLiteral(":/configs/base.json"),
            QStringLiteral(":/configs/april.json"),
            QStringLiteral(":/configs/client_a.json"),
            QStringLiteral(":/configs/client_b.json"),
        };
    }
}  // namespace

TEST(CommandConfigContractTest, EveryConfiguredCommandIdResolvesInItsWorkbenchCatalog)
{
    QStringList violations;
    int checked = 0;

    for (const QString& path : allClientConfigPaths())
    {
        UiConfigLoader loader(path);
        auto config = loader.load();
        ASSERT_TRUE(config.has_value()) << path.toStdString() << ": " << loader.lastError().toStdString();

        for (const ConfigCommandRef& ref : collectAllCommandRefs(*config))
        {
            ++checked;
            const QString reason = contractViolation(ref);
            if (!reason.isEmpty())
            {
                violations << QStringLiteral("%1  %2  [%3]  %4")
                                  .arg(config->meta.clientId,
                                      ref.commandId,
                                      ref.workbenches.isEmpty() ? QStringLiteral("-")
                                                                : ref.workbenches.join(QLatin1Char('|')),
                                      reason) +
                        QStringLiteral("  @ ") + ref.path;
            }
        }
    }

    EXPECT_GT(checked, 0) << "no command references were collected; traversal logic or config loading is broken";
    EXPECT_TRUE(violations.isEmpty()) << "the following config items have an unresolvable commandId; their buttons will be permanently dead (" << violations.size()
                                      << " total):\n"
                                      << violations.join(QLatin1Char('\n')).toStdString();
}

TEST(CommandConfigContractTest, NoConfiguredShortcutBindsBareEscape)
{
    // 2D 侧 Esc 由 Workbench2D 的窗口级 QShortcut 独占（取消当前选择）。
    // 配置再声明裸 Esc 会在 buildShortcuts 里生成第二个 ApplicationShortcut 接收者，
    // Qt 判 ambiguous 后两边都不触发 —— Esc 取消选择静默失效。
    // 约束来源：base.json 的 _shortcutsNote 硬约束 1)。
    const QKeySequence bareEscape(Qt::Key_Escape);

    for (const QString& path : allClientConfigPaths())
    {
        UiConfigLoader loader(path);
        auto config = loader.load();
        ASSERT_TRUE(config.has_value()) << path.toStdString();

        for (const ShortcutDef& sc : config->shortcuts)
        {
            const QKeySequence sequence(sc.keySequence);
            EXPECT_TRUE(sequence.isEmpty() || sequence != bareEscape)
                << path.toStdString() << ": command '" << sc.commandId.toStdString()
                << "' binds a bare Esc, which conflicts with the window-level Esc (cancel selection): '" << sc.keySequence.toStdString() << "'";
        }
    }
}

// ---- 配置可信性自检（CMake 开关 / JSON / License 三侧交叉） ----

TEST(UiConfigSelfCheckTest, UnknownCommandIdIsReportedAsUnresolved)
{
    UiConfigData config;
    MenuDef menu;
    menu.id = QStringLiteral("edit");
    menu.workbenches = { QStringLiteral("2D") };

    MenuActionDef bogus;
    bogus.id = QStringLiteral("edit.does_not_exist");
    bogus.commandId = QStringLiteral("edit.does_not_exist");
    menu.items.push_back(bogus);
    config.menus.push_back(menu);

    const UiConfigSelfCheckReport report = UiConfigSelfCheck::run(config);

    EXPECT_EQ(report.checkedCommandCount, 1);
    ASSERT_EQ(report.unresolvedCommands.size(), 1);
    // 报告必须带上定位路径：只报命令名的话还得人工翻 JSON 找它在哪
    EXPECT_TRUE(report.unresolvedCommands[0].contains(QStringLiteral("menus/edit/edit.does_not_exist")))
        << report.unresolvedCommands[0].toStdString();
    EXPECT_TRUE(report.hasBlockingIssue());
}

TEST(UiConfigSelfCheckTest, ShippedConfigsPassTheSelfCheck)
{
    for (const QString& path : allClientConfigPaths())
    {
        UiConfigLoader loader(path);
        auto config = loader.load();
        ASSERT_TRUE(config.has_value()) << path.toStdString();

        const UiConfigSelfCheckReport report = UiConfigSelfCheck::run(*config);
        EXPECT_TRUE(report.unresolvedCommands.isEmpty())
            << path.toStdString() << ":\n"
            << report.unresolvedCommands.join(QLatin1Char('\n')).toStdString();
        // 授权放行却没编译进来的功能是最严重的一类：等于"卖了不存在的功能"
        EXPECT_TRUE(report.licensedButNotCompiled.isEmpty())
            << path.toStdString() << ":\n"
            << report.licensedButNotCompiled.join(QLatin1Char('\n')).toStdString();
    }
}

TEST(UiConfigSelfCheckTest, EveryFeatureUsedInConfigsHasABuildSwitchMapping)
{
    QStringList unmapped;
    for (const QString& path : allClientConfigPaths())
    {
        UiConfigLoader loader(path);
        auto config = loader.load();
        ASSERT_TRUE(config.has_value()) << path.toStdString();

        for (const UiConfigFeatureRef& ref : UiConfigSelfCheck::collectFeatureRefs(*config))
        {
            bool known = false;
            UiConfigSelfCheck::isFeatureCompiledIn(ref.featureId, known);
            if (!known)
            {
                unmapped << QStringLiteral("%1 @ %2 (%3)").arg(ref.featureId, ref.path, path);
            }
        }
    }

    // 没有映射的 feature 自检对它完全无感：授权放行但模块没编译时不会有任何提示。
    // 新增授权功能时必须同步 UiConfigSelfCheck::isFeatureCompiledIn 里的对应表。
    EXPECT_TRUE(unmapped.isEmpty()) << "the following features are referenced in JSON but have no compile-switch mapping registered:\n"
                                    << unmapped.join(QLatin1Char('\n')).toStdString();
}

// ---- 左侧绘图工具栏 ↔ 命令中枢 ----
// 背景（回归防护）：左侧栏若自建 QToolButton、自己解析 toolName → OperationId、
// 自己记 activeTool，绘图工具就会有两套并存的派发与状态方案。
// 它只应作为中枢 QAction 的展示壳，以下测试锁定这条唯一路径。

namespace
{
    /// 与 Workbench2D::buildDrawToolActions 一致的取值口径：目录顺序 + LeftToolbar 面。
    QVector<const CommandEntry2D*> leftToolbarEntries()
    {
        QVector<const CommandEntry2D*> entries;
        for (const CommandEntry2D& entry : CommandCatalog::commands())
        {
            if (hasSurface(entry.surfaces, CommandSurface2DValues::LeftToolbar) && entry.toolName)
            {
                entries.append(&entry);
            }
        }
        return entries;
    }

    QVector<QAction*> leftToolbarActions(const CommandActionHub& hub)
    {
        QVector<QAction*> actions;
        for (const CommandEntry2D* entry : leftToolbarEntries())
        {
            actions.append(hub.toolAction(QString::fromUtf8(entry->toolName)));
        }
        return actions;
    }
}  // namespace

TEST(DrawToolBarWidgetTest, ButtonsAreShellsOfHubToolActions)
{
    QMainWindow window;
    CommandActionHub hub;
    hub.setMainWindow(&window);
    hub.rebuildToolActions();

    const QVector<QAction*> actions = leftToolbarActions(hub);
    ASSERT_FALSE(actions.isEmpty());
    for (QAction* action : actions)
    {
        ASSERT_NE(action, nullptr) << "catalog declares the LeftToolbar surface, but the hub built no matching action";
    }

    DrawToolBarWidget widget;
    widget.setToolActions(actions);

    const QList<QToolButton*> buttons = widget.findChildren<QToolButton*>();
    ASSERT_EQ(buttons.size(), actions.size());
    for (int i = 0; i < buttons.size(); ++i)
    {
        // 按钮不持有自己的状态：图标/文案/勾选/启用全部来自 defaultAction
        EXPECT_EQ(buttons[i]->defaultAction(), actions[i]);
    }
}

TEST(DrawToolBarWidgetTest, ButtonClickTriggersHubActionAndReportsLeftToolbarSource)
{
    QMainWindow window;
    CommandActionHub hub;
    hub.setMainWindow(&window);
    hub.rebuildToolActions();

    QAction* lineAction = hub.toolAction(QStringLiteral("LineTool"));
    ASSERT_NE(lineAction, nullptr);

    DrawToolBarWidget widget;
    widget.setToolActions({ lineAction });

    const QList<QToolButton*> buttons = widget.findChildren<QToolButton*>();
    ASSERT_EQ(buttons.size(), 1);

    int triggered = 0;
    QObject::connect(lineAction, &QAction::triggered, [&triggered]() {
        ++triggered;
    });
    buttons[0]->click();

    EXPECT_EQ(triggered, 1) << "clicking the button must trigger the hub QAction, not the presentation layer's own dispatch";
    // 来源判定不能依赖宿主 objectName：按钮的关联对象是按钮本身，
    // 靠名字匹配会落到 Shortcut，日志与"按来源分流"的行为都会错。
    EXPECT_EQ(hub.detectOperationSource(lineAction), OperationSource::LeftToolbar);
}

TEST(DrawToolBarWidgetTest, ActiveToolActionStaysExclusive)
{
    QMainWindow window;
    CommandActionHub hub;
    hub.setMainWindow(&window);
    hub.rebuildToolActions();

    const auto checkedCount = [&hub]() {
        int count = 0;
        for (QAction* action : leftToolbarActions(hub))
        {
            if (action && action->isChecked())
            {
                ++count;
            }
        }
        return count;
    };

    hub.setActiveToolAction(QStringLiteral("LineTool"));
    EXPECT_EQ(checkedCount(), 1);
    EXPECT_TRUE(hub.toolAction(QStringLiteral("LineTool"))->isChecked());

    // 视口侧再切一次（Esc 回到选择工具的场景）：上一个必须自动落下
    hub.setActiveToolAction(QStringLiteral("SelectTool"));
    EXPECT_EQ(checkedCount(), 1);
    EXPECT_TRUE(hub.toolAction(QStringLiteral("SelectTool"))->isChecked());
    EXPECT_FALSE(hub.toolAction(QStringLiteral("LineTool"))->isChecked());
}

TEST(DrawToolBarWidgetTest, ToolActionsCarryCatalogCommandId)
{
    QMainWindow window;
    CommandActionHub hub;
    hub.setMainWindow(&window);
    hub.rebuildToolActions();

    for (const CommandEntry2D* entry : leftToolbarEntries())
    {
        QAction* action = hub.toolAction(QString::fromUtf8(entry->toolName));
        ASSERT_NE(action, nullptr) << entry->toolName;
        ASSERT_NE(entry->shortcutId, nullptr) << entry->toolName;
        // commandId 是跨入口的统一标识：快照刷新、日志、配置契约测试都靠它认人
        EXPECT_EQ(action->property("commandId").toString(), QString::fromUtf8(entry->shortcutId));
    }
}

TEST(DrawToolBarWidgetTest, LeftToolbarEntriesResolveToRegisteredTools)
{
    // 背景（回归防护）：左侧栏只展示目录里带 LeftToolbar 面的条目，点击后经 OperationBus
    // 转到 ToolManager::setActiveTool(toolName)。toolName 与已注册工具对不上时，ToolManager
    // 只打一行 "Unknown tool" 警告——按钮照常显示、点击无任何反应，从现象完全看不出根因。
    // 这里把「目录声明」与 ToolInitializer 的「工具注册」钉在一起：
    // 只在 kCommands 里加条目、忘了注册同名工具（或拼错名字）会直接红。
    ToolManager tm;
    ToolInitializer::registerAllTools(tm);

    // registerTool 只登记工厂，initializeTools 才把工具真正 new 出来（且 ctx.sceneContext
    // 为空时会直接 return），所以这里给一个裸 SceneManager，让全部工具实体化后再查。
    Eg::SceneManager scene;
    ToolContext2D ctx;
    ctx.sceneContext = &scene;
    tm.initializeTools(ctx);
    ASSERT_TRUE(tm.isInitialized());

    const QVector<const CommandEntry2D*> entries = leftToolbarEntries();
    ASSERT_FALSE(entries.isEmpty());

    for (const CommandEntry2D* entry : entries)
    {
        ASSERT_NE(entry->toolName, nullptr) << "LeftToolbar entries must declare toolName, otherwise they are silently skipped";
        EXPECT_NE(entry->operationId, OperationId::None) << entry->toolName;

        const QString toolName = QString::fromUtf8(entry->toolName);
        EXPECT_TRUE(tm.getTool(toolName) != nullptr)
            << "catalog declares the LeftToolbar surface, but ToolInitializer registered no tool with that name: " << toolName.toStdString();
    }
}

// Production wiring: the customer status bar registers one sink on AprilWorkbench;
// the workbench must install it on the viewport created later (and after each rebuild).
TEST(AprilWorkbenchWiringTest, PositionSinkReachesCurrentViewport)
{
    Apr::AprilWorkbench workbench;
    FakeViewportFactory factory;
    workbench.setViewportFactory(&factory);

    int calls = 0;
    double lastX = 0.0;
    double lastY = 0.0;
    workbench.setPositionSink([&](double x, double y) {
        ++calls;
        lastX = x;
        lastY = y;
    });

    ASSERT_NE(workbench.createCenterView(nullptr), nullptr);
    ASSERT_NE(factory.viewport(), nullptr);

    factory.viewport()->emitPosition(12.5, 34.5);
    EXPECT_EQ(calls, 1);
    EXPECT_DOUBLE_EQ(lastX, 12.5);
    EXPECT_DOUBLE_EQ(lastY, 34.5);
}

// Production wiring: the shipped DrawToolSwitchRegistry must bridge every left
// toolbar OperationId to the active viewport's setActiveTool(toolName) port.
TEST(DrawToolBarWidgetTest, ProductionRegistryActivatesViewportTool)
{
    Apr::AprilWorkbench workbench;
    FakeViewportFactory factory;
    workbench.setViewportFactory(&factory);
    ASSERT_NE(workbench.createCenterView(nullptr), nullptr);
    ASSERT_NE(factory.viewport(), nullptr);

    OperationBus bus;
    Apr::DrawToolSwitchRegistry registry;
    registry.setBus(&bus);
    registry.setWorkbench(&workbench);
    registry.registerAll();

    for (const CommandEntry2D* entry : leftToolbarEntries())
    {
        ASSERT_NE(entry, nullptr);
        ASSERT_NE(entry->toolName, nullptr);
        const QString toolName = QString::fromUtf8(entry->toolName);
        EXPECT_TRUE(bus.run(entry->operationId, {}, OperationSource::LeftToolbar).success)
            << "left toolbar operation failed: " << toolName.toStdString();
        EXPECT_EQ(factory.viewport()->activeTool.toStdString(), toolName.toStdString())
            << "production registry did not activate the catalog tool: " << toolName.toStdString();
    }
}

TEST(CommandCatalogTest, BitmapAliasesResolveToMenuIds)
{
    // 回归防护：别名表里登记了命令、目录里却没有对应条目时，menuIdForCommandId 返回 0，
    // 菜单构建与右键刷新会静默跳过该命令（与 Edit_PasteText / Edit_PasteImage 同类隐患）。
    const QStringList aliasIds = {
        QStringLiteral("algo.bitmap_process"),
        QStringLiteral("algo.vectorize_bitmap"),
    };
    for (const QString& id : aliasIds)
    {
        EXPECT_NE(static_cast<int>(CommandCatalog::menuIdForCommandId(id)), 0)
            << "command id has no catalog entry: " << id.toStdString();
        EXPECT_NE(CommandCatalog::operationForCommandId(id), OperationId::None)
            << "command id has no alias registered: " << id.toStdString();
    }
    EXPECT_NE(static_cast<int>(CommandCatalog::menuIdForCommandId(QStringLiteral("algo.bitmap_process"))),
              static_cast<int>(CommandCatalog::menuIdForCommandId(QStringLiteral("algo.vectorize_bitmap"))))
        << "the two bitmap commands must not share the same MenuActionId";
}

#if BUILD_UI3D

// ---- 刀路穿透（X-ray）显示 — 命令目录与视口开关契约 ----
// 回归防护：穿透只是「换一条不测深的提交管线」，不能顺手改掉默认值 ——
// 默认必须是关闭，否则所有既有视图（含截图/出图）的遮挡关系都会变。
TEST(CommandUiWiringTest, ToolpathXrayCommandIsRegisteredAsCheckable)
{
    EXPECT_EQ(CommandCatalog3D::operationForCommandId(QStringLiteral("view.toolpath_xray")),
              OperationId3D::View_ToolpathXray);

    const CommandEntry3D* entry = CommandCatalog3D::findByOperation(OperationId3D::View_ToolpathXray);
    ASSERT_NE(entry, nullptr) << "without a catalog entry the menu item is silently skipped; the xray toggle is missing from both context and menu bars";
    EXPECT_TRUE(entry->checkable);
    EXPECT_EQ(CommandCatalog3D::operationForMenu(UI3D::MenuActionId3D::View_ToolpathXray),
              OperationId3D::View_ToolpathXray);
}

TEST(CommandUiWiringTest, ToolpathXrayDefaultsOffAndShowsStateBadge)
{
    RenderWidget3D widget;

    // 默认关闭：与既有「被模型遮挡」的语义保持一致
    EXPECT_FALSE(widget.isToolpathXrayEnabled());
    EXPECT_EQ(widget.findChild<QLabel*>(QStringLiteral("toolpathXrayBadge")), nullptr)
        << "no badge should be created while disabled";

    widget.setToolpathXrayEnabled(true);
    EXPECT_TRUE(widget.isToolpathXrayEnabled());

    // 开启时必须有明确的状态提示，避免把穿透看到的隐藏段当成完整路径
    auto* badge = widget.findChild<QLabel*>(QStringLiteral("toolpathXrayBadge"));
    ASSERT_NE(badge, nullptr);
    EXPECT_FALSE(badge->isHidden());
    EXPECT_TRUE(badge->text().contains(QStringLiteral("X-RAY")));
    // 提示不能抢鼠标，否则视口左下的框选/平移会被它吃掉
    EXPECT_TRUE(badge->testAttribute(Qt::WA_TransparentForMouseEvents));

    widget.setToolpathXrayEnabled(false);
    EXPECT_FALSE(widget.isToolpathXrayEnabled());
    EXPECT_TRUE(badge->isHidden());
}

TEST(CommandUiWiringTest, RenderErrorBadgeShowsReasonAndClears3D)
{
    RenderWidget3D widget;

    // 正常状态：不创建角标，也不占用任何可见面积
    EXPECT_TRUE(widget.renderError().isEmpty());
    EXPECT_EQ(widget.findChild<QLabel*>(QStringLiteral("renderErrorBadge")), nullptr)
        << "no error badge should be created without a failure";

    // 失败必须可感知：文本直接带原因，而不是留一块与空场景无法区分的背景
    widget.reportRenderError(QStringLiteral("frame acquisition failed (device lost)"));
    EXPECT_EQ(widget.renderError(), QStringLiteral("frame acquisition failed (device lost)"));
    auto* badge = widget.findChild<QLabel*>(QStringLiteral("renderErrorBadge"));
    ASSERT_NE(badge, nullptr);
    EXPECT_FALSE(badge->isHidden());
    EXPECT_TRUE(badge->text().startsWith(QStringLiteral("Render error:")));
    EXPECT_TRUE(badge->text().contains(QStringLiteral("frame acquisition failed (device lost)")));
    // 角标只做提示，不能吃掉视口的框选/平移
    EXPECT_TRUE(badge->testAttribute(Qt::WA_TransparentForMouseEvents));

    // 恢复后必须撤掉提示，否则用户会以为画面仍然不可用
    widget.clearRenderError();
    EXPECT_TRUE(widget.renderError().isEmpty());
    EXPECT_TRUE(badge->isHidden());
}

#endif  // BUILD_UI3D

TEST(CommandUiWiringTest, RenderErrorBadgeShowsReasonAndClears2D)
{
    RenderWidget widget;

    // 正常状态：不创建角标，也不占用任何可见面积
    EXPECT_TRUE(widget.renderError().isEmpty());
    EXPECT_EQ(widget.findChild<QLabel*>(QStringLiteral("renderErrorBadge")), nullptr)
        << "no error badge should be created without a failure";

    // 失败必须可感知：文本直接带原因，而不是留一块与空图纸无法区分的白底
    widget.reportRenderError(QStringLiteral("renderer initialization failed (see application log)"));
    EXPECT_EQ(widget.renderError(), QStringLiteral("renderer initialization failed (see application log)"));
    auto* badge = widget.findChild<QLabel*>(QStringLiteral("renderErrorBadge"));
    ASSERT_NE(badge, nullptr);
    EXPECT_FALSE(badge->isHidden());
    EXPECT_TRUE(badge->text().startsWith(QStringLiteral("Render error:")));
    EXPECT_TRUE(badge->text().contains(QStringLiteral("renderer initialization failed")));
    // 角标只做提示，不能吃掉视口的框选/平移
    EXPECT_TRUE(badge->testAttribute(Qt::WA_TransparentForMouseEvents));

    // 恢复后必须撤掉提示，否则用户会以为画面仍然不可用
    widget.clearRenderError();
    EXPECT_TRUE(widget.renderError().isEmpty());
    EXPECT_TRUE(badge->isHidden());
}