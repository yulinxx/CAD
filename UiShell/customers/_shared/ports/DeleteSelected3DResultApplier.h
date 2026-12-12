#pragma once

// 3D “删除选中”的落库适配器：实现 AA::IResultApplier。
// UI/操作层只发意图 + 调用 apply；真正的删除/入撤销栈由本应用层适配器执行，
// UI 不再直接调用 SceneEditService3D::deleteSelected / SceneManager3D::deleteSelected。

#include "UiShell/Contract/IResultApplier.h"
#include "UiShell/Export.h"

namespace Eg { class SceneManager3D; }
class SceneEditService3D;

namespace CadPorts
{
    class UI_CUSTOMER_API DeleteSelected3DResultApplier : public AA::IResultApplier
    {
    public:
        explicit DeleteSelected3DResultApplier(SceneEditService3D* sceneEdit) : m_sceneEdit(sceneEdit) {}

        AA::ApplyOutcome apply(const AA::AlgorithmResult& result, const AA::ApplyContext& context) override;
        void discard(const AA::AlgorithmResult& result) override;

    private:
        SceneEditService3D* m_sceneEdit = nullptr;
    };
}  // namespace CadPorts

#include "CadPortsAliases.h"
