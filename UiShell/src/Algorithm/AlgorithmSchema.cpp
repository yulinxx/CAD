#include "UiShell/Contract/AlgorithmSchema.h"

#include <cmath>
#include <limits>
#include <utility>

namespace AA
{
    namespace
    {
        bool hasRange(const AlgorithmField& field)
        {
            return field.maximum > field.minimum;
        }

        bool isIntegerValue(const QJsonValue& value, double* number = nullptr)
        {
            if (!value.isDouble())
                return false;
            const double candidate = value.toDouble();
            if (!std::isfinite(candidate) || std::floor(candidate) != candidate)
                return false;
            if (number)
                *number = candidate;
            return true;
        }

        AlgorithmValidationResult validateField(const AlgorithmField& field, const QJsonObject& input,
            QJsonObject* normalized)
        {
            QJsonValue value = input.value(field.key);
            if (value.isUndefined())
                value = field.defaultValue;

            if (value.isUndefined() || value.isNull())
            {
                return AlgorithmValidationResult::failure(QStringLiteral("missing_parameter"),
                    QStringLiteral("Parameter is required"), field.key);
            }

            switch (field.type)
            {
            case AlgorithmFieldType::Integer:
            {
                double number = 0.0;
                if (!isIntegerValue(value, &number) || number < std::numeric_limits<int>::min()
                    || number > std::numeric_limits<int>::max())
                {
                    return AlgorithmValidationResult::failure(QStringLiteral("invalid_type"),
                        QStringLiteral("Integer parameter expected"), field.key);
                }
                if (hasRange(field) && (number < field.minimum || number > field.maximum))
                {
                    return AlgorithmValidationResult::failure(QStringLiteral("out_of_range"),
                        QStringLiteral("Parameter is outside its allowed range"), field.key);
                }
                normalized->insert(field.key, static_cast<int>(number));
                break;
            }
            case AlgorithmFieldType::Double:
            {
                if (!value.isDouble() || !std::isfinite(value.toDouble()))
                {
                    return AlgorithmValidationResult::failure(QStringLiteral("invalid_type"),
                        QStringLiteral("Numeric parameter expected"), field.key);
                }
                const double number = value.toDouble();
                if (hasRange(field) && (number < field.minimum || number > field.maximum))
                {
                    return AlgorithmValidationResult::failure(QStringLiteral("out_of_range"),
                        QStringLiteral("Parameter is outside its allowed range"), field.key);
                }
                normalized->insert(field.key, number);
                break;
            }
            case AlgorithmFieldType::Boolean:
                if (!value.isBool())
                {
                    return AlgorithmValidationResult::failure(QStringLiteral("invalid_type"),
                        QStringLiteral("Boolean parameter expected"), field.key);
                }
                normalized->insert(field.key, value.toBool());
                break;
            case AlgorithmFieldType::Enum:
            {
                if (!value.isString())
                {
                    return AlgorithmValidationResult::failure(QStringLiteral("invalid_type"),
                        QStringLiteral("Enum parameter expected"), field.key);
                }
                const QString candidate = value.toString();
                bool known = false;
                for (const AlgorithmEnumOption& option : field.options)
                {
                    if (option.value == candidate)
                    {
                        known = true;
                        break;
                    }
                }
                if (!known)
                {
                    return AlgorithmValidationResult::failure(QStringLiteral("unknown_enum"),
                        QStringLiteral("Enum value is not registered"), field.key);
                }
                normalized->insert(field.key, candidate);
                break;
            }
            }
            return AlgorithmValidationResult::success({});
        }
    }

    void AlgorithmCatalog::add(AlgorithmDescriptor descriptor)
    {
        if (!descriptor.id.isEmpty())
            m_descriptors.insert(descriptor.id, std::move(descriptor));
    }

    bool AlgorithmCatalog::contains(const QString& algorithmId) const
    {
        return m_descriptors.contains(algorithmId);
    }

    AlgorithmDescriptor AlgorithmCatalog::descriptor(const QString& algorithmId) const
    {
        return m_descriptors.value(algorithmId);
    }

    QVector<AlgorithmDescriptor> AlgorithmCatalog::descriptors() const
    {
        return m_descriptors.values().toVector();
    }

    AlgorithmValidationResult AlgorithmCatalog::validate(const QString& algorithmId,
        const QJsonObject& input) const
    {
        if (!m_descriptors.contains(algorithmId))
        {
            return AlgorithmValidationResult::failure(QStringLiteral("unknown_algorithm"),
                QStringLiteral("Algorithm descriptor not found"));
        }

        const AlgorithmDescriptor descriptor = m_descriptors.value(algorithmId);
        QJsonObject values;
        for (const AlgorithmField& field : descriptor.fields)
        {
            const AlgorithmValidationResult fieldResult = validateField(field, input, &values);
            if (!fieldResult.valid)
                return fieldResult;
        }
        if (descriptor.validateCombination)
        {
            const AlgorithmValidationResult combination = descriptor.validateCombination(values);
            if (!combination.valid)
                return combination;
        }
        return AlgorithmValidationResult::success(values);
    }
}  // namespace AA
