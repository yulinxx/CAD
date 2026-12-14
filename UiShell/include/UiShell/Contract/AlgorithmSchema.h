#pragma once

// 算法描述与参数 Schema：只使用 QtCore 值类型，Shell、客户 UI 和脚本均可查询。

#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <utility>

#include "UiShell/Export.h"

namespace AA
{
    enum class AlgorithmFieldType
    {
        Integer,
        Double,
        Boolean,
        Enum
    };

    struct AlgorithmEnumOption
    {
        QString value;
        QString text;
    };

    struct AlgorithmField
    {
        QString key;
        QString label;
        AlgorithmFieldType type = AlgorithmFieldType::Integer;
        QJsonValue defaultValue;
        double minimum = 0.0;
        double maximum = 0.0;
        int decimals = 3;
        QString unit;
        QString visibleWhenKey;
        QStringList visibleWhenValues;
        QVector<AlgorithmEnumOption> options;
    };

    struct AlgorithmValidationResult
    {
        bool valid = true;
        QString errorCode;
        QString errorMessage;
        QString fieldKey;
        QJsonObject values;

        static AlgorithmValidationResult success(QJsonObject values)
        {
            AlgorithmValidationResult result;
            result.values = std::move(values);
            return result;
        }

        static AlgorithmValidationResult failure(QString code, QString message, QString key = {})
        {
            AlgorithmValidationResult result;
            result.valid = false;
            result.errorCode = std::move(code);
            result.errorMessage = std::move(message);
            result.fieldKey = std::move(key);
            return result;
        }
    };

    struct AlgorithmDescriptor
    {
        QString id;
        QString name;
        QString description;
        QVector<AlgorithmField> fields;
        // 可选的跨字段校验；单字段类型、枚举和范围仍由目录统一处理。
        std::function<AlgorithmValidationResult(const QJsonObject&)> validateCombination;
    };

    class UI_SHELL_API AlgorithmCatalog
    {
    public:
        AlgorithmCatalog() = default;

        void add(AlgorithmDescriptor descriptor);
        bool contains(const QString& algorithmId) const;
        AlgorithmDescriptor descriptor(const QString& algorithmId) const;
        QVector<AlgorithmDescriptor> descriptors() const;

        AlgorithmValidationResult validate(const QString& algorithmId, const QJsonObject& input) const;

    private:
        QHash<QString, AlgorithmDescriptor> m_descriptors;
    };
}  // namespace AA
