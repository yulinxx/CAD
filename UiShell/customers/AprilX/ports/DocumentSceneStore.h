#pragma once

// S3 过渡：AprilX 多文档场景核心已迁入 UiCad；此处保留命名兼容别名。
#include "UiCad/src/MultiDoc/DocumentSceneStore.h"
#include "../model/DocumentLifecycle.h"
#include "../model/IDocumentIdentitySource.h"

namespace AprX
{
using CadUi::DocumentExportRequestInternal;
using DocumentExportRequest = CadUi::DocumentExportRequestInternal; // 兼容旧名
using CadUi::IDocumentExportBinding;
using CadUi::IDocumentOperationBindings;
using CadUi::DocumentSceneContext;
using CadUi::DocumentSharedServices;
using CadUi::DocumentSceneStore;
using CadUi::UndoRedoObserverBridge;
} // namespace AprX
