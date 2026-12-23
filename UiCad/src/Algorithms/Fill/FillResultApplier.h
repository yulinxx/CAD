#pragma once

// 4g 批 4：填充结果落库。
// 按 documentId 解析目标文档的填充服务（空 id 回退根场景），在单条撤销记录内
// 完成旧 apply 段的全部写场景语义（含色块图层属性）。

#include <functional>
#include <memory>

#include "UiShell/Contract/IResultApplier.h"

class SceneEditService;
class LayerManager;
class LayerEditService;

namespace CadUi
{
class FillResultApplier final : public AA::IResultApplier
{
public:
    // 解析目标文档服务；返回 false 表示文档不可用。
    using ServicesResolver = std::function<bool(const QString& documentId, SceneEditService*& edit,
        LayerManager*& layers, LayerEditService*& layerEdit)>;

    explicit FillResultApplier(ServicesResolver resolver);

    AA::ApplyOutcome apply(const AA::AlgorithmResult& result, const AA::ApplyContext& context) override;
    void discard(const AA::AlgorithmResult& result) override;

private:
    ServicesResolver m_resolver;
};
} // namespace CadUi
