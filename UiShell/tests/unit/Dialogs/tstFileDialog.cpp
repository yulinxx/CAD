#include <QtTest/QtTest>

#include <QApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QEvent>
#include <QFileDialog>
#include <QFile>
#include <QJsonObject>
#include <QPointer>
#include <QTimer>
#include <QTemporaryDir>

#include "UiDialogs/FileDialogs.h"

using namespace AA;
using namespace AA::filedialog;

namespace
{
    // 工厂内部 exec() 会阻塞：探针以事件过滤器监听对话框的 Show 事件，
    // 无论对话框何时出现（并行 ctest 负载下可能很晚）都能立即捕获；
    // 轮询窗口一旦错过迟到者，exec() 就会永久阻塞到全局 watchdog。
    // 兜底：30s 内仍未捕获则置 timedOut 并关掉任何已出现的模态对话框，
    // 让 exec() 返回、用例显式失败，而不是挂死。
    struct DialogProbe : QObject
    {
        QFileDialog* dialog = nullptr;
        QString windowTitle;
        QStringList nameFilters;
        QString directory;
        bool dontUseNative = false;
        bool timedOut = false;
        std::function<void(QFileDialog*)> onShown;

        ~DialogProbe() override
        {
            if (qApp)
                qApp->removeEventFilter(this);
        }

        void arm()
        {
            qApp->installEventFilter(this);
            // 看门狗只兜底放行：事件过滤器正常路径下会先捕获。
            QPointer<DialogProbe> guard(this);
            QTimer::singleShot(30000, qApp, [guard]() {
                if (!guard || guard->dialog)
                    return;
                guard->timedOut = true;
                for (QWidget* widget : QApplication::topLevelWidgets())
                {
                    if (auto* fileDialog = qobject_cast<QFileDialog*>(widget))
                        fileDialog->reject();  // 放行 exec()，用例按 timedOut 判失败
                    else if (auto* modal = qobject_cast<QDialog*>(widget);
                             modal && modal->isModal() && modal->isVisible())
                        modal->reject();  // 意外模态框也不能让 exec() 悬挂
                }
            });
        }

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if (dialog || event->type() != QEvent::Show)
                return QObject::eventFilter(watched, event);
            auto* fileDialog = qobject_cast<QFileDialog*>(watched);
            if (!fileDialog)
                return QObject::eventFilter(watched, event);
            dialog = fileDialog;
            windowTitle = fileDialog->windowTitle();
            nameFilters = fileDialog->nameFilters();
            directory = fileDialog->directory().absolutePath();
            dontUseNative = fileDialog->testOption(QFileDialog::DontUseNativeDialog);
            if (onShown)
            {
                // 延迟到 exec() 的事件循环启动后执行：Show 事件期间 accept()/reject()
                // 可能被吞掉，导致阻塞循环永不退出。
                QPointer<QFileDialog> captured(fileDialog);
                const auto action = onShown;
                QTimer::singleShot(0, qApp, [captured, action]() {
                    if (captured)
                        action(captured);
                });
            }
            return QObject::eventFilter(watched, event);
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
