#pragma once

class QWidget;

namespace CadUi
{
class Services;

// 共享图层面板 kit：构造右侧图层色块条并在 UiCad 内部完成数据源与图层端口接线。
// 客户只拿 QWidget*，不直接接触 LayerManager / QtLayerManagerBridge。
QWidget* createLayerColorBar(QWidget* parent, Services& services);
}  // namespace CadUi
