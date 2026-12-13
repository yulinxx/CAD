#pragma once

#include "ISceneBindingPort.h"

namespace AprX
{
    class NullSceneBindingPort final : public ISceneBindingPort
    {
    public:
        bool isConnected() const override { return false; }
        void setChangeHandler(ChangeHandler) override {}
        QVariantList sceneItems() const override { return {}; }
        QVariantList propertyItems() const override { return {}; }
        int selectedCount() const override { return 0; }
        QString selectionSummary() const override { return {}; }
        void select(const QString&, bool) override {}
        void setVisible(const QString&, bool) override {}
        void setLocked(const QString&, bool) override {}
        void rename(const QString&, const QString&) override {}
        bool setProperty(const QString&, const QVariant&) override { return false; }
        void refresh() override {}
    };
}  // namespace AprX
