#include <QtTest>

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>

#include "UiCad/ProductInfo.h"

#include "UI/Service/ViewCaptureService.h"
#include "UI/Services/FileDialogService.h"

namespace
{
CadUi::ProductInfo aprilXInfo(const QString& dataRoot)
{
    return CadUi::ProductInfo{
        QStringLiteral("AprilX"),
        QStringLiteral("Org"),
        QStringLiteral("AprilX File"),
        QStringLiteral("AprilX/Screenshots"),
        dataRoot,
    };
}
} // namespace

class TstProductInfo : public QObject
{
    Q_OBJECT

private slots:
    void fileFiltersUseProductInfo();
    void screenshotDirUsesProductInfo();
};

void TstProductInfo::fileFiltersUseProductInfo()
{
    FileDialogService::setProductInfo(aprilXInfo(QString()));

    const QString openFilter = FileDialogService::openFileFilter();
    QVERIFY2(openFilter.contains(QStringLiteral("AprilX")), qPrintable(openFilter));
    QVERIFY2(!openFilter.contains(QStringLiteral("April 2D")), qPrintable(openFilter));

    const QString saveFilter = FileDialogService::saveFileFilter();
    QVERIFY2(saveFilter.contains(QStringLiteral("AprilX")), qPrintable(saveFilter));
    QVERIFY2(!saveFilter.contains(QStringLiteral("April 2D")), qPrintable(saveFilter));
}

void TstProductInfo::screenshotDirUsesProductInfo()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    FileDialogService::setProductInfo(aprilXInfo(tmp.path()));

    Ui::ViewCaptureService capture;
    QImage image(2, 2, QImage::Format_ARGB32);
    image.fill(Qt::red);
    Ui::CaptureRequest request;
    request.autoSave = true;

    const QString path = capture.saveImage(image, request, false);
    QVERIFY2(path.contains(QStringLiteral("AprilX")), qPrintable(path));
    QVERIFY2(!path.contains(QStringLiteral("April 2D")), qPrintable(path));
    QVERIFY2(path.startsWith(tmp.path()), qPrintable(path));
    QVERIFY(QFileInfo::exists(path));
    QFile::remove(path);
}

QTEST_MAIN(TstProductInfo)
#include "tstProductInfo.moc"
