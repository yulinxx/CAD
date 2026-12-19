#pragma once

#include <QStringList>

#include <functional>
#include <memory>

#include "UiCad/Layers.h"
#include "UiCad/Properties.h"
#include "UiCad/Selection.h"

class QWidget;

namespace CadUi
{
class Services;

// 面板侧窄接口（客户面板只依赖这些接口，不感知引擎/图层管理器）：
//   - IPropertyPanel：属性模型与编辑目标；
//   - ILayerPanel：图层切换、激活、管理器与变更订阅；
//   - ISelectionPanel：统一选择通知、选择集读写与视口形态。
class IPropertyPanel
{
public:
    virtual ~IPropertyPanel() = default;
    virtual PropertyModel buildPropertyModel(const QStringList& ids) const = 0;
    virtual std::shared_ptr<IPropertyEditTarget> createEditTarget(const QStringList& ids) = 0;
};

class ILayerPanel
{
public:
    virtual ~ILayerPanel() = default;
    // 创建右侧图层色块条（内部经 UiCad/Kit/Layers 完成数据源与交互接线）。
    virtual QWidget* createColorBar(QWidget* parent) = 0;
    virtual int currentLayerId() const = 0;
    virtual bool setCurrentLayer(int layerId) = 0;
    virtual bool applyLayerActivation(int layerId) = 0;
    virtual void openLayerManager(QWidget* parent) = 0;
    virtual std::unique_ptr<ILayerSubscription> subscribeChanged(std::function<void()> handler) = 0;
};

class ISelectionPanel
{
public:
    virtual ~ISelectionPanel() = default;
    virtual std::unique_ptr<ISelectionSubscription> subscribeSelectionChanged(std::function<void()> handler) = 0;
    virtual QStringList selectedEntityIds() const = 0;
    virtual void setSelectedEntityIds(const QStringList& ids) = 0;
    virtual void notifySelectionChanged() = 0;
    virtual void setThreeD(bool threeD) = 0;
    virtual bool isThreeD() const = 0;
};

// 标准适配器工厂：全部转发 Services 的对应域接口。
std::unique_ptr<IPropertyPanel> createPropertyPanelAdapter(Services& services);
std::unique_ptr<ILayerPanel> createLayerPanelAdapter(Services& services);
std::unique_ptr<ISelectionPanel> createSelectionPanelAdapter(Services& services);
} // namespace CadUi
