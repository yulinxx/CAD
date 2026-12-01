/**
 * @file SceneDocument2D.cpp
 * @brief 2D 场景文档实现
 *
 * 文档只做「引擎场景的 UI 外观」：场景由注入的 SceneEditService 持有，
 * 所有创建/删除都走同一个编辑服务（保证撤销语义），不再保留自建场景或
 * 临时直写路径。
 */
#include "SceneDocument2D.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine/AprEntity/EType.h"
#include "Engine/EntityIdUtils.h"
#include "Engine2D/AprEntity/AprLine.h"
#include "Engine2D/AprEntity/AprCircle.h"
#include "Engine2D/AprEntity/AprArc.h"
#include "Engine2D/AprEntity/AprPolygon.h"
#include "Engine2D/AprEntity/AprBezier2.h"
#include "Engine2D/AprEntity/AprBezier.h"
#include "Engine2D/AprEntity/AprNurbs.h"
#include "Engine2D/AprEntity/AprSmartLine.h"
#include "Engine2D/AprEntity/AprText.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine/ISceneManager.h"
#include "Ut/Vec.h"
#include "Log/AprLogger.h"

#include <algorithm>

namespace
{
    Ut::Vec2d toVec2d(const QPointF& p)
    {
        return { p.x(), p.y() };
    }

    // 稳定类型标识：不依赖 typeid 的 mangled 名，也不随界面语言变化。
    // 供 entityInfos() 这类外部读取用；展示文案仍由场景树/属性面板各自翻译。
    QString stableEntityTypeName(Eg::EType type)
    {
        switch (type)
        {
        case Eg::EType::POINT:
            return QStringLiteral("POINT");
        case Eg::EType::LINE:
            return QStringLiteral("LINE");
        case Eg::EType::POLYGON:
            return QStringLiteral("POLYGON");
        case Eg::EType::ARC:
            return QStringLiteral("ARC");
        case Eg::EType::CIRCLE:
            return QStringLiteral("CIRCLE");
        case Eg::EType::ELLIPSE:
            return QStringLiteral("ELLIPSE");
        case Eg::EType::BEZIER2:
            return QStringLiteral("BEZIER2");
        case Eg::EType::BEZIER:
            return QStringLiteral("BEZIER");
        case Eg::EType::SPLINE:
            return QStringLiteral("SPLINE");
        case Eg::EType::NURBS:
            return QStringLiteral("NURBS");
        case Eg::EType::SMARTLINE:
            return QStringLiteral("SMARTLINE");
        case Eg::EType::PATH:
            return QStringLiteral("PATH");
        case Eg::EType::TEXT:
            return QStringLiteral("TEXT");
        case Eg::EType::BAR_CODE:
            return QStringLiteral("BAR_CODE");
        case Eg::EType::QR_CODE:
            return QStringLiteral("QR_CODE");
        case Eg::EType::IMAGE:
            return QStringLiteral("IMAGE");
        case Eg::EType::MESH:
            return QStringLiteral("MESH");
        case Eg::EType::GROUP:
            return QStringLiteral("GROUP");
        case Eg::EType::UNKNOWN:
        default:
            return QStringLiteral("UNKNOWN");
        }
    }
}  // namespace

// ========== SceneDocumentBase 元数据覆盖 ==========

const char* SceneDocument2D::documentName() const
{
    return m_documentName.c_str();
}

void SceneDocument2D::setDocumentName(const char* name)
{
    m_documentName = name ? name : "";
}

const char* SceneDocument2D::filePath() const
{
    return m_filePath.c_str();
}

void SceneDocument2D::setFilePath(const char* path)
{
    m_filePath = path ? path : "";
}

bool SceneDocument2D::isModified() const
{
    // 文档的「已修改」直接取场景的脏标记：引擎层（SceneManager）是唯一事实源。
    return m_scene ? m_scene->isDirty() : false;
}

void SceneDocument2D::setModified(bool modified)
{
    if (!m_scene)
    {
        return;
    }
    if (modified)
    {
        m_scene->markDirty();
    }
    else
    {
        m_scene->clearDirty();
    }
}

SceneDocument2D::SceneDocument2D(SceneEditService* editService)
    : m_scene(editService ? editService->sceneManager() : nullptr)
    , m_editService(editService)
{
}

SceneDocument2D::~SceneDocument2D() = default;

QString SceneDocument2D::addEntity(std::unique_ptr<Eg::AprEntity> entity, const char* description)
{
    if (!m_editService || !m_scene || !entity)
    {
        return {};
    }

    Eg::AprEntity* added = m_editService->addEntity(std::move(entity), description);
    return added ? QString::number(added->id) : QString();
}

QString SceneDocument2D::createLine(const QPointF& start, const QPointF& end)
{
    auto line = std::make_unique<Eg::AprLine>(std::vector<Ut::Vec2d>{ toVec2d(start), toVec2d(end) });
    return addEntity(std::move(line), "Create Line");
}

QString SceneDocument2D::createPolyline(const QVector<QPointF>& points)
{
    if (points.size() < 2)
    {
        return {};
    }
    std::vector<Ut::Vec2d> pts;
    pts.reserve(points.size());
    for (const auto& p : points)
    {
        pts.push_back(toVec2d(p));
    }
    auto line = std::make_unique<Eg::AprLine>(pts);
    return addEntity(std::move(line), "Create Polyline");
}

QString SceneDocument2D::createCircle(const QPointF& center, double radius)
{
    auto circle = std::make_unique<Eg::AprCircle>();
    circle->basePoint = toVec2d(center);
    circle->dRadius = radius;
    return addEntity(std::move(circle), "Create Circle");
}

QString SceneDocument2D::createArc(const QPointF& center, double radius, double startDeg, double endDeg)
{
    auto arc = std::make_unique<Eg::AprArc>();
    arc->basePoint = toVec2d(center);
    arc->dRadius = radius;
    // 参数是角度制，AprArc 存弧度（旧实现直接赋值，90° 被当成 90 弧度）
    constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
    arc->dStartAngle = startDeg * kDegToRad;
    arc->dEndAngle = endDeg * kDegToRad;
    return addEntity(std::move(arc), "Create Arc");
}

QString SceneDocument2D::createPolygon(const QVector<QPointF>& vertices)
{
    if (vertices.size() < 3)
    {
        return {};
    }
    auto polygon = std::make_unique<Eg::AprPolygon>();
    polygon->nSides = static_cast<int>(vertices.size());
    // 通过 verticesMutable() 可写接口填充多边形顶点
    auto& verts = polygon->verticesMutable();
    verts.reserve(vertices.size());
    for (const auto& v : vertices)
    {
        verts.push_back(toVec2d(v));
    }
    polygon->basePoint = verts.front();
    return addEntity(std::move(polygon), "Create Polygon");
}

QString SceneDocument2D::createBezier2(const QPointF& start, const QPointF& control, const QPointF& end)
{
    auto bezier = std::make_unique<Eg::AprBezier2>();
    bezier->basePoint = toVec2d(start);
    bezier->ptCtrl = toVec2d(control);
    bezier->ptEnd = toVec2d(end);
    return addEntity(std::move(bezier), "Create Bezier2");
}

QString SceneDocument2D::createBezier(
    const QPointF& start, const QPointF& control1, const QPointF& control2, const QPointF& end)
{
    auto bezier = std::make_unique<Eg::AprBezier>();
    bezier->basePoint = toVec2d(start);
    bezier->ptCtrl0 = toVec2d(control1);
    bezier->ptCtrl1 = toVec2d(control2);
    bezier->ptEnd = toVec2d(end);
    return addEntity(std::move(bezier), "Create Bezier");
}

QString SceneDocument2D::createNurbs(const QVector<QPointF>& controlPoints)
{
    if (controlPoints.size() < 2)
    {
        return {};
    }
    auto nurbs = std::make_unique<Eg::AprNurbs>();
    nurbs->nDegree = std::min(3, static_cast<int>(controlPoints.size()) - 1);
    nurbs->reserveControlPoints(controlPoints.size());
    for (const auto& p : controlPoints)
    {
        nurbs->addControlPoint(toVec2d(p));
    }
    nurbs->updateKnots();
    return addEntity(std::move(nurbs), "Create NURBS");
}

QString SceneDocument2D::createSmartLine(const QVector<QPointF>& points)
{
    if (points.size() < 2)
    {
        return {};
    }
    auto smartLine = std::make_unique<Eg::AprSmartLine>();
    for (int i = 0; i < static_cast<int>(points.size()) - 1; ++i)
    {
        auto segment =
            std::make_unique<Eg::AprLine>(std::vector<Ut::Vec2d>{ toVec2d(points[i]), toVec2d(points[i + 1]) });
        smartLine->addSegment(segment.release(), true);
    }
    return addEntity(std::move(smartLine), "Create SmartLine");
}

QString SceneDocument2D::createText(const QPointF& position, const QString& text, double height)
{
    if (text.isEmpty() || height <= 0.0)
    {
        return {};
    }
    auto textEntity = std::make_unique<Eg::AprText>();
    const auto strText = text.toStdString();
    textEntity->basePoint = toVec2d(position);
    textEntity->setText(strText.c_str());
    textEntity->dHeight = height;
    return addEntity(std::move(textEntity), "Create Text");
}

QString SceneDocument2D::createSpline(const QVector<QPointF>& points)
{
    if (points.size() < 2)
    {
        return {};
    }
    auto nurbs = std::make_unique<Eg::AprNurbs>();
    nurbs->nDegree = std::min(3, static_cast<int>(points.size()) - 1);
    nurbs->reserveControlPoints(points.size());
    for (const auto& p : points)
    {
        nurbs->addControlPoint(toVec2d(p));
    }
    nurbs->updateKnots();
    return addEntity(std::move(nurbs), "Create Spline");
}

QString SceneDocument2D::entityIdAt(const QPointF& point, double tolerance) const
{
    if (!m_scene)
    {
        return {};
    }
    auto hits = m_scene->queryByPoint(toVec2d(point), tolerance);
    if (hits.empty())
    {
        return {};
    }
    return QString::number(hits.front()->id);
}

QVector<QString> SceneDocument2D::allEntityIdsQ() const
{
    QVector<QString> ids;
    if (!m_scene)
    {
        return ids;
    }
    auto all = m_scene->getAllEntities();
    ids.reserve(static_cast<int>(all.size()));
    for (const auto& e : all)
    {
        ids.push_back(QString::number(e->id));
    }
    return ids;
}

QVector<SceneEntityInfo2D> SceneDocument2D::entityInfos() const
{
    QVector<SceneEntityInfo2D> infos;
    if (!m_scene)
    {
        return infos;
    }
    auto all = m_scene->getAllEntities();
    infos.reserve(static_cast<int>(all.size()));
    for (const auto& e : all)
    {
        SceneEntityInfo2D info;
        info.id = QString::number(e->id);
        // 稳定 ASCII 标识，替换原先 typeid(*e).name() 的 mangled 结果。
        info.type = stableEntityTypeName(e->eType);
        infos.push_back(info);
    }
    return infos;
}

bool SceneDocument2D::tryRemoveEntity(const QString& id)
{
    bool ok = false;
    const Eg::EntityId eid = static_cast<Eg::EntityId>(id.toULongLong(&ok));
    if (!ok || !m_scene)
    {
        APR_WARNF("[SceneDocument2D] remove rejected: invalid entity id '%s'", qPrintable(id));
        return false;
    }

    if (!m_scene->findAprEntityById(eid))
    {
        APR_WARNF("[SceneDocument2D] remove rejected: entity not found '%s'", qPrintable(id));
        return false;
    }

    if (!m_editService)
    {
        APR_WARNF("[SceneDocument2D] remove rejected: document has no edit service '%s'", qPrintable(id));
        return false;
    }

    m_editService->deleteEntities({ eid }, "Delete Entity");
    APR_DEBUGF("[SceneDocument2D] entity removed: id=%s via=SceneEditService", qPrintable(id));
    return true;
}

void SceneDocument2D::removeEntity(const QString& id)
{
    (void)tryRemoveEntity(id);
}

void SceneDocument2D::forEachEntityId(void (*visitor)(const char*, void*), void* ctx) const
{
    if (!m_scene || !visitor)
    {
        return;
    }
    auto all = m_scene->getAllEntities();
    for (const auto& e : all)
    {
        std::string idStr = std::to_string(e->id);
        visitor(idStr.c_str(), ctx);
    }
}

void SceneDocument2D::removeEntity(const char* id)
{
    if (!id)
    {
        APR_WARN("[SceneDocument2D] remove rejected: null entity id");
        return;
    }

    (void)tryRemoveEntity(QString::fromUtf8(id));
}

void SceneDocument2D::clear()
{
    if (!m_scene)
    {
        return;
    }

    const auto count = m_scene->getEntityCount();
    m_scene->clearScene();
    APR_DEBUGF("[SceneDocument2D] document cleared: entities=%lld", static_cast<long long>(count));
}

Eg::ISceneContext* SceneDocument2D::sceneContext() const
{
    if (m_editService && m_editService->sceneManager())
    {
        return m_editService->sceneManager();
    }
    return m_scene;
}
