#include "Services/ViewAdapter.h"

#include <utility>

namespace CadUi
{
ViewAdapter::ViewAdapter(RefreshCallback refresh, ApplyCallback applyView)
    : m_refresh(std::move(refresh))
    , m_applyView(std::move(applyView))
{
}

void ViewAdapter::refresh(int documentId)
{
    m_refresh(documentId);
}

void ViewAdapter::applyView(const ViewRequest& request)
{
    m_applyView(request);
}
} // namespace CadUi
