#include "UiCad/Ports/DocumentOperations.h"

#include "Services/CompositionPorts.h"
#include "UiCad/Services.h"

namespace CadUi
{
DocumentOperationServices documentOperationServices(Services& services)
{
    DocumentOperationServices result;
    auto* ports = dynamic_cast<CompositionPorts*>(&services);
    if (!ports)
        return result;
    result.stateCenter = ports->stateCenter();
    result.unitManager = ports->unitManager();
    result.captureService = ports->captureService();
    result.importDispatcher = ports->importDispatcher();
    result.exportDispatcher = ports->exportDispatcher();
    return result;
}
} // namespace CadUi
