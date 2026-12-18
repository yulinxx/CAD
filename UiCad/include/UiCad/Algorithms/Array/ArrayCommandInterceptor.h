#pragma once

#include <QJsonObject>
#include <QString>
#include <QVariantMap>

#include <functional>

#include "UiShell/Contract/AlgorithmSchema.h"

class QWidget;

namespace CadUi
{
    class AprilWorkbench;

    // 仅拦截 April 2D 阵列；其他命令返回 false，继续走原命令出口。
    class ArrayCommandInterceptor
    {
    public:
        struct Request
        {
            QJsonObject parameters;
            bool hasExplicitParameters = false;
        };

        using Submit = std::function<void(const QJsonObject&)>;
        using DialogFactory = std::function<QJsonObject(const AA::AlgorithmDescriptor&,
            const QJsonObject& initial, bool* accepted)>;
        using ErrorSink = std::function<void(const QString& message)>;

        ArrayCommandInterceptor();

        void setEnabled(bool enabled) { m_enabled = enabled; }
        bool isEnabled() const { return m_enabled; }

        void setDescriptor(AA::AlgorithmDescriptor descriptor) { m_descriptor = std::move(descriptor); }
        void setSubmit(Submit submit) { m_submit = std::move(submit); }
        void setDialogFactory(DialogFactory factory) { m_dialogFactory = std::move(factory); }
        void setErrorSink(ErrorSink sink) { m_errorSink = std::move(sink); }

        bool dispatch(const QString& commandId, const QVariantMap& params);

        static bool parseRequest(const QVariantMap& params, Request* request);

    private:
        bool m_enabled = false;
        AA::AlgorithmDescriptor m_descriptor;
        Submit m_submit;
        DialogFactory m_dialogFactory;
        ErrorSink m_errorSink;
    };
}  // namespace CadUi
