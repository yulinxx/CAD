#include <QtTest/QtTest>

#include "Algorithms/Array/ArrayCommandInterceptor.h"
#include "commands/Commands.h"

class ArrayCommandInterceptorTest : public QObject
{
    Q_OBJECT

private slots:
    void onlyHandlesEnabledArrayCommand();
    void explicitParametersDoNotOpenDialog();
    void menuUsesDialogAndCancelDoesNotSubmit();
    void parsesNestedAndJsonStringParameters();
    void malformedParameterEnvelopeIsRejected();
    void commandsFallbackPreservesOldSink();
};

void ArrayCommandInterceptorTest::onlyHandlesEnabledArrayCommand()
{
    Apr::ArrayCommandInterceptor interceptor;
    int submissions = 0;
    interceptor.setSubmit([&](const QJsonObject&) { ++submissions; });

    QVERIFY(!interceptor.dispatch(QStringLiteral("algo.array"), {}));
    interceptor.setEnabled(true);
    QVERIFY(!interceptor.dispatch(QStringLiteral("algo.offset"), {}));
    QVERIFY(!interceptor.dispatch(QString(), {}));
    QCOMPARE(submissions, 0);

    QVERIFY(interceptor.dispatch(QStringLiteral("algo.array"),
        { { QStringLiteral("params"), QVariantMap{ { QStringLiteral("rows"), 2 } } } }));
    QCOMPARE(submissions, 1);
}

void ArrayCommandInterceptorTest::explicitParametersDoNotOpenDialog()
{
    Apr::ArrayCommandInterceptor interceptor;
    interceptor.setEnabled(true);
    int dialogs = 0;
    int submissions = 0;
    QJsonObject submitted;
    interceptor.setDialogFactory([&](const AA::AlgorithmDescriptor&, const QJsonObject&, bool* accepted) {
        ++dialogs;
        *accepted = true;
        return QJsonObject();
    });
    interceptor.setSubmit([&](const QJsonObject& values) {
        ++submissions;
        submitted = values;
    });

    QVERIFY(interceptor.dispatch(QStringLiteral("algo.array"),
        { { QStringLiteral("rows"), 4 }, { QStringLiteral("cols"), 5 } }));
    QCOMPARE(dialogs, 0);
    QCOMPARE(submissions, 1);
    QCOMPARE(submitted.value(QStringLiteral("rows")).toInt(), 4);
    QCOMPARE(submitted.value(QStringLiteral("cols")).toInt(), 5);
}

void ArrayCommandInterceptorTest::menuUsesDialogAndCancelDoesNotSubmit()
{
    Apr::ArrayCommandInterceptor interceptor;
    interceptor.setEnabled(true);
    int dialogs = 0;
    int submissions = 0;
    bool accepted = false;
    interceptor.setDialogFactory([&](const AA::AlgorithmDescriptor&, const QJsonObject&, bool* result) {
        ++dialogs;
        *result = accepted;
        return QJsonObject{ { QStringLiteral("rows"), 7 } };
    });
    interceptor.setSubmit([&](const QJsonObject&) { ++submissions; });

    QVERIFY(interceptor.dispatch(QStringLiteral("algo.array"), {}));
    QCOMPARE(dialogs, 1);
    QCOMPARE(submissions, 0);

    accepted = true;
    QVERIFY(interceptor.dispatch(QStringLiteral("algo.array"), {}));
    QCOMPARE(dialogs, 2);
    QCOMPARE(submissions, 1);
}

void ArrayCommandInterceptorTest::parsesNestedAndJsonStringParameters()
{
    Apr::ArrayCommandInterceptor interceptor;
    Apr::ArrayCommandInterceptor::Request request;
    QVERIFY(Apr::ArrayCommandInterceptor::parseRequest({}, &request));
    QVERIFY(!request.hasExplicitParameters);

    QVariantMap nested{
        { QStringLiteral("params"), QVariantMap{
            { QStringLiteral("type"), QStringLiteral("circular") },
            { QStringLiteral("count"), 9 }
        } }
    };
    QVERIFY(Apr::ArrayCommandInterceptor::parseRequest(nested, &request));
    QVERIFY(request.hasExplicitParameters);
    QCOMPARE(request.parameters.value(QStringLiteral("count")).toInt(), 9);

    const QString json = QStringLiteral("{\"rows\":2,\"cols\":6}");
    QVERIFY(Apr::ArrayCommandInterceptor::parseRequest(
        { { QStringLiteral("params"), json } }, &request));
    QCOMPARE(request.parameters.value(QStringLiteral("rows")).toInt(), 2);
    QCOMPARE(request.parameters.value(QStringLiteral("cols")).toInt(), 6);
}

void ArrayCommandInterceptorTest::malformedParameterEnvelopeIsRejected()
{
    Apr::ArrayCommandInterceptor interceptor;
    interceptor.setEnabled(true);
    int dialogs = 0;
    int submissions = 0;
    interceptor.setDialogFactory([&](const AA::AlgorithmDescriptor&, const QJsonObject&, bool*) {
        ++dialogs;
        return QJsonObject();
    });
    interceptor.setSubmit([&](const QJsonObject&) { ++submissions; });

    const QList<QVariantMap> invalidRequests{
        { { QStringLiteral("params"), 7 } },
        { { QStringLiteral("parameters"), QVariantList{ 2, 3 } } },
        { { QStringLiteral("params"), QStringLiteral("not-json") } },
        { { QStringLiteral("params"), QStringLiteral("[2,3]") } }
    };
    for (const QVariantMap& values : invalidRequests)
    {
        Apr::ArrayCommandInterceptor::Request parsed;
        QVERIFY(!Apr::ArrayCommandInterceptor::parseRequest(values, &parsed));
        QVERIFY(interceptor.dispatch(QStringLiteral("algo.array"), values));
    }
    QCOMPARE(dialogs, 0);
    QCOMPARE(submissions, 0);
}

void ArrayCommandInterceptorTest::commandsFallbackPreservesOldSink()
{
    class RecordingSink : public Apr::ICommandSink
    {
    public:
        int calls = 0;
        QString commandId;
        QVariantMap params;

        void dispatch(const QString& id, const QVariantMap& values) override
        {
            ++calls;
            commandId = id;
            params = values;
        }
        bool isRegistered(const QString&) const override { return true; }
    };

    RecordingSink sink;
    Apr::Commands commands;
    commands.setSink(&sink);
    int submissions = 0;

    // 阵列拦截改由 UiCad 纵切片提供的 hook 注入（Commands 不再持有 interceptor）。
    Apr::ArrayCommandInterceptor interceptor;
    interceptor.setSubmit([&](const QJsonObject&) { ++submissions; });
    commands.setArrayHook([&interceptor](const QString& commandId, const QVariantMap& params) {
        return interceptor.dispatch(commandId, params);
    });

    commands.invoke(QStringLiteral("algo.array"));
    QCOMPARE(sink.calls, 1);
    QCOMPARE(sink.commandId, QStringLiteral("algo.array"));
    QCOMPARE(submissions, 0);

    interceptor.setEnabled(true);
    commands.invokeWithArgs(QStringLiteral("algo.array"),
        { { QStringLiteral("params"), QJsonObject{ { QStringLiteral("rows"), 2 } } } });
    QCOMPARE(submissions, 1);
    QCOMPARE(sink.calls, 1);

    commands.invokeWithArgs(QStringLiteral("algo.offset"),
        { { QStringLiteral("distance"), 4.0 } });
    QCOMPARE(sink.calls, 2);
    QCOMPARE(sink.commandId, QStringLiteral("algo.offset"));
    QCOMPARE(sink.params.value(QStringLiteral("distance")).toDouble(), 4.0);

    interceptor.setEnabled(false);
    commands.invokeWithArgs(QStringLiteral("algo.array"),
        { { QStringLiteral("rows"), 3 } });
    QCOMPARE(sink.calls, 3);
    QCOMPARE(submissions, 1);
    QCOMPARE(sink.commandId, QStringLiteral("algo.array"));
    QCOMPARE(sink.params.value(QStringLiteral("rows")).toInt(), 3);
}

QTEST_MAIN(ArrayCommandInterceptorTest)
#include "tstArrayCommandInterceptor.moc"
