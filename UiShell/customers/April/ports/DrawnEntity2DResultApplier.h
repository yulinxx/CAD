#pragma once

// 2D 绘制新增图元的落库适配器：实现 AA::IResultApplier。
// 视口/绘制工具只把已生成的图元以“提交意图”送出；
// 真正的入场/入撤销栈由本应用层适配器执行，UI 不再直接调用
// SceneEditService::addEntityFromPointer。

#include <vector>

#include "UiShell/Contract/IResultApplier.h"

namespace Eg { class AprEntity; }
class SceneEditService;

namespace Apr
{
    // 具体算法结果：携带已生成图元。基类 payload 仍保持可序列化；
    // 本子类用于尚未把绘制输出改成纯值几何的过渡阶段（见说明）。
    //
    // entity 与 entities 都是“借用的临时图元”，落库时统一 clone；
    // entities 让一次算法结果可以携带一批图元，由同一个事务整体提交。
    struct AprEntitySubmission : AA::AlgorithmResult
    {
        Eg::AprEntity* entity = nullptr;              // 兼容单图元；不转移所有权
        std::vector<Eg::AprEntity*> entities;         // 一批图元；不转移所有权
    };

    // 2D 落库适配器：把提交意图暂存到 Eg::DocumentTransaction，
    // 全部校验通过后一次 commit 落库并压一条撤销记录。
    // 任一步失败（空图元/克隆失败/提交校验失败）整体回滚，场景与撤销栈零残留。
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
