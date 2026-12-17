#pragma once

// UiCad 公共头的统一前置声明。
// 客户只需要这些名字即可声明自己的端口；完整定义按域包含对应头文件。

class QObject;
class ISelectionService;

namespace AA
{
class ICommandCatalog;
class ICommandInvoker;
class ICommandState;
} // namespace AA

namespace CadUi
{
class IDocumentService;
class IPropertyTarget;
class IImportExport;
class IViewService;
class ISafetyService;
class IKitFactory;
class Services;

struct ImportRequest;
struct ImportResult;
struct ViewRequest;
} // namespace CadUi
