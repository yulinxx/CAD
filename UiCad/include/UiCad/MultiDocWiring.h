#pragma once

#include <QString>

#include <functional>

namespace CadUi
{
class Services;
class IMultiDocumentHost;

// 受控装配入口（AprilX 过渡用）：把外部文档身份源绑定到 MultiDoc 服务，
// 使多文档宿主/场景绑定与客户文档管理器共享活动文档判定。
// 仅内部/组合层使用；不暴露 Engine 类型。
void bindMultiDocumentIdentity(Services& services,
                               std::function<QString()> activeId,
                               std::function<bool(const QString&)> contains,
                               std::function<bool(const QString&)> isThreeD);

// 受控装配入口：同步外部文档 id 列表与活动/维度状态到 MultiDoc 服务。
void syncMultiDocumentState(Services& services,
                            const QStringList& ids,
                            const QString& activeId,
                            const std::function<bool(const QString&)>& isThreeD);

// 内部过渡：返回 MultiDocService 持有的 DocumentSceneStore 的不透明指针。
// 调用方（AprilX 组合层）负责转换为 AprX/CadUi DocumentSceneStore*；
// 仅在统一 store 过渡期使用。
void* multiDocumentStoreOpaque(Services& services);
} // namespace CadUi
