#pragma once

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include <memory>

#include "DocumentSceneStore.h"

namespace AprX
{
// 为一个文档组装命令注册器与导入/导出绑定。
//
// 每文档的导入/导出服务只绑定本文件的场景；共享的 state center / unit manager /
// 截图服务 / dispatcher 由 UiCad 端口提供，不接触组合根。
std::unique_ptr<IDocumentOperationBindings> createDocumentOperationBindings(
    DocumentSceneContext& context, const DocumentSharedServices& shared,
    DocumentSceneStore& store);
} // namespace AprX

#endif // APRILX_WITH_CAD_APPLICATION
