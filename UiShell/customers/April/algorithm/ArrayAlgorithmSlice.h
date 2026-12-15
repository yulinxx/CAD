#pragma once

// April 的 2D 阵列纵切片：Schema、场景快照、纯计算和结果落库的组合边界。
// 公共 Shell 只认识 AlgorithmRequest/Result；本头允许依赖真实 Engine 类型。

#include <QJsonObject>
#include "../../_compat/CadPortsAliases.h"
#include <QString>

#include <memory>
#include <vector>

#include "UiShell/Contract/AlgorithmSchema.h"
#include "UiShell/Contract/AlgorithmTypes.h"
#include "UiShell/Contract/IResultApplier.h"
#include "UiCad/Ports/ApplyingAlgorithmService.h"
#include "Engine2D/Algorithm/ArrayParams.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"

namespace Apr
{
    inline const QString kArrayAlgorithmId = QStringLiteral("2d.array");

    AA::AlgorithmDescriptor createArrayAlgorithmDescriptor();

    // 程序化 JSON 与通用表单共用的转换；额外校验结果数量，避免提交后才被引擎拒绝。
    bool parseArrayParams(const AA::AlgorithmDescriptor& descriptor,
        const QJsonObject& input, Eg::ArrayParams* params, QString* errorCode, QString* errorMessage);

    struct ArraySourceGroup
    {
        bool present = false;
        Eg::EntityId id = 0;
        std::string name;
    };

    struct ArraySource
    {
        std::unique_ptr<Eg::AprEntity> entity;
        Eg::EntityId originalEntityId = 0;
        ArraySourceGroup group;
    };

    // 主线程制作的独立快照。工作线程只读 sources，不接触 SceneManager/GroupManager。
    class ArrayInputPayload final : public AA::AlgorithmPayload
    {
    public:
        std::vector<ArraySource> sources;
    };

    class ArrayOutputPayload final : public AA::AlgorithmPayload
    {
    public:
        std::vector<std::unique_ptr<Eg::AprEntity>> entities;
        std::vector<ArraySourceGroup> sourceGroups;
        size_t sourceCount = 0;
    };

    // 从当前选择创建快照；调用必须在 UI 线程。空选择返回 nullptr 和稳定错误码。
    std::shared_ptr<ArrayInputPayload> captureArraySelection(Eg::SceneManager* scene,
        QString* errorCode, QString* errorMessage);

    AA::AlgorithmResult computeArray(const AA::AlgorithmRequest& request,
        const CadPorts::ApplyingAlgorithmService::ComputeContext& context);

    // 落库与群组状态放在同一个撤销批次；只接受 computeArray 的类型化输出。
    class ArrayResultApplier final : public AA::IResultApplier
    {
    public:
        explicit ArrayResultApplier(SceneEditService* editService)
            : m_editService(editService) {}

        AA::ApplyOutcome apply(const AA::AlgorithmResult& result, const AA::ApplyContext& context) override;
        void discard(const AA::AlgorithmResult& result) override;

    private:
        SceneEditService* m_editService = nullptr;
    };
}  // namespace Apr
