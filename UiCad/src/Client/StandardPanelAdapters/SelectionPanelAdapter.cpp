#include "Client/StandardPanelAdapters/SelectionPanelAdapter.h"

#include "UiCad/Services.h"
#include "UiCad/View.h"

#include <QByteArray>

#include <vector>

namespace CadUi
{
namespace
{
// ISelectionService 的 POD 访问器：原样收集字符串 id，供面板展示模型使用。
void collectSelectedIdString(const char* id, void* context)
{
    if (id)
        static_cast<QStringList*>(context)->append(QString::fromUtf8(id));
}
} // namespace

SelectionPanelAdapter::SelectionPanelAdapter(Services& services)
    : m_services(services)
{
}

std::unique_ptr<ISelectionSubscription> SelectionPanelAdapter::subscribeSelectionChanged(
    std::function<void()> handler)
{
    return m_services.selectionEvents().subscribeSelectionChanged(std::move(handler));
}

QStringList SelectionPanelAdapter::selectedEntityIds() const
{
    QStringList ids;
    m_services.selection().visitSelectedIds(&collectSelectedIdString, &ids);
    return ids;
}

void SelectionPanelAdapter::setSelectedEntityIds(const QStringList& ids)
{
    ISelectionService& selection = m_services.selection();
    if (ids.isEmpty())
    {
        selection.clear();
        return;
    }

    std::vector<QByteArray> utf8;
    utf8.reserve(static_cast<std::size_t>(ids.size()));
    for (const QString& id : ids)
        utf8.push_back(id.toUtf8());

    std::vector<const char*> raw;
    raw.reserve(utf8.size());
    for (const QByteArray& id : utf8)
        raw.push_back(id.constData());
    selection.selectMultiple(raw.data(), raw.size());
}

void SelectionPanelAdapter::notifySelectionChanged()
{
    m_services.selectionEvents().notifySelectionChanged();
}

void SelectionPanelAdapter::setThreeD(bool threeD)
{
    m_services.view().setThreeD(threeD);
}

bool SelectionPanelAdapter::isThreeD() const
{
    return m_services.view().isThreeD();
}

std::unique_ptr<ISelectionPanel> createSelectionPanelAdapter(Services& services)
{
    return std::make_unique<SelectionPanelAdapter>(services);
}
} // namespace CadUi
