#pragma once

#include <memory>

#include <QString>
#include <QStringList>
#include <QWidget>

#include "UI/Dlg/PropertyModel.h"

class IPropertyEditTarget;
class PropertyInspectorWidget;

/**
 * @brief 侧栏属性面板宿主
 *
 * 视觉与编辑行为统一委托给 UICommon 的 PropertyInspectorWidget，
 * 与双击图元弹出的属性对话框共用同一套清单/编辑器实现。
 * 本类只负责把算法层模型、编辑目标与旧的工作台数据转接给该控件。
 */
namespace Apr
{
class PropertiesPanelWidget final : public QWidget
{
    Q_OBJECT

public:
    explicit PropertiesPanelWidget(QWidget* parent = nullptr);
    ~PropertiesPanelWidget() override;

public:
    enum class WorkbenchMode
    {
        Unknown,
        TwoD,
        ThreeD
    };

    struct PropertiesData
    {
        QString objectTitle;
        QStringList objectLines;
        WorkbenchMode mode{ WorkbenchMode::Unknown };
        QString documentType;
        QString documentStatus;
        QStringList modeSpecificFields;
    };

public:
    void setPropertiesData(const PropertiesData& data);
    void setWorkbenchMode(WorkbenchMode mode);
    void setObjectDetails(const QString& title, const QStringList& lines);
    void refresh();

    /// 设置属性模型（算法层产物）。面板仅作为该模型的消费者。
    void setPropertyModel(const PropertyModel& model);

    /// 设置编辑目标（算法层实现，负责应用修改并集成撤销）。
    void setEditTarget(std::shared_ptr<IPropertyEditTarget> target);

    /// 锁定态：禁用就地编辑，使属性面板与工具栏/菜单的锁定规则一致。
    void setLockState(bool locked);

signals:
    /// 某属性被成功编辑（已入撤销栈）。由绑定层监听并触发模型重建。
    void sigPropertyEdited();

protected:
    void changeEvent(QEvent* event) override;
    QSize sizeHint() const override;

private:
    PropertyModel buildFallbackModel() const;
    /// 兼容旧面板的顶层 "Object | <类型>" 行（既有回归基线依赖该字段）。
    PropertyModel withObjectRow(const PropertyModel& model) const;

private:
    PropertyInspectorWidget* m_inspector{ nullptr };
    PropertiesData m_data;
    PropertyModel m_model;
    bool m_hasModel{ false };
    std::shared_ptr<IPropertyEditTarget> m_editTarget;
    bool m_locked{ false };
};
}  // namespace Apr
