/**
 * @file tstRegionType.cpp
 * @brief RegionType 单元测试：字符串解析 + 区域分组谓词（header-only 纯逻辑）
 *
 * 覆盖 UiShell/src/Model/Spec/RegionType.h。
 */
#include <QtTest/QtTest>

#include <QString>

#include "Model/Spec/RegionType.h"

using namespace AA;

class TstRegionType : public QObject
{
    Q_OBJECT

private slots:
    void getRegionType_parsesAllKnownNames();
    void getRegionType_rejectsUnknownName();
    void getRegionType_rejectsNullOut();
    void getRegionType_doesNotWriteOutOnFailure();

    void topGroupMembership();
    void middleGroupMembership();
    void bottomGroupMembership();
    void horizontalStackMembership();
    void groupsAreDisjoint();
};

void TstRegionType::getRegionType_parsesAllKnownNames()
{
    const struct
    {
        const char* name;
        RegionType type;
    } cases[] = {
        {"TitleBar", RegionType::TitleBar},
        {"MenuBar", RegionType::MenuBar},
        {"TopBar", RegionType::TopBar},
        {"LeftDock", RegionType::LeftDock},
        {"CenterView", RegionType::CenterView},
        {"RightDock", RegionType::RightDock},
        {"StatusBar", RegionType::StatusBar},
    };

    for (const auto& c : cases)
    {
        RegionType out = RegionType::TopBar;
        QVERIFY2(getRegionType(QString::fromLatin1(c.name), &out), c.name);
        QCOMPARE(out, c.type);
    }
}

void TstRegionType::getRegionType_rejectsUnknownName()
{
    RegionType out = RegionType::TopBar;
    QVERIFY(!getRegionType(QStringLiteral("Nope"), &out));
    QVERIFY(!getRegionType(QString(), &out));
    QVERIFY(!getRegionType(QStringLiteral("toptab"), &out));   // 大小写敏感
    QVERIFY(!getRegionType(QStringLiteral("TopBar "), &out));  // 不 trim
}

void TstRegionType::getRegionType_rejectsNullOut()
{
    QVERIFY(!getRegionType(QStringLiteral("TopBar"), nullptr));
}

void TstRegionType::getRegionType_doesNotWriteOutOnFailure()
{
    RegionType out = RegionType::StatusBar;
    QVERIFY(!getRegionType(QStringLiteral("bogus"), &out));
    QCOMPARE(out, RegionType::StatusBar);  // 失败时不改 out
}

void TstRegionType::topGroupMembership()
{
    QVERIFY(isTopGroup(RegionType::TitleBar));
    QVERIFY(isTopGroup(RegionType::MenuBar));
    QVERIFY(isTopGroup(RegionType::TopBar));
    QVERIFY(!isTopGroup(RegionType::LeftDock));
    QVERIFY(!isTopGroup(RegionType::CenterView));
    QVERIFY(!isTopGroup(RegionType::RightDock));
    QVERIFY(!isTopGroup(RegionType::StatusBar));
}

void TstRegionType::middleGroupMembership()
{
    QVERIFY(isMiddleGroup(RegionType::LeftDock));
    QVERIFY(isMiddleGroup(RegionType::CenterView));
    QVERIFY(isMiddleGroup(RegionType::RightDock));
    QVERIFY(!isMiddleGroup(RegionType::TitleBar));
    QVERIFY(!isMiddleGroup(RegionType::TopBar));
    QVERIFY(!isMiddleGroup(RegionType::StatusBar));
}

void TstRegionType::bottomGroupMembership()
{
    QVERIFY(isBottomGroup(RegionType::StatusBar));
    QVERIFY(!isBottomGroup(RegionType::TopBar));
    QVERIFY(!isBottomGroup(RegionType::CenterView));
}

void TstRegionType::horizontalStackMembership()
{
    // 横向堆叠 = 顶部组 + 底部组
    QVERIFY(isHorizontalStack(RegionType::TitleBar));
    QVERIFY(isHorizontalStack(RegionType::MenuBar));
    QVERIFY(isHorizontalStack(RegionType::TopBar));
    QVERIFY(isHorizontalStack(RegionType::StatusBar));
    QVERIFY(!isHorizontalStack(RegionType::LeftDock));
    QVERIFY(!isHorizontalStack(RegionType::CenterView));
    QVERIFY(!isHorizontalStack(RegionType::RightDock));
}

void TstRegionType::groupsAreDisjoint()
{
    const RegionType all[] = {
        RegionType::TitleBar,
        RegionType::MenuBar,
        RegionType::TopBar,
        RegionType::LeftDock,
        RegionType::CenterView,
        RegionType::RightDock,
        RegionType::StatusBar,
    };

    for (RegionType t : all)
    {
        const int groups = (isTopGroup(t) ? 1 : 0) + (isMiddleGroup(t) ? 1 : 0) + (isBottomGroup(t) ? 1 : 0);
        QCOMPARE(groups, 1);  // 每个区域恰好属于一个垂直分组
    }
}

QTEST_GUILESS_MAIN(TstRegionType)
#include "tstRegionType.moc"
