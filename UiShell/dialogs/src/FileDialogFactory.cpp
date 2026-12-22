#include "UiDialogs/FileDialogs.h"

#include <QCoreApplication>
#include <QFileDialog>
#include <QUrl>

namespace AA::filedialog
{
    DialogResult FileDialogFactory::openDialog(QWidget* parent, const QJsonObject& params)
    {
        // 工厂负责数据（params → 对话框配置）与结果映射（关闭方式 → DialogResult）。
        const auto text = [&params](const char* key) {
            return params.value(QString::fromLatin1(key)).toString();
        };

        QFileDialog dialog(parent);
        dialog.setOption(QFileDialog::DontUseNativeDialog, true);
        dialog.setAcceptMode(QFileDialog::AcceptOpen);

        const QString title = text(Param::Title);
        if (!title.isEmpty())
            dialog.setWindowTitle(title);

        const QString filter = text(Param::Filter);
        dialog.setNameFilter(filter.isEmpty() ? QCoreApplication::translate("FileDialog", "All Files (*)")
                                              : filter);

        const QString initialDir = text(Param::InitialDir);
        if (!initialDir.isEmpty())
            dialog.setDirectoryUrl(QUrl::fromLocalFile(initialDir));

        DialogResult result;
        if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty())
        {
            result.status = DialogResult::Accepted;
            result.data.insert(QString::fromLatin1(Result::FilePath), dialog.selectedFiles().constFirst());
        }
        else
        {
            result.status = DialogResult::Rejected;
        }
        return result;
    }
}  // namespace AA::filedialog

    AA::DialogDescriptor AA::filedialog::FileDialogFactory::descriptor() const
    {
        AA::DialogDescriptor descriptor;
        descriptor.paramTypes = QJsonObject{
            { QString::fromLatin1(Param::Title), QStringLiteral("string") },
            { QString::fromLatin1(Param::Filter), QStringLiteral("string") },
            { QString::fromLatin1(Param::InitialDir), QStringLiteral("string") },
        };
        descriptor.resultTypes = QJsonObject{
            { QString::fromLatin1(Result::FilePath), QStringLiteral("string") },
        };
        descriptor.requiredResults = { QString::fromLatin1(Result::FilePath) };
        return descriptor;
    }
