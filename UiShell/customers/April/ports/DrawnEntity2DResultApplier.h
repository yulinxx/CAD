#pragma once

// 2D 绘制新增图元的落库适配器：实现 AA::IResultApplier。
// 视口/绘制工具只把已生成的图元以“提交意图”送出；
// 真正的入场/入撤销栈由本应用层适配器执行，UI 不再直接调用
// SceneEditService::addEntityFromPointer。

#include "UiShell/Contract/IResultApplier.h"

namespace Eg { class AprEntity; }
class SceneEditService;

namespace Apr
{
    // 具体算法结果：携带已生成图元。基类 payload 仍保持可序列化；
    // 本子类用于尚未把绘制输出改成纯值几何的过渡阶段（见说明）。
    struct AprEntitySubmission : AA::AlgorithmResult
    {
        Eg::AprEntity* entity = nullptr;   // 不转移所有权；落库时由 SceneEditService clone
    };

    class DrawnEntity2DResultApplier : public AA::IResultApplier
    {
    public:
        explicit DrawnEntity2DResultApplier(SceneEditService* sceneEdit) : m_sceneEdit(sceneEdit) {}

        AA::ApplyOutcome apply(const AA::AlgorithmResult& result, const AA::ApplyContext& context) override;
        void discard(const AA::AlgorithmResult& result) override;

    private:
        SceneEditService* m_sceneEdit = nullptr;
    };
}  // namespace Apr
