#pragma once

class ImportDispatcher;
class ExportDispatcher;
class UiStateCenter;
class UnitManager;

namespace Ui
{
class ViewCaptureService;
} // namespace Ui

namespace CadUi
{
class Services;

// 每文档命令注册需要的应用级共享服务。
//
// 客户命令注册器（Edit/View operation registries）需要这些具体对象，但不应接触
// UiCad 的组合根。UiCad 负责解析并返回指针；未接线时所有字段为空。
struct DocumentOperationServices
{
    UiStateCenter* stateCenter = nullptr;
    UnitManager* unitManager = nullptr;
    Ui::ViewCaptureService* captureService = nullptr;
    ImportDispatcher* importDispatcher = nullptr;
    ExportDispatcher* exportDispatcher = nullptr;
};

// 从服务聚合解析共享服务；实现留在 UiCad 内部。
// 注意：导入/导出必须用 dispatcher 为每个文档建立自己的服务，
// 不能把根文档的导入服务直接拿来用（多文档下会写错文档）。
DocumentOperationServices documentOperationServices(Services& services);
} // namespace CadUi
