#pragma once

class QWidget;

namespace CadUi
{
class Services;

// 创建右侧图层色块条：内部绑定 ILayerService，并处理单击/双击语义。
// 返回的控件归 parent 所有。
QWidget* createLayerColorBar(QWidget* parent, Services& services);
} // namespace CadUi
