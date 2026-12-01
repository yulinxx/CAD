#include <QtTest/QtTest>

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include "Model/Profile/ProfileParser.h"
#include "Model/Profile/ProfileLoadResult.h"
#include "Model/Profile/ProfileSchema.h"

using namespace AA;

namespace
{

    bool hasErrorContaining(const QList<Diagnostic>& diagnostics, const QString& needle)
    {
        for (const Diagnostic& diagnostic : diagnostics)
        {
            if (diagnostic.level == Diagnostic::Level::Error
                && diagnostic.strMsg.contains(needle))
            {
                return true;
            }
        }
        return false;
    }

    bool hasWarningContaining(const QList<Diagnostic>& diagnostics, const QString& needle)
    {
        for (const Diagnostic& diagnostic : diagnostics)
        {
            if (diagnostic.level == Diagnostic::Level::Warning
                && diagnostic.strMsg.contains(needle))
            {
                return true;
            }
        }
        return false;
    }
} // namespace

class ProfileLoaderTest : public QObject
{
    Q_OBJECT

private slots:
    void parsesMinimalProfileAndGeneratesAutoAreas();
    void rejectsUnsupportedVersion();
    void rejectsMissingVersion();
    void rejectsUnknownRegionType();
    void rejectsDuplicateRegionId();
    void rejectsDuplicateAreaId();
    void rejectsUnknownPanelArea();
    void rejectsDuplicatePanelId();
    void rejectsPanelMissingRequiredFields();
    void acceptsEmptyOptionalSections();
    void rejectsStructuralLimitOverflows();
    void rejectsMissingProfileId();
    void rejectsInvalidJson();
    void parsesTitleBarAndWindow();
    void parsesBrandMetadata();
    void rejectsInvalidBrandType();
    void titleBarDefaultsWhenAbsent();
    void explicitEmptyButtonListKeepsNoButtons();
    void warnsUnknownTopLevelField();
    void rejectsOversizedProfile();
    void rejectsTooManyPanels();
    void rejectsDeepMenu();
    void parsesMaximalProfileWithinTimeBudget();
};

// 最小可用 profile：只声明区域，子区域按 "<区域>.main" 自动补全，面板可直接挂载。
void ProfileLoaderTest::parsesMinimalProfileAndGeneratesAutoAreas()
{
    const QByteArray json = R"json({
  "version": 2,
  "profileId": "p1",
  "regions": [
    { "id": "left", "type": "LeftDock" },
    { "id": "center", "type": "CenterView" }
  ],
  "panels": [
    { "id": "tools", "factory": "test.panel", "area": "left.main" }
  ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(result.isOk());
    QVERIFY(result.profileModel.has_value());

    const ProfileModel& model = *result.profileModel;
    QCOMPARE(model.strProfileId.toStdString(), std::string("p1"));
    QCOMPARE(model.regions.size(), 2);

    // 自动子区域只在 CenterView 上给伸展权重 1，其余区域固定为 0，避免侧栏抢占空间。
    QCOMPARE(model.regions.at(0).paneAreas.size(), 1);
    QCOMPARE(model.regions.at(0).paneAreas.at(0).strId.toStdString(), std::string("left.main"));
    QCOMPARE(model.regions.at(0).paneAreas.at(0).stretch, 0);

    QCOMPARE(model.regions.at(1).paneAreas.size(), 1);
    QCOMPARE(model.regions.at(1).paneAreas.at(0).strId.toStdString(), std::string("center.main"));
    QCOMPARE(model.regions.at(1).paneAreas.at(0).stretch, 1);

    QCOMPARE(model.panels.size(), 1);
    QCOMPARE(model.panels.at(0).paneAreaId.toStdString(), std::string("left.main"));
}

void ProfileLoaderTest::rejectsUnsupportedVersion()
{
    const QByteArray json = R"json({
  "version": 3,
  "profileId": "p",
  "regions": [ { "id": "left", "type": "LeftDock" } ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(!result.isOk());
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("version")));
    // 版本过新要明确说明“来自更新版本”，而不是笼统报字段非法。
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("newer")));
}

void ProfileLoaderTest::rejectsMissingVersion()
{
    // 缺失版本按“旧格式”拒绝，绝不默认成当前版本后继续解释字段。
    const QByteArray json = R"json({
  "profileId": "p",
  "regions": [ { "id": "center", "type": "CenterView" } ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(!result.isOk());
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("version")));
}

void ProfileLoaderTest::rejectsUnknownRegionType()
{
    const QByteArray json = R"json({
  "version": 2,
  "profileId": "p",
  "regions": [ { "id": "x", "type": "Sidebar" } ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(!result.isOk());
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("unknown region type")));
}

void ProfileLoaderTest::rejectsDuplicateRegionId()
{
    const QByteArray json = R"json({
  "version": 2,
  "profileId": "p",
  "regions": [
    { "id": "left", "type": "LeftDock" },
    { "id": "left", "type": "RightDock" }
  ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(!result.isOk());
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("duplicate region id")));
}

void ProfileLoaderTest::rejectsDuplicateAreaId()
{
    const QByteArray json = R"json({
  "version": 2,
  "profileId": "p",
  "regions": [
    { "id": "left", "type": "LeftDock",
      "areas": [
        { "id": "left.a" },
        { "id": "left.a" }
      ] }
  ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(!result.isOk());
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("duplicate area id")));
}

void ProfileLoaderTest::rejectsPanelMissingRequiredFields()
{
    const QByteArray json = R"json({
  "version": 2,
  "profileId": "p",
  "regions": [ { "id": "left", "type": "LeftDock" } ],
  "panels": [
    { "factory": "test.panel", "area": "left.main" },
    { "id": "no.factory", "area": "left.main" },
    { "id": "no.area", "factory": "test.panel" }
  ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(!result.isOk());
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("panel id is required")));
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("panel factory is required")));
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("panel area is required")));
}

void ProfileLoaderTest::acceptsEmptyOptionalSections()
{
    // 空场景：只要区域合法，panels/menus/contextMenus 允许全为空数组。
    const QByteArray json = R"json({
  "version": 2,
  "profileId": "p",
  "regions": [ { "id": "center", "type": "CenterView" } ],
  "panels": [],
  "menus": [],
  "contextMenus": []
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY2(result.isOk(), "empty optional sections should parse");
    const ProfileModel& model = *result.profileModel;
    QVERIFY(model.panels.isEmpty());
    QVERIFY(model.menus.isEmpty());
    QVERIFY(model.contextMenus.isEmpty());
}

void ProfileLoaderTest::rejectsStructuralLimitOverflows()
{
    // 区域数超过上限。
    {
        QJsonArray regions;
        for (int i = 0; i < ProfileLimits::maxRegions + 1; ++i)
        {
            regions.append(QJsonObject{ { QStringLiteral("id"), QStringLiteral("r%1").arg(i) },
                { QStringLiteral("type"), QStringLiteral("LeftDock") } });
        }
        const QJsonObject root{ { QStringLiteral("version"), kProfileVersion },
            { QStringLiteral("profileId"), QStringLiteral("p") },
            { QStringLiteral("regions"), regions } };
        const ProfileLoadResult result =
            ProfileParser::loadFromJson(QJsonDocument(root).toJson(QJsonDocument::Compact));
        QVERIFY(!result.isOk());
        QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("too many regions")));
    }

    // 顶层菜单数超过上限。
    {
        QJsonArray menus;
        for (int i = 0; i < ProfileLimits::maxTopLevelMenus + 1; ++i)
        {
            menus.append(QJsonObject{ { QStringLiteral("type"), QStringLiteral("submenu") },
                { QStringLiteral("id"), QStringLiteral("m%1").arg(i) },
                { QStringLiteral("titleKey"), QStringLiteral("menu.m") },
                { QStringLiteral("children"), QJsonArray() } });
        }
        const QJsonObject root{ { QStringLiteral("version"), kProfileVersion },
            { QStringLiteral("profileId"), QStringLiteral("p") },
            { QStringLiteral("regions"),
                QJsonArray{ QJsonObject{ { QStringLiteral("id"), QStringLiteral("center") },
                    { QStringLiteral("type"), QStringLiteral("CenterView") } } } },
            { QStringLiteral("menus"), menus } };
        const ProfileLoadResult result =
            ProfileParser::loadFromJson(QJsonDocument(root).toJson(QJsonDocument::Compact));
        QVERIFY(!result.isOk());
        QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("too many top-level menus")));
    }

    // 菜单节点总数超过上限。
    {
        QJsonArray children;
        for (int i = 0; i < ProfileLimits::maxMenuNodes + 1; ++i)
            children.append(QJsonObject{ { QStringLiteral("type"), QStringLiteral("separator") } });
        const QJsonArray menus{ QJsonObject{
            { QStringLiteral("type"), QStringLiteral("submenu") },
            { QStringLiteral("id"), QStringLiteral("file") },
            { QStringLiteral("titleKey"), QStringLiteral("menu.file") },
            { QStringLiteral("children"), children } } };
        const QJsonObject root{ { QStringLiteral("version"), kProfileVersion },
            { QStringLiteral("profileId"), QStringLiteral("p") },
            { QStringLiteral("regions"),
                QJsonArray{ QJsonObject{ { QStringLiteral("id"), QStringLiteral("center") },
                    { QStringLiteral("type"), QStringLiteral("CenterView") } } } },
            { QStringLiteral("menus"), menus } };
        const ProfileLoadResult result =
            ProfileParser::loadFromJson(QJsonDocument(root).toJson(QJsonDocument::Compact));
        QVERIFY(!result.isOk());
        QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("too many menu nodes")));
    }

    // 单个区域的子区域数超限。
    {
        QJsonArray areas;
        for (int i = 0; i < ProfileLimits::maxPaneAreasPerRegion + 1; ++i)
            areas.append(QJsonObject{ { QStringLiteral("id"), QStringLiteral("a%1").arg(i) } });
        const QJsonObject root{ { QStringLiteral("version"), kProfileVersion },
            { QStringLiteral("profileId"), QStringLiteral("p") },
            { QStringLiteral("regions"),
                QJsonArray{ QJsonObject{ { QStringLiteral("id"), QStringLiteral("left") },
                    { QStringLiteral("type"), QStringLiteral("LeftDock") },
                    { QStringLiteral("areas"), areas } } } } };
        const ProfileLoadResult result =
            ProfileParser::loadFromJson(QJsonDocument(root).toJson(QJsonDocument::Compact));
        QVERIFY(!result.isOk());
        QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("too many areas")));
    }

    // 右键菜单数量超限。
    {
        QJsonArray contextMenus;
        for (int i = 0; i < ProfileLimits::maxTopLevelMenus + 1; ++i)
        {
            contextMenus.append(QJsonObject{ { QStringLiteral("type"), QStringLiteral("submenu") },
                { QStringLiteral("id"), QStringLiteral("ctx%1").arg(i) },
                { QStringLiteral("titleKey"), QStringLiteral("menu.ctx") },
                { QStringLiteral("children"), QJsonArray() } });
        }
        const QJsonObject root{ { QStringLiteral("version"), kProfileVersion },
            { QStringLiteral("profileId"), QStringLiteral("p") },
            { QStringLiteral("regions"),
                QJsonArray{ QJsonObject{ { QStringLiteral("id"), QStringLiteral("center") },
                    { QStringLiteral("type"), QStringLiteral("CenterView") } } } },
            { QStringLiteral("contextMenus"), contextMenus } };
        const ProfileLoadResult result =
            ProfileParser::loadFromJson(QJsonDocument(root).toJson(QJsonDocument::Compact));
        QVERIFY(!result.isOk());
        QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("too many context menus")));
    }

    // builtin 菜单 id 只允许 language / theme。
    {
        const QJsonArray menus{ QJsonObject{
            { QStringLiteral("type"), QStringLiteral("builtin") },
            { QStringLiteral("id"), QStringLiteral("not.builtin") } } };
        const QJsonObject root{ { QStringLiteral("version"), kProfileVersion },
            { QStringLiteral("profileId"), QStringLiteral("p") },
            { QStringLiteral("regions"),
                QJsonArray{ QJsonObject{ { QStringLiteral("id"), QStringLiteral("center") },
                    { QStringLiteral("type"), QStringLiteral("CenterView") } } } },
            { QStringLiteral("menus"), menus } };
        const ProfileLoadResult result =
            ProfileParser::loadFromJson(QJsonDocument(root).toJson(QJsonDocument::Compact));
        QVERIFY(!result.isOk());
        QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("builtin menu id")));
    }
}

void ProfileLoaderTest::rejectsUnknownPanelArea()
{
    const QByteArray json = R"json({
  "version": 2,
  "profileId": "p",
  "regions": [ { "id": "left", "type": "LeftDock" } ],
  "panels": [ { "id": "tools", "factory": "test.panel", "area": "left.none" } ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(!result.isOk());
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("unknown area")));
}

// 面板 id 是运行时查找面板的键，重复会让挂载结果依赖遍历顺序，必须在加载期拒绝。
void ProfileLoaderTest::rejectsDuplicatePanelId()
{
    const QByteArray json = R"json({
  "version": 2,
  "profileId": "p",
  "regions": [ { "id": "left", "type": "LeftDock" } ],
  "panels": [
    { "id": "tools", "factory": "test.panel", "area": "left.main" },
    { "id": "tools", "factory": "test.panel", "area": "left.main" }
  ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(!result.isOk());
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("duplicate panel id")));
}

void ProfileLoaderTest::rejectsMissingProfileId()
{
    const QByteArray json = R"json({
  "version": 2,
  "regions": [ { "id": "left", "type": "LeftDock" } ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(!result.isOk());
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("profileId is required")));
}

// 语法错误的输入必须转成诊断返回，而不是抛异常或静默产出空模型。
void ProfileLoaderTest::rejectsInvalidJson()
{
    const ProfileLoadResult result = ProfileParser::loadFromJson(QByteArray("{ not json"));
    QVERIFY(!result.isOk());
    QVERIFY(!result.diagnostics.isEmpty());
}

void ProfileLoaderTest::parsesTitleBarAndWindow()
{
    const QByteArray json = R"json({
  "version": 2,
  "profileId": "p",
  "titleBar": {
    "title": "\u5de5\u4f5c\u53f0",
    "icon": "◆",
    "buttons": [ "close", "maximize", "minimize" ],
    "height": 44,
    "showTitle": false,
    "backgroundColor": "#112233",
    "textColor": "#FFFFFF"
  },
  "window": { "minWidth": 960, "minHeight": 640 },
  "regions": [ { "id": "titlebar", "type": "TitleBar" } ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(result.isOk());
    QVERIFY(result.profileModel.has_value());

    const ProfileModel& model = *result.profileModel;
    QCOMPARE(model.titleBar.strTitle.toStdString(), std::string("\u5de5\u4f5c\u53f0"));
    QCOMPARE(model.titleBar.strIcon.toStdString(), std::string("◆"));
    QCOMPARE(model.titleBar.listButtons.size(), 3);
    QCOMPARE(model.titleBar.listButtons.at(0).toStdString(), std::string("close"));
    QCOMPARE(model.titleBar.listButtons.at(1).toStdString(), std::string("maximize"));
    QCOMPARE(model.titleBar.listButtons.at(2).toStdString(), std::string("minimize"));
    QCOMPARE(model.titleBar.nHeight, 44);
    QVERIFY(!model.titleBar.bShowTitle);
    QCOMPARE(model.titleBar.strBkgColor.toStdString(), std::string("#112233"));
    // window 段只做原样读取，最小尺寸的夹取留给 AssemblyPlanner，加载器不擅自改数据。
    QCOMPARE(model.window.minWidth, 960);
    QCOMPARE(model.window.minHeight, 640);
}

void ProfileLoaderTest::parsesBrandMetadata()
{
    const QByteArray json = R"json({
  "version": 2,
  "profileId": "p",
  "brand": {
    "product": "Site Product",
    "organization": "Site Org",
    "icon": "assets/logo.svg",
    "theme": "DARK",
    "language": "zh_CN",
    "copyright": "Copyright Site",
    "website": "https://site.example",
    "email": "support@site.example",
    "license": "Site license",
    "logo": "assets/logo.svg"
  },
  "regions": [ { "id": "center", "type": "CenterView" } ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(result.isOk());
    QVERIFY(result.profileModel.has_value());

    const BrandSpec& brand = result.profileModel->brand;
    QCOMPARE(brand.strProduct, QStringLiteral("Site Product"));
    QCOMPARE(brand.strOrganization, QStringLiteral("Site Org"));
    QCOMPARE(brand.strIcon, QStringLiteral("assets/logo.svg"));
    QCOMPARE(brand.strTheme, QStringLiteral("dark"));
    QCOMPARE(brand.strLanguage, QStringLiteral("zh_CN"));
    QCOMPARE(brand.strCopyright, QStringLiteral("Copyright Site"));
    QCOMPARE(brand.strWebsite, QStringLiteral("https://site.example"));
    QCOMPARE(brand.strEmail, QStringLiteral("support@site.example"));
    QCOMPARE(brand.strLicense, QStringLiteral("Site license"));
    QCOMPARE(brand.strLogo, QStringLiteral("assets/logo.svg"));
}

void ProfileLoaderTest::rejectsInvalidBrandType()
{
    const QByteArray json = R"json({
  "version": 2,
  "profileId": "p",
  "brand": "not-an-object",
  "regions": [ { "id": "center", "type": "CenterView" } ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(!result.isOk());
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("must be an object")));
}

// 未声明 titleBar 时保持可用默认：启用、可拖拽、三个按钮、800x600 最小尺寸。
void ProfileLoaderTest::titleBarDefaultsWhenAbsent()
{
    const QByteArray json = R"json({
  "version": 2,
  "profileId": "p",
  "regions": [ { "id": "center", "type": "CenterView" } ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(result.isOk());
    QVERIFY(result.profileModel.has_value());

    const ProfileModel& model = *result.profileModel;
    QVERIFY(model.titleBar.bEnabled);
    QVERIFY(model.titleBar.strTitle.isEmpty());
    QCOMPARE(model.titleBar.listButtons.size(), 3);
    QCOMPARE(model.window.minWidth, 800);
    QCOMPARE(model.window.minHeight, 600);
}

void ProfileLoaderTest::explicitEmptyButtonListKeepsNoButtons()
{
    // 显式空数组表示“不要任何标题栏按钮”，不能被缺省值覆盖。
    const QByteArray empty = R"json({
  "version": 2,
  "profileId": "p",
  "regions": [ { "id": "center", "type": "CenterView" } ],
  "titleBar": { "buttons": [] }
})json";
    const ProfileLoadResult emptyResult = ProfileParser::loadFromJson(empty);
    QVERIFY2(emptyResult.isOk(), "explicit empty buttons should parse");
    QVERIFY(emptyResult.profileModel->titleBar.listButtons.isEmpty());

    // 非数组类型是错误路径。
    const QByteArray invalid = R"json({
  "version": 2,
  "profileId": "p",
  "regions": [ { "id": "center", "type": "CenterView" } ],
  "titleBar": { "buttons": "close" }
})json";
    const ProfileLoadResult invalidResult = ProfileParser::loadFromJson(invalid);
    QVERIFY(!invalidResult.isOk());
    QVERIFY(hasErrorContaining(invalidResult.diagnostics, QStringLiteral("must be an array")));
}

void ProfileLoaderTest::warnsUnknownTopLevelField()
{
    // 未知顶层字段只告警：为未来 schema 增字段保留前向兼容，
    // 同时让拼写错误在诊断里可见。
    const QByteArray json = R"json({
  "version": 2,
  "profileId": "future",
  "futureSection": { "enabled": true },
  "regions": [ { "id": "center", "type": "CenterView" } ]
})json";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(result.isOk());
    QVERIFY(hasWarningContaining(result.diagnostics, QStringLiteral("futureSection")));
}

void ProfileLoaderTest::rejectsOversizedProfile()
{
    // 超过 4 MiB 的输入在 JSONC/解析前就被拒绝，避免复制多份大文本。
    const QByteArray json(ProfileLimits::maxProfileBytes + 1, ' ');
    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(!result.isOk());
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("maximum size")));
}

void ProfileLoaderTest::rejectsTooManyPanels()
{
    QByteArray json = "{\"version\":2,\"profileId\":\"big\","
        "\"regions\":[{\"id\":\"center\",\"type\":\"CenterView\"}],\"panels\":[";
    for (int i = 0; i <= ProfileLimits::maxPanels; ++i)
    {
        if (i > 0)
            json += ',';
        json += "{\"id\":\"p" + QByteArray::number(i)
            + "\",\"factory\":\"test.panel\",\"area\":\"center.main\"}";
    }
    json += "]}";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(!result.isOk());
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("too many panels")));
}

void ProfileLoaderTest::rejectsDeepMenu()
{
    // 递归解析必须有深度上限；这里构造 maxMenuDepth + 2 层嵌套。
    QByteArray json = "{\"version\":2,\"profileId\":\"deep\","
        "\"regions\":[{\"id\":\"center\",\"type\":\"CenterView\"}],\"menus\":[";
    for (int i = 0; i <= ProfileLimits::maxMenuDepth; ++i)
    {
        json += "{\"type\":\"submenu\",\"id\":\"m" + QByteArray::number(i)
            + "\",\"titleKey\":\"x\",\"children\":[";
    }
    json += "\"file.new\"";
    for (int i = 0; i <= ProfileLimits::maxMenuDepth; ++i)
        json += "]}";
    json += "]}";

    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    QVERIFY(!result.isOk());
    QVERIFY(hasErrorContaining(result.diagnostics, QStringLiteral("depth")));
}

// B19：接近结构上限的**合法** profile 解析性能。
// 门槛：不超过 2000 ms（Release 下应远低于此）；实测值打印到测试输出。
void ProfileLoaderTest::parsesMaximalProfileWithinTimeBudget()
{
    constexpr int kAreasPerRegion = 8;
    constexpr int kChildrenPerMenu = 15;
    constexpr qint64 kParseBudgetMs = 2000;

    QJsonArray regions;
    QJsonArray panels;
    int panelIndex = 0;
    for (int r = 0; r < ProfileLimits::maxRegions; ++r)
    {
        QJsonArray areas;
        for (int a = 0; a < kAreasPerRegion; ++a)
        {
            const QString areaId = QStringLiteral("r%1.a%2").arg(r).arg(a);
            areas.append(QJsonObject{ { QStringLiteral("id"), areaId },
                { QStringLiteral("order"), 100 + a },
                { QStringLiteral("stretch"), a == 0 ? 1 : 0 } });

            if (panelIndex < ProfileLimits::maxPanels)
            {
                panels.append(QJsonObject{ { QStringLiteral("id"), QStringLiteral("p%1").arg(panelIndex) },
                    { QStringLiteral("factory"), QStringLiteral("test.panel") },
                    { QStringLiteral("area"), areaId } });
                ++panelIndex;
            }
        }

        regions.append(QJsonObject{ { QStringLiteral("id"), QStringLiteral("r%1").arg(r) },
            { QStringLiteral("type"), r == 0 ? QStringLiteral("CenterView") : QStringLiteral("LeftDock") },
            { QStringLiteral("areas"), areas } });
    }
    QCOMPARE(panels.size(), ProfileLimits::maxPanels);

    // 64 个顶层子菜单 × (自身 1 + 15 个命令) = 1024 = maxMenuNodes。
    QJsonArray menus;
    for (int m = 0; m < ProfileLimits::maxTopLevelMenus; ++m)
    {
        QJsonArray children;
        for (int c = 0; c < kChildrenPerMenu; ++c)
        {
            children.append(QJsonObject{ { QStringLiteral("type"), QStringLiteral("command") },
                { QStringLiteral("id"), QStringLiteral("m%1c%2").arg(m).arg(c) },
                { QStringLiteral("commandId"), QStringLiteral("file.new") } });
        }
        menus.append(QJsonObject{ { QStringLiteral("type"), QStringLiteral("submenu") },
            { QStringLiteral("id"), QStringLiteral("m%1").arg(m) },
            { QStringLiteral("titleKey"), QStringLiteral("menu.file") },
            { QStringLiteral("children"), children } });
    }

    const QJsonObject root{ { QStringLiteral("version"), kProfileVersion },
        { QStringLiteral("profileId"), QStringLiteral("bulk") },
        { QStringLiteral("brand"),
            QJsonObject{ { QStringLiteral("product"), QStringLiteral("April") },
                { QStringLiteral("organization"), QStringLiteral("CAD") },
                { QStringLiteral("theme"), QStringLiteral("dark") } } },
        { QStringLiteral("regions"), regions },
        { QStringLiteral("panels"), panels },
        { QStringLiteral("menus"), menus } };

    const QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Compact);
    QVERIFY2(json.size() < ProfileLimits::maxProfileBytes, "maximal legal profile should fit the size limit");

    QElapsedTimer timer;
    timer.start();
    const ProfileLoadResult result = ProfileParser::loadFromJson(json);
    const qint64 elapsedMs = timer.elapsed();

    QVERIFY2(result.isOk(), "maximal legal profile should parse without errors");
    QVERIFY(result.profileModel.has_value());
    const ProfileModel& model = *result.profileModel;
    QCOMPARE(model.regions.size(), ProfileLimits::maxRegions);
    QCOMPARE(model.panels.size(), ProfileLimits::maxPanels);
    QCOMPARE(model.menus.size(), ProfileLimits::maxTopLevelMenus);

    qInfo().nospace() << "[B19] bytes=" << json.size() << " regions=" << model.regions.size()
                      << " panels=" << model.panels.size() << " menus=" << model.menus.size()
                      << " parseMs=" << elapsedMs << " budgetMs=" << kParseBudgetMs;

    QVERIFY2(elapsedMs < kParseBudgetMs,
        qPrintable(QStringLiteral("maximal profile parse took %1 ms (budget %2 ms)")
                       .arg(elapsedMs)
                       .arg(kParseBudgetMs)));
}

QTEST_GUILESS_MAIN(ProfileLoaderTest)

#include "tstProfileLoader.moc"