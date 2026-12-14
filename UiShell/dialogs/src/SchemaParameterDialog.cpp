#include "UiDialogs/SchemaParameterDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <limits>

namespace UiDialogs
{
    namespace
    {
        constexpr int kIntegerMaximum = 1000000;
        constexpr double kDoubleMaximum = 1.0e12;

        bool isVisible(const AA::AlgorithmField& field, const QJsonObject& values)
        {
            if (field.visibleWhenKey.isEmpty())
                return true;
            const QJsonValue value = values.value(field.visibleWhenKey);
            QString current = value.toString();
            if (value.isBool())
                current = value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
            return field.visibleWhenValues.contains(current);
        }
    }

    SchemaParameterDialog::SchemaParameterDialog(AA::AlgorithmDescriptor descriptor,
        QJsonObject initialValues, QWidget* parent)
        : QDialog(parent)
        , m_descriptor(std::move(descriptor))
    {
        // 单字段校验也复用目录实现，避免表单与程序化调用出现两套规则。
        m_catalog.add(m_descriptor);
        const AA::AlgorithmValidationResult initial = m_catalog.validate(m_descriptor.id, initialValues);
        m_values = initial.valid ? initial.values : QJsonObject();

        setWindowTitle(m_descriptor.name);
        setMinimumWidth(380);

        auto* root = new QVBoxLayout(this);
        if (!m_descriptor.description.isEmpty())
        {
            auto* description = new QLabel(m_descriptor.description, this);
            description->setWordWrap(true);
            root->addWidget(description);
        }

        auto* form = new QFormLayout();
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        for (const AA::AlgorithmField& field : m_descriptor.fields)
        {
            QWidget* editor = nullptr;
            switch (field.type)
            {
            case AA::AlgorithmFieldType::Integer:
            {
                auto* spin = new QSpinBox(this);
                const int minimum = field.maximum > field.minimum
                    ? static_cast<int>(field.minimum) : -kIntegerMaximum;
                const int maximum = field.maximum > field.minimum
                    ? static_cast<int>(field.maximum) : kIntegerMaximum;
                spin->setRange(minimum, maximum);
                spin->setValue(m_values.value(field.key).toInt(field.defaultValue.toInt()));
                editor = spin;
                break;
            }
            case AA::AlgorithmFieldType::Double:
            {
                auto* spin = new QDoubleSpinBox(this);
                const double minimum = field.maximum > field.minimum ? field.minimum : -kDoubleMaximum;
                const double maximum = field.maximum > field.minimum ? field.maximum : kDoubleMaximum;
                spin->setRange(minimum, maximum);
                spin->setDecimals(field.decimals);
                if (!field.unit.isEmpty())
                    spin->setSuffix(QStringLiteral(" %1").arg(field.unit));
                spin->setValue(m_values.value(field.key).toDouble(field.defaultValue.toDouble()));
                editor = spin;
                break;
            }
            case AA::AlgorithmFieldType::Boolean:
            {
                auto* check = new QCheckBox(this);
                check->setChecked(m_values.value(field.key).toBool(field.defaultValue.toBool()));
                editor = check;
                break;
            }
            case AA::AlgorithmFieldType::Enum:
            {
                auto* combo = new QComboBox(this);
                for (const AA::AlgorithmEnumOption& option : field.options)
                    combo->addItem(option.text.isEmpty() ? option.value : option.text, option.value);
                const QString current = m_values.value(field.key).toString(field.defaultValue.toString());
                const int index = combo->findData(current);
                if (index >= 0)
                    combo->setCurrentIndex(index);
                editor = combo;
                break;
            }
            }

            if (!editor)
                continue;

            editor->setObjectName(QStringLiteral("schemaEditor_") + field.key);
            auto* label = new QLabel(field.label, this);
            label->setObjectName(QStringLiteral("schemaLabel_") + field.key);
            m_editors.insert(field.key, editor);
            m_labels.insert(field.key, label);
            form->addRow(label, editor);

            if (field.type == AA::AlgorithmFieldType::Enum && field.key == QStringLiteral("type"))
            {
                auto* combo = qobject_cast<QComboBox*>(editor);
                connect(combo, &QComboBox::currentIndexChanged, this, [this](int) {
                    updateVisibility();
                });
            }
            else if (field.type == AA::AlgorithmFieldType::Boolean)
            {
                auto* check = qobject_cast<QCheckBox*>(editor);
                connect(check, &QCheckBox::toggled, this, [this](bool) {
                    updateVisibility();
                });
            }
        }
        root->addLayout(form);

        m_errorLabel = new QLabel(this);
        m_errorLabel->setObjectName(QStringLiteral("schemaError"));
        m_errorLabel->setWordWrap(true);
        m_errorLabel->setStyleSheet(QStringLiteral("color: #c0392b;"));
        m_errorLabel->hide();
        root->addWidget(m_errorLabel);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        connect(buttons, &QDialogButtonBox::accepted, this, &SchemaParameterDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        root->addWidget(buttons);

        updateVisibility();
    }

    QJsonObject SchemaParameterDialog::collectValues() const
    {
        QJsonObject values;
        for (const AA::AlgorithmField& field : m_descriptor.fields)
        {
            QWidget* editor = m_editors.value(field.key, nullptr);
            if (!editor)
                continue;

            switch (field.type)
            {
            case AA::AlgorithmFieldType::Integer:
                values.insert(field.key, qobject_cast<QSpinBox*>(editor)->value());
                break;
            case AA::AlgorithmFieldType::Double:
                values.insert(field.key, qobject_cast<QDoubleSpinBox*>(editor)->value());
                break;
            case AA::AlgorithmFieldType::Boolean:
                values.insert(field.key, qobject_cast<QCheckBox*>(editor)->isChecked());
                break;
            case AA::AlgorithmFieldType::Enum:
                values.insert(field.key, qobject_cast<QComboBox*>(editor)->currentData().toString());
                break;
            }
        }
        return values;
    }

    void SchemaParameterDialog::updateVisibility()
    {
        const QJsonObject values = collectValues();
        QHash<QString, bool> visible;
        for (const AA::AlgorithmField& field : m_descriptor.fields)
            visible.insert(field.key, UiDialogs::isVisible(field, values));

        // 控制字段被其他条件隐藏时，依赖它的下级字段也必须隐藏。
        // 多轮传播支持多级依赖；字段数有限，循环依赖至多处理字段数轮。
        for (int pass = 0; pass < m_descriptor.fields.size(); ++pass)
        {
            bool changed = false;
            for (const AA::AlgorithmField& field : m_descriptor.fields)
            {
                if (field.visibleWhenKey.isEmpty() || !visible.value(field.key, true))
                    continue;
                if (!visible.value(field.visibleWhenKey, true))
                {
                    visible.insert(field.key, false);
                    changed = true;
                }
            }
            if (!changed)
                break;
        }

        for (const AA::AlgorithmField& field : m_descriptor.fields)
        {
            const bool isFieldVisible = visible.value(field.key, true);
            if (QWidget* editor = m_editors.value(field.key, nullptr))
                editor->setVisible(isFieldVisible);
            if (QLabel* label = m_labels.value(field.key, nullptr))
                label->setVisible(isFieldVisible);
        }
    }

    void SchemaParameterDialog::showValidationError(const AA::AlgorithmValidationResult& result)
    {
        QString message = result.errorMessage;
        if (!result.fieldKey.isEmpty())
        {
            for (const AA::AlgorithmField& field : m_descriptor.fields)
            {
                if (field.key == result.fieldKey)
                {
                    message = QStringLiteral("%1: %2").arg(field.label, message);
                    if (QWidget* editor = m_editors.value(field.key, nullptr))
                        editor->setFocus();
                    break;
                }
            }
        }
        m_errorLabel->setText(message);
        m_errorLabel->show();
    }

    void SchemaParameterDialog::accept()
    {
        const AA::AlgorithmValidationResult result = m_catalog.validate(m_descriptor.id, collectValues());
        if (!result.valid)
        {
            showValidationError(result);
            return;
        }
        m_values = result.values;
        QDialog::accept();
    }
}  // namespace UiDialogs
