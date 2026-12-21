#pragma once

// 2D 绘制新增图元的落库适配器：实现 AA::IResultApplier。
// 视口/绘制工具只把已生成的图元以“提交意图”送出；
// 真正的入场/入撤销栈由本应用层适配器执行，UI 不再直接调用
// SceneEditService::addEntityFromPointer。

#include <vector>

#include <QByteArray>

#include "UiShell/Contract/IResultApplier.h"
#include "UiShell/Export.h"

namespace Eg { struct AprEntity; }
class SceneEditService;

namespace CadPorts
{
    // 具体算法结果：携带已生成图元。基类 payload 仍保持可序列化；
    // 本子类用于尚未把绘制输出改成纯值几何的过渡阶段（见说明）。
    //
    // 4g-1：2D 纯值几何。不再传 Eg::AprEntity 裸指针；applier 自建图元后再事务落库。
    // entity 与 entities 都是值；entities 让一次算法结果携带一批，由同一个事务整体提交。
    struct UI_CUSTOMER_API AprEntitySubmission : AA::AlgorithmResult
    {
        AA::Entity2DValue entity;                     // 单图元纯值
        std::vector<AA::Entity2DValue> entities;      // 一批纯值图元

        // 辅助把已有 Eg::AprEntity 转成纯值（调用方仍自持原对象；返回值不含指针）。
        static AA::Entity2DValue fromEntity(const Eg::AprEntity& entity);
    };

    // 2D 落库适配器：把提交意图暂存到 Eg::DocumentTransaction，
    // 全部校验通过后一次 commit 落库并压一条撤销记录。
    // 任一步失败（空图元/克隆失败/提交校验失败）整体回滚，场景与撤销栈零残留。
    //
    // 两条来源：
    //   - 直接调用（视口绘制）：传入具体 AprEntitySubmission；
    //   - 算法服务路径：compute 产出纯值批次，经 AlgorithmResult::outputPayload 跨线程传递
    //     （派生结果按值返回会被切片，不能用 dynamic_cast）。
    struct UI_CUSTOMER_API Entity2DBatchPayload : AA::AlgorithmPayload
    {
        std::vector<AA::Entity2DValue> entities;
        // 同一事务内删除的既有图元（如布尔运算替换原图元）；keepOriginal 时为空。
        std::vector<qint64> removeEntityIds;
    };

    class UI_CUSTOMER_API DrawnEntity2DResultApplier : public AA::IResultApplier
    {
    public:
        explicit DrawnEntity2DResultApplier(SceneEditService* sceneEdit) : m_sceneEdit(sceneEdit) {}

        AA::ApplyOutcome apply(const AA::AlgorithmResult& result, const AA::ApplyContext& context) override;
        void discard(const AA::AlgorithmResult& result) override;

    private:
        SceneEditService* m_sceneEdit = nullptr;
    };
}  // namespace CadPorts

