#include <QtTest/QtTest>

#include <QJsonObject>
#include <QObject>
#include <QRegularExpression>
#include <QString>

#include "UiShell/Contract/DialogRegistry.h"

using namespace AA;

namespace
{
    // 带编号的对话框工厂替身：openDialog 把编号放进结果，便于区分命中的是哪个实例。
    struct FakeDialogFactory final : IDialogFactory
    {
        explicit FakeDialogFactory(int number)
            : number(number)
        {
        }

        DialogResult openDialog(QWidget*, const QJsonObject&) override
        {
            DialogResult result;
            result.status = DialogResult::Accepted;
            result.data.insert(QStringLiteral("number"), number);
            return result;
        }

        int number = 0;
    };
}  // namespace

// 对话框注册表：dialogId → IDialogFactory*，同 id 后注册覆盖先注册，无效绑定被忽略。
class DialogRegistryTest : public QObject
{
    Q_OBJECT

private slots:
    void findsRegisteredFactory();
    void unknownIdReturnsNull();
    void laterRegistrationOverrides();
    void ignoresInvalidBindings();
    void validatesDeclaredParams();
    void validatesDeclaredResult();
};

void DialogRegistryTest::findsRegisteredFactory()
{
    ApiPtr<IDialogFactoryRegistry> registry(createDialogRegistry());
    QVERIFY(registry);

    FakeDialogFactory factory(1);
    registry->registerFactory(QStringLiteral("dialog.a"), &factory);
    QCOMPARE(registry->find(QStringLiteral("dialog.a")), static_cast<IDialogFactory*>(&factory));
}

void DialogRegistryTest::unknownIdReturnsNull()
{
    ApiPtr<IDialogFactoryRegistry> registry(createDialogRegistry());
    QVERIFY(registry);
    QVERIFY(registry->find(QStringLiteral("dialog.missing")) == nullptr);
}

// 后注册覆盖先注册：客户 / 共享库以同一 id 注册时，以后注册的为准。
void DialogRegistryTest::laterRegistrationOverrides()
{
    ApiPtr<IDialogFactoryRegistry> registry(createDialogRegistry());
    QVERIFY(registry);

    FakeDialogFactory first(1);
    FakeDialogFactory second(2);
    registry->registerFactory(QStringLiteral("dialog.a"), &first);
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("overridden")));
    registry->registerFactory(QStringLiteral("dialog.a"), &second);

    IDialogFactory* found = registry->find(QStringLiteral("dialog.a"));
    QCOMPARE(found, static_cast<IDialogFactory*>(&second));
    QCOMPARE(found->openDialog(nullptr, QJsonObject()).data.value(QStringLiteral("number")).toInt(), 2);
}

void DialogRegistryTest::ignoresInvalidBindings()
{
    ApiPtr<IDialogFactoryRegistry> registry(createDialogRegistry());
    QVERIFY(registry);

    FakeDialogFactory factory(1);
    registry->registerFactory(QString(), &factory);
    registry->registerFactory(QStringLiteral("dialog.b"), nullptr);

    QVERIFY(registry->find(QString()) == nullptr);
    QVERIFY(registry->find(QStringLiteral("dialog.b")) == nullptr);
}

// 描述符校验：必填键必须存在；声明类型必须匹配；未声明的键放行。
void DialogRegistryTest::validatesDeclaredParams()
{
    DialogDescriptor descriptor;
    descriptor.paramTypes = QJsonObject{
        { QStringLiteral("title"), QStringLiteral("string") },
        { QStringLiteral("count"), QStringLiteral("number") },
    };
    descriptor.requiredParams = { QStringLiteral("title") };

    QString error;
    QVERIFY(validateDialogParams(descriptor, QJsonObject{
        { QStringLiteral("title"), QStringLiteral("T") } }, &error));
    QVERIFY(!validateDialogParams(descriptor, QJsonObject{}, &error));   // 缺必填
    QVERIFY(!error.isEmpty());
    QVERIFY(!validateDialogParams(descriptor, QJsonObject{
        { QStringLiteral("title"), 1 } }, &error));                       // 类型错
    QVERIFY(validateDialogParams(descriptor, QJsonObject{
        { QStringLiteral("title"), QStringLiteral("T") },
        { QStringLiteral("extra"), true } }, &error));                    // 未声明键放行
}

void DialogRegistryTest::validatesDeclaredResult()
{
    DialogDescriptor descriptor;
    descriptor.resultTypes = QJsonObject{
        { QStringLiteral("filePath"), QStringLiteral("string") },
    };
    descriptor.requiredResults = { QStringLiteral("filePath") };

    QString error;
    QVERIFY(validateDialogResult(descriptor, QJsonObject{
        { QStringLiteral("filePath"), QStringLiteral("/tmp/a.dxf") } }, &error));
    QVERIFY(!validateDialogResult(descriptor, QJsonObject{}, &error));    // 缺必填结果
    QVERIFY(!validateDialogResult(descriptor, QJsonObject{
        { QStringLiteral("filePath"), 3 } }, &error));                    // 类型错
}

QTEST_GUILESS_MAIN(DialogRegistryTest)

#include "tstDialogRegistry.moc"
