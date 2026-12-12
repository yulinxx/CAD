#pragma once

#include "ISceneBindingPort.h"

namespace AprX
{
    class NullSceneBindingPort final : public ISceneBindingPort
    {
    public:
        bool isConnected() const override { return false; }
        void setChangeHandler(ChangeHandler) override {}
        void setActiveDocument(const QString&, bool) override {}
        QVariantList sceneItems(bool) const override { return {}; }
        QVariantList propertyItems(bool) const override { return {}; }
        QString selectionSummary(bool) const override { return {}; }
        void select(const QString&, bool, bool) override {}
        void setVisible(const QString&, bool, bool) override {}
        void setLocked(const QString&, bool, bool) override {}
        void rename(const QString&, const QString&, bool) override {}
        bool setProperty(const QString&, const QVariant&, bool) override { return false; }
        void refresh() override {}
    };
}  // namespace AprX
