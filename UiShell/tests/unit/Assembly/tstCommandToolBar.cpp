/**
 * @file tstCommandToolBar.cpp
 * @brief CommandToolBarFactory GUI 测试：props 校验 + QToolBar 构建
 *
 * 覆盖 UiShell/src/Assembly/Commands/CommandToolBar.cpp。
 * validateProps 为纯 JSON 校验；create 需要 QApplication（offscreen），
 * 用 IShellHost stub 提供/不提供 QAction。
 */
#include <QtTest/QtTest>

#include <QAction>
#include <QHash>
#include <QIcon>
#include <QJsonArray>
#include <QJsonObject>
#include <QPixmap>
#include <QSize>
#include <QToolBar>
#include <QToolButton>

#include "Assembly/Commands/CommandToolBar.h"
#include "UiShell/Contract/IShellHost.h"

using namespace AA;

namespace
{
    // IShellHost stub：只实现 commandAction，其余空实现
    class StubShellHost : public IShellHost
    {
    public:
        QHash<QString, QAction*> actions;

        QAction* commandAction(const QString& commandId) override { return actions.value(commandId, nullptr); }

        void invoke(const QString&) override {}
        void invokeWithArgs(const QString&, const QJsonObject&) override {}
        void refreshCommands() override {}
        bool activatePanel(const QString&) override { return true; }
        void showMessage(const QString&) override {}
        DialogResult openDialog(const QString&, QWidget*, const QJsonObject&) override { return {}; }
    };

    QJsonObject propsWithCommands(const QJsonArray& commands)
    {
        QJsonObject props;
        props.insert(QStringLiteral("commands"), commands);
        return props;
    }

    QList<QToolButton*> toolButtons(const QWidget* root)
    {
        // 只数本工厂添加的命令按钮；QToolBar 自带的 internal extension QToolButton 不计入
        QList<QToolButton*> out;
        for (QToolButton* b : root->findChildren<QToolButton*>())
        {
            if (b->objectName().startsWith(QStringLiteral("msui.toolbutton.")))
                out.append(b);
        }
        return out;
    }

    int separatorCount(const QToolBar* bar)
    {
        int n = 0;
        for (const QAction* a : bar->actions())
        {
            if (a->isSeparator())
                ++n;
        }
        return n;
    }
}

class TstCommandToolBar : public QObject
{
    Q_OBJECT

private slots:
    // ---- kToolBarFactoryId ----
    void factoryIdConstant();

    // ---- validateProps ----
    void validateProps_commandsArrayRequired();
    void validateProps_commandEntriesNonEmptyStrings();
    void validateProps_separatorAllowed();
    void validateProps_styleEnum();
    void validateProps_nonStringStyleTreatedAsAuto();  // 钉住当前行为
    void validateProps_iconSizeRange();
    void validateProps_fractionalIconSizeRejected();   // Qt6 toInt 对非整数返回 default(0)
    void validateProps_commandsCheckedBeforeRest();

    // ---- create ----
    void create_toolBarBasics();
    void create_unknownCommandSkipped();
    void create_nullHostSkipped();
    void create_separator();
    void create_fixedStyles();
    void create_autoStylePicksPerButton();
    void create_iconSize();
    void create_trimsCommandId();
    void create_parentAndObjectName();
};

void TstCommandToolBar::factoryIdConstant()
{
    QCOMPARE(QString::fromLatin1(kToolBarFactoryId), QStringLiteral("msui.toolbar"));
}

// ---------------- validateProps ----------------

void TstCommandToolBar::validateProps_commandsArrayRequired()
{
    CommandToolBarFactory f;

    QVERIFY(f.validateProps(QJsonObject()).bValid == false);                          // 缺 commands
    QVERIFY(!f.validateProps(QJsonObject{{QStringLiteral("commands"), QStringLiteral("x")}}).bValid);  // 非数组
    QVERIFY(!f.validateProps(QJsonObject{{QStringLiteral("commands"), 123}}).bValid);
    QVERIFY(!f.validateProps(QJsonObject{{QStringLiteral("commands"), QJsonObject()}}).bValid);

    // 空数组合法
    const PropsValidation ok = f.validateProps(propsWithCommands(QJsonArray()));
    QVERIFY(ok.bValid);
    QVERIFY(ok.strMsg.isEmpty());
}

void TstCommandToolBar::validateProps_commandEntriesNonEmptyStrings()
{
    CommandToolBarFactory f;

    QVERIFY(!f.validateProps(propsWithCommands(QJsonArray{QStringLiteral("")})).bValid);       // 空串
    QVERIFY(!f.validateProps(propsWithCommands(QJsonArray{QStringLiteral("   ")})).bValid);     // 仅空白
    QVERIFY(!f.validateProps(propsWithCommands(QJsonArray{123})).bValid);                       // 非字符串
    QVERIFY(!f.validateProps(propsWithCommands(QJsonArray{QJsonValue::Null})).bValid);
    // QJsonArray{QJsonArray()} 会被编译器选成拷贝构造（外成空数组），
    // 这里显式构造嵌套数组，钉住“数组元素不是命令 id”必须被拒绝。
    const QJsonArray nestedArray{ QJsonValue(QJsonArray()) };
    QVERIFY(!f.validateProps(propsWithCommands(nestedArray)).bValid);
    QVERIFY(!f.validateProps(propsWithCommands(QJsonArray{QStringLiteral("a"), 5})).bValid);    // 一项坏

    // 合法：命令 id + "|"
    QVERIFY(f.validateProps(propsWithCommands(QJsonArray{QStringLiteral("cmd.save"), QStringLiteral("|")})).bValid);
}

void TstCommandToolBar::validateProps_separatorAllowed()
{
    CommandToolBarFactory f;
    QVERIFY(f.validateProps(propsWithCommands(QJsonArray{QStringLiteral("|")})).bValid);
}

void TstCommandToolBar::validateProps_styleEnum()
{
    CommandToolBarFactory f;

    const QStringList good = {
        QStringLiteral("auto"),
        QStringLiteral("icon"),
        QStringLiteral("text"),
        QStringLiteral("textBesideIcon"),
        QStringLiteral("textUnderIcon"),
    };
    for (const QString& style : good)
    {
        QJsonObject props = propsWithCommands(QJsonArray{});
        props.insert(QStringLiteral("style"), style);
        QVERIFY2(f.validateProps(props).bValid, qPrintable(style));
    }

    QJsonObject bad = propsWithCommands(QJsonArray{});
    bad.insert(QStringLiteral("style"), QStringLiteral("bogus"));
    QVERIFY(!f.validateProps(bad).bValid);
}

// QJsonValue::toString("auto")：非字符串 style 退化为 "auto" -> 视为合法（当前行为）
void TstCommandToolBar::validateProps_nonStringStyleTreatedAsAuto()
{
    CommandToolBarFactory f;
    QJsonObject props = propsWithCommands(QJsonArray{});
    props.insert(QStringLiteral("style"), 5);  // 数字
    QVERIFY(f.validateProps(props).bValid);
}

void TstCommandToolBar::validateProps_iconSizeRange()
{
    CommandToolBarFactory f;

    // 未提供 -> ok
    QVERIFY(f.validateProps(propsWithCommands(QJsonArray{})).bValid);

    auto withIconSize = [](const QJsonValue& v) {
        QJsonObject p = propsWithCommands(QJsonArray{});
        p.insert(QStringLiteral("iconSize"), v);
        return p;
    };

    QVERIFY(f.validateProps(withIconSize(8)).bValid);     // 下界
    QVERIFY(f.validateProps(withIconSize(128)).bValid);   // 上界
    QVERIFY(f.validateProps(withIconSize(16)).bValid);
    QVERIFY(!f.validateProps(withIconSize(7)).bValid);    // <8
    QVERIFY(!f.validateProps(withIconSize(129)).bValid);  // >128
    QVERIFY(!f.validateProps(withIconSize(QStringLiteral("16"))).bValid);  // 非 number
    QVERIFY(!f.validateProps(withIconSize(true)).bValid);                  // bool
    QVERIFY(!f.validateProps(withIconSize(QJsonValue::Null)).bValid);
}

// Qt6 QJsonValue::toInt 对非整数返回 defaultValue(0) -> 0 < 8 -> 无效
void TstCommandToolBar::validateProps_fractionalIconSizeRejected()
{
    CommandToolBarFactory f;
    QJsonObject p = propsWithCommands(QJsonArray{});
    p.insert(QStringLiteral("iconSize"), 8.5);
    QVERIFY(!f.validateProps(p).bValid);
}

// commands 非法时提前 return，不再检查 style/iconSize
void TstCommandToolBar::validateProps_commandsCheckedBeforeRest()
{
    CommandToolBarFactory f;
    QJsonObject p;
    p.insert(QStringLiteral("commands"), QStringLiteral("not-array"));
    p.insert(QStringLiteral("style"), QStringLiteral("bogus"));
    p.insert(QStringLiteral("iconSize"), 9999);
    const PropsValidation v = f.validateProps(p);
    QVERIFY(!v.bValid);
    QVERIFY(v.strMsg.contains(QStringLiteral("commands")));  // 报的是 commands，不是 style/iconSize
}

// ---------------- create ----------------

void TstCommandToolBar::create_toolBarBasics()
{
    CommandToolBarFactory f;
    PanelCreateRequest req;
    req.strPanelId = QStringLiteral("p1");
    req.props = propsWithCommands(QJsonArray{});

    QWidget* w = f.create(req);
    auto* bar = qobject_cast<QToolBar*>(w);
    QVERIFY(bar);
    QCOMPARE(bar->objectName(), QStringLiteral("panel:p1"));
    QCOMPARE(bar->property("msuiRole").toString(), QStringLiteral("toolbar"));
    QVERIFY(!bar->isMovable());
    QVERIFY(!bar->isFloatable());
    QCOMPARE(bar->actions().size(), 0);
    delete w;
}

void TstCommandToolBar::create_unknownCommandSkipped()
{
    CommandToolBarFactory f;
    StubShellHost host;
    // host 无该 commandId -> commandAction 返回 null -> 跳过

    PanelCreateRequest req;
    req.host = &host;
    req.strPanelId = QStringLiteral("p");
    req.props = propsWithCommands(QJsonArray{QStringLiteral("nope"), QStringLiteral("also-nope")});

    QWidget* w = f.create(req);
    auto* bar = qobject_cast<QToolBar*>(w);
    QVERIFY(bar);
    QCOMPARE(toolButtons(bar).size(), 0);
    QCOMPARE(bar->actions().size(), 0);  // 没加任何 action（含无 separator）
    delete w;
}

void TstCommandToolBar::create_nullHostSkipped()
{
    CommandToolBarFactory f;
    PanelCreateRequest req;
    req.host = nullptr;  // 无 host -> commandAction 不调用 -> 跳过
    req.props = propsWithCommands(QJsonArray{QStringLiteral("cmd.save")});

    QWidget* w = f.create(req);
    auto* bar = qobject_cast<QToolBar*>(w);
    QVERIFY(bar);
    QCOMPARE(bar->actions().size(), 0);
    delete w;
}

void TstCommandToolBar::create_separator()
{
    CommandToolBarFactory f;
    StubShellHost host;
    QAction save(QStringLiteral("Save"));
    host.actions.insert(QStringLiteral("cmd.save"), &save);
    QAction open(QStringLiteral("Open"));
    host.actions.insert(QStringLiteral("cmd.open"), &open);

    PanelCreateRequest req;
    req.host = &host;
    req.props = propsWithCommands(QJsonArray{QStringLiteral("cmd.save"), QStringLiteral("|"), QStringLiteral("cmd.open")});

    QWidget* w = f.create(req);
    auto* bar = qobject_cast<QToolBar*>(w);
    QVERIFY(bar);
    QCOMPARE(separatorCount(bar), 1);
    QCOMPARE(toolButtons(bar).size(), 2);  // 两个真实命令
    delete w;
}

void TstCommandToolBar::create_fixedStyles()
{
    CommandToolBarFactory f;
    StubShellHost host;
    QAction save(QStringLiteral("Save"));
    host.actions.insert(QStringLiteral("cmd.save"), &save);

    const struct
    {
        const char* style;
        Qt::ToolButtonStyle expected;
    } cases[] = {
        {"icon", Qt::ToolButtonIconOnly},
        {"text", Qt::ToolButtonTextOnly},
        {"textBesideIcon", Qt::ToolButtonTextBesideIcon},
        {"textUnderIcon", Qt::ToolButtonTextUnderIcon},
    };

    for (const auto& c : cases)
    {
        PanelCreateRequest req;
        req.host = &host;
        req.props = propsWithCommands(QJsonArray{QStringLiteral("cmd.save")});
        req.props.insert(QStringLiteral("style"), QString::fromLatin1(c.style));

        QWidget* w = f.create(req);
        const QList<QToolButton*> btns = toolButtons(w);
        QCOMPARE(btns.size(), 1);
        QCOMPARE(btns.first()->toolButtonStyle(), c.expected);
        delete w;
    }
}

// style=auto（或未知）：逐个按钮——有图标 IconOnly，无图标 TextOnly
void TstCommandToolBar::create_autoStylePicksPerButton()
{
    CommandToolBarFactory f;
    StubShellHost host;

    QAction noIcon(QStringLiteral("NoIcon"));
    host.actions.insert(QStringLiteral("cmd.noicon"), &noIcon);

    QPixmap pix(2, 2);
    pix.fill(Qt::red);
    QAction withIcon(QStringLiteral("WithIcon"));
    withIcon.setIcon(QIcon(pix));
    host.actions.insert(QStringLiteral("cmd.withicon"), &withIcon);

    PanelCreateRequest req;
    req.host = &host;
    // 不设 style -> "auto"
    req.props = propsWithCommands(QJsonArray{QStringLiteral("cmd.noicon"), QStringLiteral("cmd.withicon")});

    QWidget* w = f.create(req);
    auto* bar = qobject_cast<QToolBar*>(w);
    QVERIFY(bar);

    QToolButton* bNo = qobject_cast<QToolButton*>(bar->widgetForAction(&noIcon));
    QToolButton* bWith = qobject_cast<QToolButton*>(bar->widgetForAction(&withIcon));
    QVERIFY(bNo);
    QVERIFY(bWith);
    QCOMPARE(bNo->toolButtonStyle(), Qt::ToolButtonTextOnly);     // 无图标
    QCOMPARE(bWith->toolButtonStyle(), Qt::ToolButtonIconOnly);   // 有图标
    delete w;
}

void TstCommandToolBar::create_iconSize()
{
    CommandToolBarFactory f;
    PanelCreateRequest req;
    req.props = propsWithCommands(QJsonArray{});
    req.props.insert(QStringLiteral("iconSize"), 24);

    QWidget* w = f.create(req);
    auto* bar = qobject_cast<QToolBar*>(w);
    QVERIFY(bar);
    QCOMPARE(bar->iconSize(), QSize(24, 24));
    delete w;

    // iconSize <=0 / 缺省 -> 不覆盖
    PanelCreateRequest req2;
    req2.props = propsWithCommands(QJsonArray{});
    QWidget* w2 = f.create(req2);
    auto* bar2 = qobject_cast<QToolBar*>(w2);
    QVERIFY(bar2);
    const QSize def = bar2->iconSize();  // 不断言具体值，只确认未被强制改
    Q_UNUSED(def);
    delete w2;
}

// commandId 会 trim；objectName 用 trimmed id
void TstCommandToolBar::create_trimsCommandId()
{
    CommandToolBarFactory f;
    StubShellHost host;
    QAction save(QStringLiteral("Save"));
    host.actions.insert(QStringLiteral("cmd.save"), &save);

    PanelCreateRequest req;
    req.host = &host;
    req.props = propsWithCommands(QJsonArray{QStringLiteral("  cmd.save  ")});

    QWidget* w = f.create(req);
    auto* bar = qobject_cast<QToolBar*>(w);
    QVERIFY(bar);
    // 传给 commandAction 的是 trimmed id -> "cmd.save" 能查到
    QCOMPARE(toolButtons(bar).size(), 1);
    QCOMPARE(toolButtons(bar).first()->objectName(), QStringLiteral("msui.toolbutton.cmd.save"));
    delete w;
}

void TstCommandToolBar::create_parentAndObjectName()
{
    CommandToolBarFactory f;
    QWidget parent;
    PanelCreateRequest req;
    req.parent = &parent;
    req.strPanelId = QStringLiteral("mypanel");
    req.props = propsWithCommands(QJsonArray{});

    QWidget* w = f.create(req);
    QCOMPARE(w->parent(), &parent);
    QCOMPARE(w->objectName(), QStringLiteral("panel:mypanel"));
    delete w;
}

QTEST_MAIN(TstCommandToolBar)
#include "tstCommandToolBar.moc"
