#include <QtTest/QtTest>

#include <QApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QFileDialog>
#include <QFile>
#include <QJsonObject>
#include <QTimer>
#include <QTemporaryDir>

#include "UiDialogs/FileDialogs.h"

using namespace AA;
using namespace AA::filedialog;

namespace
{
    // 工厂内部 exec() 会阻塞：预约定时器找到对话框后记录属性、执行动作并关闭。
    // 检索窗口给足余量（并行 ctest 负载下 offscreen 对话框可能秒级才出现）；超时兜底
    // 关掉滞留对话框让 exec 返回，并置 timedOut 让用例显式失败，而不是挂到全局超时。
    struct DialogProbe
    {
        QFileDialog* dialog = nullptr;
        QString windowTitle;
        QStringList nameFilters;
        QString directory;
        bool dontUseNative = false;
        bool timedOut = false;
        std::function<void(QFileDialog*)> onShown;
        int attemptsLeft = 3000;  // 30s 检索窗口

        void arm()
        {
            QTimer::singleShot(10, qApp, [this]() {
                for (QWidget* widget : QApplication::topLevelWidgets())
                {
                    if (auto* dialog = qobject_cast<QFileDialog*>(widget))
                    {
                        this->dialog = dialog;
                        windowTitle = dialog->windowTitle();
                        nameFilters = dialog->nameFilters();
                        directory = dialog->directory().absolutePath();
                        dontUseNative = dialog->testOption(QFileDialog::DontUseNativeDialog);
                        if (onShown)
                            onShown(dialog);
                        return;
                    }
                }
                if (attemptsLeft > 0)
                {
                    arm();  // 没出现就稍后重试
                    return;
                }
                timedOut = true;
                for (QWidget* widget : QApplication::topLevelWidgets())
                {
                    if (auto* dialog = qobject_cast<QFileDialog*>(widget))
                        dialog->reject();  // 兜底放行 exec()，用例按 timedOut 判失败
                }
            });
        }
    };
}

// 共享默认文件打开对话框（UiDialogs）：参数映射、确定/取消的结果三态语义。
class FileDialogTest : public QObject
{
    Q_OBJECT

private slots:
    void paramsMapToDialogProperties();
    void acceptReturnsSelectedPath();
    void cancelIsRejectedWithoutPath();
    void emptyParamsFallBackToAllFiles();
};

void FileDialogTest::paramsMapToDialogProperties()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    DialogProbe probe;
    probe.onShown = [](QFileDialog* dialog) { QMetaObject::invokeMethod(dialog, "reject", Qt::DirectConnection); };
    probe.arm();

    FileDialogFactory factory;
    const DialogResult result = factory.openDialog(nullptr, QJsonObject{
        { QStringLiteral("title"), QStringLiteral("Select import") },
        { QStringLiteral("filter"), QStringLiteral("CAD (*.dxf)") },
        { QStringLiteral("initialDir"), dir.path() },
    });

    QVERIFY(!probe.timedOut);
    QVERIFY(probe.dialog != nullptr);
    QCOMPARE(probe.windowTitle, QStringLiteral("Select import"));
    QCOMPARE(probe.nameFilters, QStringList{ QStringLiteral("CAD (*.dxf)") });
    QCOMPARE(probe.directory, dir.path());
    QVERIFY(probe.dontUseNative);
    QCOMPARE(int(result.status), int(DialogResult::Rejected));  // 定时器只关闭，未选文件
    QVERIFY(result.data.isEmpty());
}

void FileDialogTest::acceptReturnsSelectedPath()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("part.dxf"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write("dxf") > 0);

    DialogProbe probe;
    probe.onShown = [&path](QFileDialog* dialog) {
        dialog->selectFile(path);
        QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
    };
    probe.arm();

    FileDialogFactory factory;
    const DialogResult result = factory.openDialog(nullptr, QJsonObject{
        { QStringLiteral("filter"), QStringLiteral("CAD (*.dxf)") },
    });

    QVERIFY(!probe.timedOut);
    QVERIFY(probe.dialog != nullptr);
    QCOMPARE(int(result.status), int(DialogResult::Accepted));
    QCOMPARE(result.data.value(QStringLiteral("filePath")).toString(), path);
}

void FileDialogTest::cancelIsRejectedWithoutPath()
{
    DialogProbe probe;
    probe.onShown = [](QFileDialog* dialog) { QMetaObject::invokeMethod(dialog, "reject", Qt::DirectConnection); };
    probe.arm();

    FileDialogFactory factory;
    const DialogResult result = factory.openDialog(nullptr, {});

    QVERIFY(!probe.timedOut);
    QVERIFY(probe.dialog != nullptr);
    QCOMPARE(int(result.status), int(DialogResult::Rejected));
    QVERIFY(!result.data.contains(QStringLiteral("filePath")));
}

void FileDialogTest::emptyParamsFallBackToAllFiles()
{
    DialogProbe probe;
    probe.onShown = [](QFileDialog* dialog) { QMetaObject::invokeMethod(dialog, "reject", Qt::DirectConnection); };
    probe.arm();

    FileDialogFactory factory;
    const DialogResult result = factory.openDialog(nullptr, {});

    QVERIFY(!probe.timedOut);
    QVERIFY(probe.dialog != nullptr);
    QVERIFY(!probe.nameFilters.isEmpty());
    QVERIFY(probe.nameFilters.first().contains(QLatin1Char('*')));
    QCOMPARE(int(result.status), int(DialogResult::Rejected));
    QVERIFY(result.data.isEmpty());
}

QTEST_MAIN(FileDialogTest)

#include "tstFileDialog.moc"
