#include "DrawnEntity2DResultApplier.h"

#include <cmath>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>

#include "Engine2D/AprEntity/AprArc.h"
#include "Engine2D/AprEntity/AprBezier.h"
#include "Engine2D/AprEntity/AprBezier2.h"
#include "Engine2D/AprEntity/AprEllipse.h"
#include "Engine2D/AprEntity/AprNurbs.h"
#include "Engine2D/AprEntity/AprSmartLine.h"
#include "Engine2D/AprEntity/AprCircle.h"
#include "Engine2D/AprEntity/AprLine.h"
#include "Engine2D/AprEntity/AprPoint.h"
#include "Engine2D/AprEntity/AprPolygon.h"
#include "Engine2D/Core/DocumentTransaction.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Engine/AprEntity/AprEntity2D.h"

namespace CadPorts
{
    namespace
    {
        QString kindName(Eg::EType type)
        {
            switch (type)
            {
            case Eg::EType::POINT: return QStringLiteral("point");
            case Eg::EType::LINE: return QStringLiteral("line");
            case Eg::EType::POLYGON: return QStringLiteral("polygon");
            case Eg::EType::ARC: return QStringLiteral("arc");
            case Eg::EType::CIRCLE: return QStringLiteral("circle");
            case Eg::EType::ELLIPSE: return QStringLiteral("ellipse");
            case Eg::EType::BEZIER: return QStringLiteral("bezier");
            case Eg::EType::BEZIER2: return QStringLiteral("bezier2");
            case Eg::EType::SPLINE: return QStringLiteral("spline");
            case Eg::EType::NURBS: return QStringLiteral("nurbs");
            case Eg::EType::SMARTLINE: return QStringLiteral("smartline");
            default: return QString();   // 其它类型不伪造纯值几何
            }
        }

        QJsonObject jsonPoint(const Ut::Vec2d& p)
        {
            return QJsonObject{ { QStringLiteral("x"), p.x() }, { QStringLiteral("y"), p.y() } };
        }

        bool readPoint(const QJsonValue& value, Ut::Vec2d& out)
        {
            if (!value.isObject())
                return false;
            const QJsonObject obj = value.toObject();
            out = Ut::Vec2d(obj.value(QStringLiteral("x")).toDouble(), obj.value(QStringLiteral("y")).toDouble());
            return true;
        }

        std::vector<Ut::Vec2d> readPoints(const QJsonValue& value)
        {
            std::vector<Ut::Vec2d> points;
            if (!value.isArray())
                return points;
            const QJsonArray array = value.toArray();
            points.reserve(array.size());
            for (const QJsonValue& item : array)
            {
                Ut::Vec2d p;
                if (readPoint(item, p))
                    points.push_back(p);
            }
            return points;
        }

        std::vector<double> readDoubles(const QJsonValue& value)
        {
            std::vector<double> out;
            if (!value.isArray())
                return out;
            const QJsonArray array = value.toArray();
            out.reserve(array.size());
            for (const QJsonValue& item : array)
                out.push_back(item.toDouble());
            return out;
        }

        QJsonArray doublesToJson(const std::vector<double>& values)
        {
            QJsonArray array;
            for (double v : values)
                array.append(v);
            return array;
        }

        QJsonArray pointsToJson(const std::vector<Ut::Vec2d>& points)
        {
            QJsonArray array;
            for (const Ut::Vec2d& p : points)
                array.append(jsonPoint(p));
            return array;
        }

        Eg::EntityId readId(const QJsonObject& fields)
        {
            return static_cast<Eg::EntityId>(fields.value(QStringLiteral("id")).toVariant().toLongLong());
        }

        void applyCommon(Eg::AprEntity& entity, const QJsonObject& fields)
        {
            entity.id = readId(fields);
            if (fields.contains(QStringLiteral("name")))
                entity.setName(fields.value(QStringLiteral("name")).toString().toUtf8().constData());
            if (fields.contains(QStringLiteral("layerId")))
                entity.setLayerId(fields.value(QStringLiteral("layerId")).toInt());
        }

        void apply2D(Eg::AprEntity2D& entity, const QJsonObject& fields)
        {
            Ut::Vec2d base;
            if (readPoint(fields.value(QStringLiteral("basePoint")), base))
                entity.basePoint = base;
            if (fields.contains(QStringLiteral("bClosed")))
                entity.bClosed = fields.value(QStringLiteral("bClosed")).toBool();
            if (fields.contains(QStringLiteral("bCCW")))
                entity.bCCW = fields.value(QStringLiteral("bCCW")).toBool();
        }

        // applier 自建图元；不接受任何 Eg::AprEntity 裸指针。
        std::unique_ptr<Eg::AprEntity> buildEntity(const AA::Entity2DValue& value)
        {
            const QString kind = value.kind.toLower();
            const QJsonObject& f = value.fields;

            if (kind == QStringLiteral("point"))
            {
                Ut::Vec2d p;
                readPoint(f.value(QStringLiteral("basePoint")), p);
                auto entity = std::make_unique<Eg::AprPoint>(p);
                applyCommon(*entity, f);
                apply2D(*entity, f);
                return entity;
            }

            if (kind == QStringLiteral("line"))
            {
                auto entity = std::make_unique<Eg::AprLine>();
                const std::vector<Ut::Vec2d> points = readPoints(f.value(QStringLiteral("vertices")));
                if (points.size() >= 2)
                    entity->setPointVector(points);
                else
                {
                    Ut::Vec2d a, b(1.0, 0.0);
                    readPoint(f.value(QStringLiteral("basePoint")), a);
                    b = a;
                    readPoint(f.value(QStringLiteral("endPoint")), b);
                    entity->setPointVector({ a, b });
                }
                applyCommon(*entity, f);
                apply2D(*entity, f);
                return entity;
            }

            if (kind == QStringLiteral("circle"))
            {
                auto entity = std::make_unique<Eg::AprCircle>();
                Ut::Vec2d center;
                readPoint(f.value(QStringLiteral("basePoint")), center);
                entity->basePoint = center;
                entity->dRadius = f.value(QStringLiteral("radius")).toDouble(f.value(QStringLiteral("dRadius")).toDouble());
                entity->bClosed = true;
                applyCommon(*entity, f);
                apply2D(*entity, f);
                return entity;
            }

            if (kind == QStringLiteral("arc"))
            {
                auto entity = std::make_unique<Eg::AprArc>();
                Ut::Vec2d center;
                readPoint(f.value(QStringLiteral("basePoint")), center);
                entity->basePoint = center;
                entity->dRadius = f.value(QStringLiteral("radius")).toDouble(f.value(QStringLiteral("dRadius")).toDouble());
                entity->dStartAngle = f.value(QStringLiteral("startAngle")).toDouble(f.value(QStringLiteral("dStartAngle")).toDouble());
                entity->dEndAngle = f.value(QStringLiteral("endAngle")).toDouble(f.value(QStringLiteral("dEndAngle")).toDouble());
                applyCommon(*entity, f);
                apply2D(*entity, f);
                return entity;
            }

            if (kind == QStringLiteral("polygon"))
            {
                auto entity = std::make_unique<Eg::AprPolygon>();
                const std::vector<Ut::Vec2d> points = readPoints(f.value(QStringLiteral("vertices")));
                if (!points.empty())
                    entity->setVertices(points);
                if (f.contains(QStringLiteral("nSides")))
                    entity->nSides = f.value(QStringLiteral("nSides")).toInt();
                if (f.contains(QStringLiteral("dCircumRadius")))
                    entity->dCircumRadius = f.value(QStringLiteral("dCircumRadius")).toDouble();
                Ut::Vec2d center;
                if (readPoint(f.value(QStringLiteral("basePoint")), center))
                    entity->basePoint = center;
                entity->bClosed = true;
                applyCommon(*entity, f);
                apply2D(*entity, f);
                return entity;
            }

            if (kind == QStringLiteral("ellipse"))
            {
                auto entity = std::make_unique<Eg::AprEllipse>();
                Ut::Vec2d center;
                readPoint(f.value(QStringLiteral("basePoint")), center);
                entity->basePoint = center;
                entity->dRadiusX = f.value(QStringLiteral("radiusX")).toDouble(f.value(QStringLiteral("dRadiusX")).toDouble());
                entity->dRadiusY = f.value(QStringLiteral("radiusY")).toDouble(f.value(QStringLiteral("dRadiusY")).toDouble());
                entity->dRotation = f.value(QStringLiteral("rotation")).toDouble(f.value(QStringLiteral("dRotation")).toDouble());
                entity->dStartAngle = f.value(QStringLiteral("startAngle")).toDouble(f.value(QStringLiteral("dStartAngle")).toDouble());
                entity->dEndAngle = f.value(QStringLiteral("endAngle")).toDouble(f.value(QStringLiteral("dEndAngle")).toDouble());
                entity->bClosed = true;
                applyCommon(*entity, f);
                apply2D(*entity, f);
                return entity;
            }

            if (kind == QStringLiteral("bezier"))
            {
                auto entity = std::make_unique<Eg::AprBezier>();
                Ut::Vec2d p;
                readPoint(f.value(QStringLiteral("basePoint")), p);
                entity->basePoint = p;
                readPoint(f.value(QStringLiteral("ctrl0")), entity->ptCtrl0);
                readPoint(f.value(QStringLiteral("ctrl1")), entity->ptCtrl1);
                readPoint(f.value(QStringLiteral("endPoint")), entity->ptEnd);
                applyCommon(*entity, f);
                apply2D(*entity, f);
                return entity;
            }

            if (kind == QStringLiteral("bezier2"))
            {
                auto entity = std::make_unique<Eg::AprBezier2>();
                Ut::Vec2d p;
                readPoint(f.value(QStringLiteral("basePoint")), p);
                entity->basePoint = p;
                readPoint(f.value(QStringLiteral("ctrl")), entity->ptCtrl);
                readPoint(f.value(QStringLiteral("endPoint")), entity->ptEnd);
                applyCommon(*entity, f);
                apply2D(*entity, f);
                return entity;
            }

            if (kind == QStringLiteral("nurbs") || kind == QStringLiteral("spline"))
            {
                auto entity = std::make_unique<Eg::AprNurbs>();
                const std::vector<Ut::Vec2d> points = readPoints(f.value(QStringLiteral("vertices")));
                if (!points.empty())
                    entity->setControlPointVector(points);
                entity->nDegree = f.value(QStringLiteral("nDegree")).toInt(f.value(QStringLiteral("degree")).toInt(1));
                const std::vector<double> knots = readDoubles(f.value(QStringLiteral("knots")));
                const std::vector<double> weights = readDoubles(f.value(QStringLiteral("weights")));
                if (!knots.empty())
                    entity->setKnotVector(knots);
                if (!weights.empty())
                    entity->setWeightVector(weights);
                if (knots.empty())
                    entity->updateKnots();
                applyCommon(*entity, f);
                apply2D(*entity, f);
                return entity;
            }

            if (kind == QStringLiteral("smartline"))
            {
                auto entity = std::make_unique<Eg::AprSmartLine>();
                const QJsonArray segments = f.value(QStringLiteral("segments")).toArray();
                for (const QJsonValue& segValue : segments)
                {
                    QJsonObject segObj = segValue.toObject();
                    AA::Entity2DValue segValue2d;
                    segValue2d.kind = segObj.value(QStringLiteral("kind")).toString();
                    segValue2d.fields = segObj.value(QStringLiteral("fields")).toObject();
                    if (segValue2d.kind.isEmpty())
                        segValue2d.kind = segObj.value(QStringLiteral("kind")).toString();
                    if (std::unique_ptr<Eg::AprEntity> segment = buildEntity(segValue2d))
                        entity->addSegment(segment.release(), /*connectToPrevious=*/false);
                }
                applyCommon(*entity, f);
                apply2D(*entity, f);
                return entity;
            }

            return nullptr;
        }

        // 汇总提交意图里的纯值。entity 在前，entities 在后；不接收 nullptr。
        std::vector<AA::Entity2DValue> collectValues(const AprEntitySubmission& submission)
        {
            std::vector<AA::Entity2DValue> result;
            if (!submission.entity.kind.isEmpty())
                result.push_back(submission.entity);
            for (const AA::Entity2DValue& v : submission.entities)
                result.push_back(v);
            return result;
        }

        // 与 SceneEditService::addEntityFromPointer 的图层语义保持一致：
        // 复制/粘贴保留原图层（原图层存在时），新建图元分配到当前图层。
        // 图层分配发生在事务提交成功之后，不影响事务的原子性。
        void assignLayers(Eg::SceneManager& scene,
            LayerManager* layerManager,
            const Eg::DocumentTransaction& transaction)
        {
            if (!layerManager)
                return;

            for (const Eg::EntityChange& change : transaction.changes())
            {
                if (change.type != Eg::ChangeType::Add)
                    continue;

                Eg::AprEntity* added = scene.findAprEntityById(change.entityId);
                if (!added)
                    continue;

                const int sourceLayerId = added->layerId();
                const bool keepSourceLayer = sourceLayerId > 0 && layerManager->hasLayer(sourceLayerId);
                if (!keepSourceLayer)
                    layerManager->assignEntityToCurrentLayer(added);
            }
        }
    }  // namespace

    AA::Entity2DValue AprEntitySubmission::fromEntity(const Eg::AprEntity& entity)
    {
        AA::Entity2DValue value;
        value.kind = kindName(entity.eType);
        QJsonObject f;
        f.insert(QStringLiteral("id"), static_cast<qint64>(entity.id));
        f.insert(QStringLiteral("name"), QString::fromUtf8(entity.name()));
        f.insert(QStringLiteral("layerId"), entity.layerId());
        if (auto* entity2d = dynamic_cast<const Eg::AprEntity2D*>(&entity))
        {
            f.insert(QStringLiteral("basePoint"), jsonPoint(entity2d->basePoint));
            f.insert(QStringLiteral("bClosed"), entity2d->bClosed);
            f.insert(QStringLiteral("bCCW"), entity2d->bCCW);
        }

        if (value.kind.isEmpty())
            return value;   // 不支持的类型不伪造纯值几何

        if (auto* line = dynamic_cast<const Eg::AprLine*>(&entity))
            f.insert(QStringLiteral("vertices"), pointsToJson(line->pointVector()));
        else if (auto* circle = dynamic_cast<const Eg::AprCircle*>(&entity))
            f.insert(QStringLiteral("radius"), circle->dRadius);
        else if (auto* arc = dynamic_cast<const Eg::AprArc*>(&entity))
        {
            f.insert(QStringLiteral("radius"), arc->dRadius);
            f.insert(QStringLiteral("startAngle"), arc->dStartAngle);
            f.insert(QStringLiteral("endAngle"), arc->dEndAngle);
        }
        else if (auto* polygon = dynamic_cast<const Eg::AprPolygon*>(&entity))
        {
            f.insert(QStringLiteral("vertices"), pointsToJson(polygon->vertices()));
            f.insert(QStringLiteral("nSides"), polygon->nSides);
            f.insert(QStringLiteral("dCircumRadius"), polygon->dCircumRadius);
        }
        else if (auto* ellipse = dynamic_cast<const Eg::AprEllipse*>(&entity))
        {
            f.insert(QStringLiteral("radiusX"), ellipse->dRadiusX);
            f.insert(QStringLiteral("radiusY"), ellipse->dRadiusY);
            f.insert(QStringLiteral("rotation"), ellipse->dRotation);
            f.insert(QStringLiteral("startAngle"), ellipse->dStartAngle);
            f.insert(QStringLiteral("endAngle"), ellipse->dEndAngle);
        }
        else if (auto* bezier = dynamic_cast<const Eg::AprBezier*>(&entity))
        {
            f.insert(QStringLiteral("ctrl0"), jsonPoint(bezier->ptCtrl0));
            f.insert(QStringLiteral("ctrl1"), jsonPoint(bezier->ptCtrl1));
            f.insert(QStringLiteral("endPoint"), jsonPoint(bezier->ptEnd));
        }
        else if (auto* bezier2 = dynamic_cast<const Eg::AprBezier2*>(&entity))
        {
            f.insert(QStringLiteral("ctrl"), jsonPoint(bezier2->ptCtrl));
            f.insert(QStringLiteral("endPoint"), jsonPoint(bezier2->ptEnd));
        }
        else if (auto* nurbs = dynamic_cast<const Eg::AprNurbs*>(&entity))
        {
            f.insert(QStringLiteral("vertices"), pointsToJson(nurbs->controlPointVector()));
            f.insert(QStringLiteral("nDegree"), nurbs->nDegree);
            f.insert(QStringLiteral("knots"), doublesToJson(nurbs->knotRef()));
            f.insert(QStringLiteral("weights"), doublesToJson(nurbs->weightRef()));
        }
        else if (auto* smart = dynamic_cast<const Eg::AprSmartLine*>(&entity))
        {
            QJsonArray segments;
            const size_t count = smart->segmentCount();
            for (size_t i = 0; i < count; ++i)
            {
                if (const Eg::AprEntity* seg = smart->segment(i))
                {
                    AA::Entity2DValue segValue = AprEntitySubmission::fromEntity(*seg);
                    segments.append(QJsonObject{
                        { QStringLiteral("kind"), segValue.kind },
                        { QStringLiteral("fields"), segValue.fields }
                    });
                }
            }
            f.insert(QStringLiteral("segments"), segments);
        }
        // point: basePoint 已写入

        value.fields = f;
        return value;
    }

    AA::ApplyOutcome DrawnEntity2DResultApplier::apply(const AA::AlgorithmResult& result,
                                                       const AA::ApplyContext& context)
    {
        AA::ApplyOutcome outcome;
        outcome.status = AA::ApplyStatus::Failed;

        const auto* submission = dynamic_cast<const AprEntitySubmission*>(&result);
        if (!m_sceneEdit)
        {
            outcome.status = AA::ApplyStatus::Rejected;
            outcome.errorCode = QStringLiteral("no_entity");
            outcome.errorMessage = QStringLiteral("no scene edit service or submitted entity");
            return outcome;
        }

        Eg::SceneManager* scene = m_sceneEdit->sceneManager();
        if (!scene)
        {
            outcome.status = AA::ApplyStatus::Rejected;
            outcome.errorCode = QStringLiteral("no_scene");
            outcome.errorMessage = QStringLiteral("scene edit service has no scene");
            return outcome;
        }

        std::vector<AA::Entity2DValue> values;
        std::vector<qint64> removals;
        if (submission)
            values = collectValues(*submission);
        else if (const auto payload =
                     std::dynamic_pointer_cast<Entity2DBatchPayload>(result.outputPayload))
        {
            values = payload->entities;
            removals = payload->removeEntityIds;
        }
        if (values.empty())
        {
            outcome.status = AA::ApplyStatus::Rejected;
            outcome.errorCode = QStringLiteral("no_entity");
            outcome.errorMessage = QStringLiteral("no entity to apply");
            return outcome;
        }

        // 提交前先做完整校验：任何一个无效纯值都让整批失败，且此刻尚未创建事务，
        // 所以场景与撤销栈保持零改动。不再接受 Eg::AprEntity 裸指针。
        for (const AA::Entity2DValue& value : values)
        {
            if (value.kind.isEmpty())
            {
                outcome.status = AA::ApplyStatus::Rejected;
                outcome.errorCode = QStringLiteral("null_entity");
                outcome.errorMessage = QStringLiteral("submission contains an invalid/null entity");
                return outcome;
            }
        }

        const std::string description = context.sourceCommandId.isEmpty()
            ? std::string("Draw")
            : context.sourceCommandId.toStdString();

        // 暂存阶段：DocumentTransaction 只记录变更，不落库。
        Eg::DocumentTransaction transaction(*scene, m_sceneEdit->undoManager());
        transaction.setDescription(description);
        transaction.begin();

        // 先删除（同一事务），再新增：布尔运算等「替换原图元」语义不产生残留。
        // 源图元在提交与落库之间消失说明文档已变（Stale 应先行拦截）；此处整体拒绝，
        // 事务析构回滚，场景与撤销栈零改动。
        for (qint64 id : removals)
        {
            const auto entityId = static_cast<Eg::EntityId>(id);
            if (!scene->findAprEntityById(entityId))
            {
                outcome.status = AA::ApplyStatus::Rejected;
                outcome.errorCode = QStringLiteral("source_missing");
                outcome.errorMessage = QStringLiteral("source entity disappeared before apply");
                return outcome;
            }
            transaction.deleteEntity(entityId);
        }

        for (const AA::Entity2DValue& value : values)
        {
            // applier 自建图元：纯值 -> Eg::AprEntity，不 clone 调用方临时对象。
            std::unique_ptr<Eg::AprEntity> entity = buildEntity(value);
            if (!entity)
            {
                // 不显式调用 rollback()：它在 Engine2D 的导出收敛清单里被隐藏。
                // 事务析构时（isActive）会在 Engine2D 内部完成回滚。
                outcome.status = AA::ApplyStatus::Rejected;
                outcome.errorCode = QStringLiteral("unknown_entity_kind");
                outcome.errorMessage = QStringLiteral("unsupported 2D value kind: ") + value.kind;
                return outcome;
            }

            // 与 addEntityFromPointer 对齐：保留原 ID；ID 非法 / 与场景撞号时重新分配（置 0）。
            if (entity->id > 0 && scene->findAprEntityById(entity->id))
                entity->id = 0;

            transaction.addEntity(std::move(entity));
        }

        if (!transaction.hasChanges())
        {
            outcome.status = AA::ApplyStatus::Rejected;
            outcome.errorCode = QStringLiteral("no_entity");
            outcome.errorMessage = QStringLiteral("transaction has no staged change");
            return outcome;
        }

        // 提交阶段：全部变更一次落地，只压一条撤销记录。
        // commit 校验失败时会自行 rollback，场景保持提交前状态。
        if (!transaction.commit())
        {
            outcome.status = AA::ApplyStatus::Failed;
            outcome.errorCode = QStringLiteral("commit_failed");
            outcome.errorMessage = QStringLiteral("document transaction commit failed and was rolled back");
            return outcome;
        }

        assignLayers(*scene, m_sceneEdit->layerManager(), transaction);

        outcome.status = AA::ApplyStatus::Applied;
        return outcome;
    }

    void DrawnEntity2DResultApplier::discard(const AA::AlgorithmResult& /*result*/)
    {
        // 纯值结果不携带临时产物；不改文档。
    }
}  // namespace CadPorts
