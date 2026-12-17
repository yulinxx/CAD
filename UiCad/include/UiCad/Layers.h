#pragma once

class QObject;
class QWidget;

namespace CadUi
{
class ILayerService
{
public:
    virtual ~ILayerService() = default;
    virtual QObject* changeNotifier() = 0;
    virtual int currentLayerId() const = 0;
    virtual bool setCurrentLayer(int layerId) = 0;
    // 无选中：选中该层全部图元；有选中：把选中图元移动到该层。
    virtual bool applyLayerActivation(int layerId) = 0;
    virtual void openLayerManager(QWidget* parent) = 0;
};
} // namespace CadUi
