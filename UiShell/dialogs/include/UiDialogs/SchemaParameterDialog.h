#pragma once

#include <QDialog>
#include <QHash>
#include <QJsonObject>

#include "UiShell/Contract/AlgorithmSchema.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;
class QWidget;

namespace UiDialogs
{
    // 由算法 Schema 生成的基础参数对话框；不认识任何具体 CAD 图元或算法类型。
    class SchemaParameterDialog : public QDialog
    {
        Q_OBJECT

    public:
        explicit SchemaParameterDialog(AA::AlgorithmDescriptor descriptor,
            QJsonObject initialValues = {},
            QWidget* parent = nullptr);

        QJsonObject values() const { return m_values; }

    public slots:
        void accept() override;

    private:
        QJsonObject collectValues() const;
        void updateVisibility();
        void showValidationError(const AA::AlgorithmValidationResult& result);

        AA::AlgorithmDescriptor m_descriptor;
        AA::AlgorithmCatalog m_catalog;
        QJsonObject m_values;
        QHash<QString, QWidget*> m_editors;
        QHash<QString, QLabel*> m_labels;
        QLabel* m_errorLabel = nullptr;
    };
}  // namespace UiDialogs
