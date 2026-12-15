/**
 * @file UiPropertiesPanel.cpp
 * @brief 侧栏属性面板：转接模型/编辑目标到统一的 PropertyInspectorWidget
 */
#include "PropertiesPanelWidget.h"
#include "../../_compat/CadPortsAliases.h"

#include "../../_compat/CadPortsAliases.h"

#include <utility>

#include <QEvent>
#include <QVBoxLayout>

#include "UiCad/Kit/Properties.h"
#include "UiCad/Kit/Widgets.h"

Apr::PropertiesPanelWidget::PropertiesPanelWidget(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    // 与场景树面板保持一致：内容贴边
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_inspector = new PropertyInspectorWidget(this);
    m_inspector->setObjectName(QStringLiteral("panel:inspectorView"));
    connect(m_inspector, &PropertyInspectorWidget::sigPropertyEdited,
        this, &Apr::PropertiesPanelWidget::sigPropertyEdited);
    layout->addWidget(m_inspector);

    refresh();
}

Apr::PropertiesPanelWidget::~PropertiesPanelWidget() = default;

void Apr::PropertiesPanelWidget::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange && m_inspector)
    {
        m_inspector->retranslateUi();
    }
    QWidget::changeEvent(event);
}

QSize Apr::PropertiesPanelWidget::sizeHint() const
{
    QSize hint = QWidget::sizeHint();
    // 常显编辑器需要比旧树形清单更宽的行内空间；给字段名和数值都留出余量。
    hint.setWidth(300);
    return hint;
}

void Apr::PropertiesPanelWidget::setEditTarget(std::shared_ptr<IPropertyEditTarget> target)
{
    m_editTarget = std::move(target);
    if (m_inspector)
    {
        m_inspector->setEditTarget(m_editTarget);
    }
}

void Apr::PropertiesPanelWidget::setLockState(bool locked)
{
    if (m_locked == locked)
    {
        return;
    }
    m_locked = locked;
    if (m_inspector)
    {
        m_inspector->setLocked(locked);
    }
}

void Apr::PropertiesPanelWidget::setPropertiesData(const PropertiesData& data)
{
    m_data = data;
    if (!m_hasModel)
    {
        refresh();
    }
}

void Apr::PropertiesPanelWidget::setWorkbenchMode(WorkbenchMode mode)
{
    m_data.mode = mode;
    if (!m_hasModel)
    {
        refresh();
    }
}

void Apr::PropertiesPanelWidget::setObjectDetails(const QString& title, const QStringList& lines)
{
    m_data.objectTitle = title;
    m_data.objectLines = lines;
    if (!m_hasModel)
    {
        refresh();
    }
}

void Apr::PropertiesPanelWidget::setPropertyModel(const PropertyModel& model)
{
    m_model = model;
    m_hasModel = true;
    if (m_inspector)
    {
        m_inspector->setPropertyModel(withObjectRow(m_model));
    }
}

void Apr::PropertiesPanelWidget::refresh()
{
    if (!m_inspector)
    {
        return;
    }
    if (m_hasModel)
    {
        m_inspector->setPropertyModel(withObjectRow(m_model));
    }
    else
    {
        m_inspector->setPropertyModel(withObjectRow(buildFallbackModel()));
    }
}

PropertyModel Apr::PropertiesPanelWidget::withObjectRow(const PropertyModel& model) const
{
    PropertyModel out = model;
    if (!out.hasSelection || out.typeName.isEmpty())
    {
        return out;
    }

    for (const PropertyItem& item : out.items)
    {
        if (item.name == tr("Object"))
        {
            return out;
        }
    }

    PropertyItem row;
    // 分组键必须与各 Provider 生成的字面量一致，否则翻译后会多出一个分组。
    row.category = QStringLiteral("General");
    row.name = tr("Object");
    row.value = out.typeName;
    row.editType = PropertyEditType::ReadOnly;
    out.items.prepend(row);
    return out;
}

PropertyModel Apr::PropertiesPanelWidget::buildFallbackModel() const
{
    PropertyModel model;
    model.typeName = m_data.objectTitle;

    const bool hasData = !m_data.objectTitle.isEmpty() || !m_data.objectLines.isEmpty()
        || !m_data.documentType.isEmpty() || !m_data.documentStatus.isEmpty()
        || !m_data.modeSpecificFields.isEmpty();
    if (!hasData)
    {
        return model;
    }

    model.hasSelection = true;

    if (!m_data.documentType.isEmpty())
    {
        model.items.append(
            { tr("Document"), tr("Document"), m_data.documentType, {}, false, PropertyEditType::ReadOnly, {} });
    }
    if (!m_data.documentStatus.isEmpty())
    {
        model.items.append(
            { tr("Status"), tr("Status"), m_data.documentStatus, {}, false, PropertyEditType::ReadOnly, {} });
    }

    for (const QString& field : m_data.modeSpecificFields)
    {
        const int colon = field.indexOf(QLatin1Char(':'));
        if (colon > 0)
        {
            model.items.append({ tr("General"), field.left(colon).trimmed(), field.mid(colon + 1).trimmed(), {},
                false, PropertyEditType::ReadOnly, {} });
        }
        else
        {
            model.items.append({ tr("Details"), tr("Detail"), field, {}, false, PropertyEditType::ReadOnly, {} });
        }
    }

    for (const QString& line : m_data.objectLines)
    {
        model.items.append({ tr("Details"), tr("Detail"), line, {}, false, PropertyEditType::ReadOnly, {} });
    }

    return model;
}
