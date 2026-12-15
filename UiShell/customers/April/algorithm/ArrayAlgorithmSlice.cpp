#include "ArrayAlgorithmSlice.h"
#include "../../_compat/CadPortsAliases.h"

#include "Engine2D/Algorithm/ArrayAlgorithm.h"
#include "Engine2D/Core/DocumentTransaction.h"
#include "Engine2D/Core/GroupManager.h"
#include "Engine2D/Edit/SceneUndoCommands.h"

#include <QJsonValue>

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace Apr
{
    namespace
    {
        constexpr int kMaximumRows = 1000;
        constexpr int kMaximumColumns = 1000;
        constexpr int kMaximumCircularCount = 10000;
        constexpr double kMaximumSpacing = 1.0e9;
        constexpr qint64 kMaximumPlannedEntities = 2000000;

        AA::AlgorithmField makeInteger(const QString& key, const QString& label, int value,
            int minimum, int maximum, const QString& visibleKey = {}, const QStringList& visibleValues = {})
        {
            AA::AlgorithmField field;
            field.key = key;
            field.label = label;
            field.type = AA::AlgorithmFieldType::Integer;
            field.defaultValue = value;
            field.minimum = minimum;
            field.maximum = maximum;
            field.visibleWhenKey = visibleKey;
            field.visibleWhenValues = visibleValues;
            return field;
        }

        AA::AlgorithmField makeDouble(const QString& key, const QString& label, double value,
            double minimum, double maximum, const QString& visibleKey = {}, const QStringList& visibleValues = {})
        {
            AA::AlgorithmField field;
            field.key = key;
            field.label = label;
            field.type = AA::AlgorithmFieldType::Double;
            field.defaultValue = value;
            field.minimum = minimum;
            field.maximum = maximum;
            field.decimals = 3;
            field.visibleWhenKey = visibleKey;
            field.visibleWhenValues = visibleValues;
            return field;
        }

        AA::AlgorithmField makeBoolean(const QString& key, const QString& label, bool value,
            const QString& visibleKey = {}, const QStringList& visibleValues = {})
        {
            AA::AlgorithmField field;
            field.key = key;
            field.label = label;
            field.type = AA::AlgorithmFieldType::Boolean;
            field.defaultValue = value;
            field.visibleWhenKey = visibleKey;
            field.visibleWhenValues = visibleValues;
            return field;
        }

        AA::ApplyOutcome applyFailure(const QString& code, const QString& message)
        {
            AA::ApplyOutcome outcome;
            outcome.status = AA::ApplyStatus::Failed;
            outcome.errorCode = code;
            outcome.errorMessage = message;
            return outcome;
        }

        std::string groupBaseName(const ArraySourceGroup& group)
        {
            return group.name.empty() ? std::string("ArrayGroup") : group.name;
        }
    }

    AA::AlgorithmDescriptor createArrayAlgorithmDescriptor()
    {
        AA::AlgorithmDescriptor descriptor;
        descriptor.id = kArrayAlgorithmId;
        descriptor.name = QStringLiteral("Array");
        descriptor.description = QStringLiteral("Create rectangular or circular copies of selected entities.");

        AA::AlgorithmField type;
        type.key = QStringLiteral("type");
        type.label = QStringLiteral("Array type");
        type.type = AA::AlgorithmFieldType::Enum;
        type.defaultValue = QStringLiteral("rectangular");
        type.options.push_back({ QStringLiteral("rectangular"), QStringLiteral("Rectangular") });
        type.options.push_back({ QStringLiteral("circular"), QStringLiteral("Circular") });
        descriptor.fields.push_back(type);

        const QString rectangular = QStringLiteral("rectangular");
        const QString circular = QStringLiteral("circular");
        descriptor.fields.push_back(makeInteger(QStringLiteral("rows"), QStringLiteral("Rows"), 3, 1, kMaximumRows,
            QStringLiteral("type"), { rectangular }));
        descriptor.fields.push_back(makeInteger(QStringLiteral("cols"), QStringLiteral("Columns"), 3, 1, kMaximumColumns,
            QStringLiteral("type"), { rectangular }));
        descriptor.fields.push_back(makeDouble(QStringLiteral("rowSpacing"), QStringLiteral("Row spacing"), 10.0,
            -kMaximumSpacing, kMaximumSpacing, QStringLiteral("type"), { rectangular }));
        descriptor.fields.push_back(makeDouble(QStringLiteral("colSpacing"), QStringLiteral("Column spacing"), 10.0,
            -kMaximumSpacing, kMaximumSpacing, QStringLiteral("type"), { rectangular }));
        descriptor.fields.push_back(makeInteger(QStringLiteral("count"), QStringLiteral("Count"), 6, 2,
            kMaximumCircularCount, QStringLiteral("type"), { circular }));
        descriptor.fields.push_back(makeDouble(QStringLiteral("angle"), QStringLiteral("Angle"), 360.0, 0.001, 3600.0,
            QStringLiteral("type"), { circular }));
        descriptor.fields.push_back(makeDouble(QStringLiteral("radius"), QStringLiteral("Radius"), 50.0,
            -kMaximumSpacing, kMaximumSpacing, QStringLiteral("type"), { circular }));
        descriptor.fields.push_back(makeBoolean(QStringLiteral("clockwise"), QStringLiteral("Clockwise"), true,
            QStringLiteral("type"), { circular }));
        descriptor.fields.push_back(makeBoolean(QStringLiteral("centerSpecified"), QStringLiteral("Specify center"), false,
            QStringLiteral("type"), { circular }));
        descriptor.fields.push_back(makeDouble(QStringLiteral("centerX"), QStringLiteral("Center X"), 0.0,
            -kMaximumSpacing, kMaximumSpacing, QStringLiteral("centerSpecified"), { QStringLiteral("true") }));
        descriptor.fields.push_back(makeDouble(QStringLiteral("centerY"), QStringLiteral("Center Y"), 0.0,
            -kMaximumSpacing, kMaximumSpacing, QStringLiteral("centerSpecified"), { QStringLiteral("true") }));
        descriptor.validateCombination = [](const QJsonObject& values) {
            if (values.value(QStringLiteral("type")).toString() == QStringLiteral("rectangular")
                && values.value(QStringLiteral("rows")).toInt() == 1
                && values.value(QStringLiteral("cols")).toInt() == 1)
            {
                return AA::AlgorithmValidationResult::failure(QStringLiteral("invalid_combination"),
                    QStringLiteral("Rectangular array requires more than one position"), QStringLiteral("rows"));
            }
            return AA::AlgorithmValidationResult::success({});
        };
        return descriptor;
    }

    bool parseArrayParams(const AA::AlgorithmDescriptor& descriptor, const QJsonObject& input,
        Eg::ArrayParams* params, QString* errorCode, QString* errorMessage)
    {
        if (!params)
            return false;

        QJsonObject normalizedInput = input;
        // 旧脚本用 0/1 表示矩形/环形；新 Schema 统一使用稳定字符串。
        if (normalizedInput.value(QStringLiteral("type")).isDouble())
        {
            const int legacyType = normalizedInput.value(QStringLiteral("type")).toInt(-1);
            if (legacyType == 0)
                normalizedInput.insert(QStringLiteral("type"), QStringLiteral("rectangular"));
            else if (legacyType == 1)
                normalizedInput.insert(QStringLiteral("type"), QStringLiteral("circular"));
        }

        AA::AlgorithmDescriptor arrayDescriptor = descriptor;
        if (!arrayDescriptor.validateCombination)
        {
            // 测试或调用方传入精简描述符时仍执行阵列组合规则。
            arrayDescriptor.validateCombination = createArrayAlgorithmDescriptor().validateCombination;
        }
        AA::AlgorithmCatalog catalog;
        catalog.add(arrayDescriptor);
        const AA::AlgorithmValidationResult validated = catalog.validate(arrayDescriptor.id, normalizedInput);
        if (!validated.valid)
        {
            if (errorCode)
                *errorCode = validated.errorCode;
            if (errorMessage)
                *errorMessage = validated.errorMessage;
            return false;
        }

        const QJsonObject& values = validated.values;
        Eg::ArrayParams parsed;
        parsed.type = values.value(QStringLiteral("type")).toString() == QStringLiteral("circular")
            ? Eg::ArrayType::Circular : Eg::ArrayType::Rectangular;
        parsed.rows = values.value(QStringLiteral("rows")).toInt();
        parsed.cols = values.value(QStringLiteral("cols")).toInt();
        parsed.rowSpacing = values.value(QStringLiteral("rowSpacing")).toDouble();
        parsed.colSpacing = values.value(QStringLiteral("colSpacing")).toDouble();
        parsed.count = values.value(QStringLiteral("count")).toInt();
        parsed.angle = values.value(QStringLiteral("angle")).toDouble();
        parsed.radius = values.value(QStringLiteral("radius")).toDouble();
        parsed.clockwise = values.value(QStringLiteral("clockwise")).toBool();
        parsed.centerSpecified = values.value(QStringLiteral("centerSpecified")).toBool();
        parsed.center = Ut::Vec2d(values.value(QStringLiteral("centerX")).toDouble(),
            values.value(QStringLiteral("centerY")).toDouble());

        *params = parsed;
        return true;
    }

    std::shared_ptr<ArrayInputPayload> captureArraySelection(Eg::SceneManager* scene,
        QString* errorCode, QString* errorMessage)
    {
        if (!scene)
        {
            if (errorCode)
                *errorCode = QStringLiteral("no_scene");
            return {};
        }

        const std::vector<Eg::AprEntity*> selected = scene->getSelectedEntities();
        if (selected.empty())
        {
            if (errorCode)
                *errorCode = QStringLiteral("no_selection");
            if (errorMessage)
                *errorMessage = QStringLiteral("Select at least one entity before arraying");
            return {};
        }

        auto payload = std::make_shared<ArrayInputPayload>();
        payload->sources.reserve(selected.size());
        for (Eg::AprEntity* entity : selected)
        {
            if (!entity)
                continue;
            // 先预热原对象的惰性缓存，再克隆，避免工作线程与主线程同时写缓存。
            entity->prewarmCaches();
            std::unique_ptr<Eg::AprEntity> clone(entity->clone());
            if (!clone)
                continue;
            // 克隆默认保留原图层和群组反向指针；快照只保留图层 id，不携带场景对象。
            clone->setLayer(nullptr);
            clone->setGroup(nullptr);

            ArraySource source;
            source.originalEntityId = entity->getId();
            source.entity = std::move(clone);
            if (Eg::AprGroup* group = entity->group())
            {
                source.group.present = true;
                source.group.id = group->id;
                source.group.name = group->nameStr();
            }
            payload->sources.push_back(std::move(source));
        }

        if (payload->sources.empty())
        {
            if (errorCode)
                *errorCode = QStringLiteral("invalid_entity");
            return {};
        }
        return payload;
    }

    AA::AlgorithmResult computeArray(const AA::AlgorithmRequest& request,
        const CadPorts::ApplyingAlgorithmService::ComputeContext& context)
    {
        AA::AlgorithmResult result;
        result.taskId = request.taskId;

        const auto input = std::dynamic_pointer_cast<ArrayInputPayload>(request.inputPayload);
        if (!input || input->sources.empty())
        {
            result.state = AA::AlgorithmState::Failed;
            result.errorCode = QStringLiteral("missing_snapshot");
            result.errorMessage = QStringLiteral("Array input snapshot is missing");
            return result;
        }

        QString parameterError;
        QString parameterMessage;
        Eg::ArrayParams params;
        if (!parseArrayParams(createArrayAlgorithmDescriptor(), request.params,
                &params, &parameterError, &parameterMessage))
        {
            result.state = AA::AlgorithmState::Failed;
            result.errorCode = parameterError;
            result.errorMessage = parameterMessage;
            return result;
        }

        qint64 positions = params.type == Eg::ArrayType::Rectangular
            ? static_cast<qint64>(params.rows) * params.cols
            : params.count;
        if (positions * static_cast<qint64>(input->sources.size()) > kMaximumPlannedEntities)
        {
            result.state = AA::AlgorithmState::Failed;
            result.errorCode = QStringLiteral("result_too_large");
            result.errorMessage = QStringLiteral("Array result exceeds the supported entity limit");
            return result;
        }

        std::vector<const Eg::AprEntity*> sources;
        sources.reserve(input->sources.size());
        for (const ArraySource& source : input->sources)
            sources.push_back(source.entity.get());

        params.cancelRequested = context.cancelRequested;
        params.progressCallback = [&context](double progress, const std::string&) {
            if (context.reportProgress)
                context.reportProgress(static_cast<int>(progress * 100.0), QStringLiteral("array"));
        };

        Eg::ArrayAlgorithm algorithm;
        Eg::ArrayResult generated = algorithm.generate(sources, params);
        if (generated.cancelled || generated.errorCode == Eg::ArrayErrorCode::Cancelled)
        {
            result.state = AA::AlgorithmState::Cancelled;
            result.errorCode = QStringLiteral("cancelled");
            return result;
        }
        if (!generated.succeeded())
        {
            result.state = AA::AlgorithmState::Failed;
            result.errorCode = QString::fromStdString(generated.errorMessage);
            result.errorMessage = QString::fromStdString(generated.userMessage());
            if (result.errorCode.isEmpty())
                result.errorCode = QStringLiteral("array_compute_failed");
            return result;
        }

        auto output = std::make_shared<ArrayOutputPayload>();
        output->entities = std::move(generated.entities);
        output->sourceCount = input->sources.size();
        output->sourceGroups.reserve(input->sources.size());
        for (const ArraySource& source : input->sources)
            output->sourceGroups.push_back(source.group);

        result.state = AA::AlgorithmState::Succeeded;
        result.outputPayload = output;
        result.payload.insert(QStringLiteral("createdCount"),
            static_cast<int>(output->entities.size()));
        return result;
    }

    AA::ApplyOutcome ArrayResultApplier::apply(const AA::AlgorithmResult& result,
        const AA::ApplyContext&)
    {
        const auto output = std::dynamic_pointer_cast<ArrayOutputPayload>(result.outputPayload);
        if (!output || output->entities.empty() || output->sourceCount == 0)
            return applyFailure(QStringLiteral("empty_result"), QStringLiteral("Array result is empty"));
        if (!m_editService || !m_editService->sceneManager())
            return applyFailure(QStringLiteral("no_scene"), QStringLiteral("Array target scene is unavailable"));
        if (output->entities.size() % output->sourceCount != 0
            || output->sourceGroups.size() != output->sourceCount)
        {
            return applyFailure(QStringLiteral("invalid_result"), QStringLiteral("Array output layout is invalid"));
        }

        SceneEditService* edit = m_editService;
        Eg::SceneManager* scene = edit->sceneManager();
        IUndoRedoManager* undo = edit->undoManager();
        const size_t expectedCount = output->entities.size();

        // DocumentTransaction 会先校验 Add id 未被占用，再在应用阶段重编号。
        // 因此必须在事务前消除场景撞号和输出内部重复，保留全部副本而不是整批失败。
        std::unordered_set<Eg::EntityId> claimed;
        claimed.reserve(expectedCount);
        for (auto& entity : output->entities)
        {
            if (!entity)
                return applyFailure(QStringLiteral("invalid_entity"), QStringLiteral("Array output contains a null entity"));
            if (entity->id <= 0 || scene->findAprEntityById(entity->id)
                || claimed.find(entity->id) != claimed.end())
            {
                const auto allocated = edit->allocateFreeEntityId(&claimed);
                if (!allocated)
                    return applyFailure(QStringLiteral("id_allocation_failed"),
                        QStringLiteral("No free entity id is available"));
                entity->id = *allocated;
            }
            claimed.insert(entity->id);
        }

        // 新增命令和群组状态命令必须进入同一外层批次，用户一次撤销即可整体回退。
        if (undo)
            undo->beginBatch("Array");
        struct UndoBatchGuard
        {
            IUndoRedoManager* undo;
            ~UndoBatchGuard() { if (undo) undo->endBatch(); }
        } batchGuard{ undo };

        Eg::DocumentTransaction transaction(*scene, undo);
        transaction.begin();
        for (auto& entity : output->entities)
            transaction.addEntity(std::move(entity));
        if (!transaction.commit() || transaction.changeCount() != expectedCount)
        {
            transaction.rollback();
            return applyFailure(QStringLiteral("commit_failed"), QStringLiteral("Failed to insert array entities"));
        }

        // commit 可能为撞号图元重新分配 id，必须从事务变更记录读取最终 id。
        std::vector<Eg::EntityId> insertedIds;
        insertedIds.reserve(expectedCount);
        for (const Eg::EntityChange& change : transaction.changes())
        {
            if (change.type == Eg::ChangeType::Add)
                insertedIds.push_back(change.entityId);
        }
        if (insertedIds.size() != expectedCount)
            return applyFailure(QStringLiteral("partial_insert"), QStringLiteral("Array result count mismatch"));

        auto beforeGroups = scene->groupManager().captureGroupState();
        const size_t copies = insertedIds.size() / output->sourceCount;
        for (size_t copyIndex = 0; copyIndex < copies; ++copyIndex)
        {
            std::unordered_map<Eg::EntityId, std::vector<Eg::AprEntity*>> membersByGroup;
            std::unordered_map<Eg::EntityId, std::string> namesByGroup;
            for (size_t sourceIndex = 0; sourceIndex < output->sourceCount; ++sourceIndex)
            {
                const ArraySourceGroup& sourceGroup = output->sourceGroups[sourceIndex];
                if (!sourceGroup.present)
                    continue;
                const size_t index = copyIndex * output->sourceCount + sourceIndex;
                Eg::AprEntity* entity = scene->findAprEntityById(insertedIds[index]);
                if (!entity)
                    continue;
                membersByGroup[sourceGroup.id].push_back(entity);
                namesByGroup[sourceGroup.id] = groupBaseName(sourceGroup);
            }

            for (auto& entry : membersByGroup)
            {
                Eg::AprGroup* group = scene->groupManager().createGroup(entry.second,
                    namesByGroup[entry.first] + "_copy");
                Q_UNUSED(group);
            }
        }
        auto afterGroups = scene->groupManager().captureGroupState();
        if (undo && beforeGroups.size() != afterGroups.size())
        {
            undo->pushExecutedCommand(Eg::createGroupStateCommand(scene, &scene->groupManager(),
                beforeGroups.data(), beforeGroups.size(), afterGroups.data(), afterGroups.size(), "Array groups"));
        }
        scene->notifySceneChanged();
        return { AA::ApplyStatus::Applied, {}, {} };
    }

    void ArrayResultApplier::discard(const AA::AlgorithmResult& result)
    {
        if (const auto output = std::dynamic_pointer_cast<ArrayOutputPayload>(result.outputPayload))
            output->entities.clear();
    }
}  // namespace Apr
