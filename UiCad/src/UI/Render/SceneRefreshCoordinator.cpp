/**
 * @file SceneRefreshCoordinator.cpp
 * @brief 场景刷新协调器实现 — 四级刷新策略与增量渲染管线
 *
 */
#include "SceneRefreshCoordinator.h"
#include "RenderWidget.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine/AprEntity/AprEntity.h"
#include "Engine/Layer/AprLayer.h"
#include "Engine2D/AprEntity/AprImage.h"
#include "Engine2D/AprEntity/AprText.h"
#include "Engine2D/AprEntity/AprPolygon.h"
#include "Engine2D/Geometry/EntityGeometryEmitter.h"
#include "Engine2D/Render/SelectionOutlineBuilder.h"
#include "Engine/AprEntity/EType.h"

#include "UI2D/Option/TextGroupNaming.h"
#include "Engine/Parallel/EngineParallel.h"

#include "Ut/BBox2d.h"

#include "Log/AprLogger.h"
#include "Log/AprPerfCounter.h"

namespace
{
    // 场景更新节流时间（毫秒）— 16ms 约等于 60fps，合并短时间内的多次场景变更
    constexpr int kSceneUpdateDelay = 16;

    // 单次场景变更通知覆盖的图元数上限：超过即按批量写入处理，直接升级全量刷新。
    // 导入/算法落库这类批量写入会一次性产生海量变更：逐图元 clone 快照 + 增量 upsert
    // 的代价远超一次带视口裁剪的全量重建，而且增量路径没有裁剪，会把视口外图元也塞进 GPU。
    constexpr size_t kBulkChangeThreshold = 16384;

    /// 取图元所属图层的绘制序号（0 = 最上层），供增量路径构造 z-order。
    ///
    /// 增量路径的图元快照是 clone，**不复制图层指针**，所以只能查活对象。
    /// 只在主线程调用（SceneManager 的契约是只有主线程可以访问）；
    /// 并行离散化那条路径必须提前在主线程把本值取好带进 job。
    uint32_t layerIndexOfEntity(Eg::SceneManager* sm, Eg::EntityId id)
    {
        if (sm == nullptr)
        {
            return 0;
        }
        const Eg::AprEntity* entity = sm->findEntityById(id);
        const Eg::AprLayer* layer = entity != nullptr ? entity->layer() : nullptr;
        if (layer == nullptr || layer->getIndex() <= 0)
        {
            return 0;
        }
        return static_cast<uint32_t>(layer->getIndex());
    }

    // P5 收口: RAII 帧计时器，自动管理 beginFrame/endFrame，消除 4 处重复的 null 检查 + 调用
    class ScopedFrameTimer
    {
    public:
        explicit ScopedFrameTimer(FrameTimer* timer)
            : m_timer(timer)
        {
            if (m_timer)
            {
                m_timer->beginFrame();
            }
        }

        ~ScopedFrameTimer()
        {
            if (m_timer)
            {
                m_timer->endFrame();
            }
        }

    private:
        FrameTimer* m_timer;
    };

    /// 图元是否属于某个文字块（顶层群组名带 Text 元数据，或用旧版纯 "Text" 命名）。
    /// 文字块内部是 "Text > Char > SmartLine" 的多层群组，只认叶子往上找到最外层。
    /// 只在选中判定里调用（数量等于选中图元数），不会遍历整场景。
    bool isInsideTextGroup(const Eg::AprEntity* entity)
    {
        const Eg::AprGroup* group = entity != nullptr ? entity->group() : nullptr;
        if (group == nullptr)
        {
            return false;
        }
        while (group->parentGroup() != nullptr)
        {
            group = group->parentGroup();
        }
        return UiText::isTextGroupName(QString::fromStdString(group->nameStr()));
    }
}  // namespace

SceneRefreshCoordinator::SceneRefreshCoordinator(QObject* parent)
    : QObject(parent)
{
    m_sceneUpdateTimer = new QTimer(this);
    m_sceneUpdateTimer->setSingleShot(true);
    m_sceneUpdateTimer->setInterval(kSceneUpdateDelay);
    connect(m_sceneUpdateTimer, &QTimer::timeout, this, &SceneRefreshCoordinator::updateSceneRender);

    // 曲线 LOD 独立消费定时器：32ms 单次触发，每次处理一批后若还有剩余则自行续跑。
    // 与 m_sceneUpdateTimer 解耦，确保场景操作密集时 LOD 分批仍能稳定推进。
    m_curveLodTimer = new QTimer(this);
    m_curveLodTimer->setSingleShot(true);
    m_curveLodTimer->setInterval(RenderSubmitScheduler::kPumpIntervalMs);
    connect(m_curveLodTimer, &QTimer::timeout, this, &SceneRefreshCoordinator::onCurveLodTimer);

    // 单次定时器触发完就停了：把「续跑」能力注入 RenderSubmitScheduler，
    // 让它在批次未消费完、finishQueue 重收集等内部路径上都能真正重启定时器。
    // 这是修复「队列 > 2000 时只消费一批就停住」的关键——旧实现里
    // RenderSubmitScheduler::ensurePump() 是空函数，定时器永远不会被再次唤醒。
    m_submitScheduler.setPumpCallback([this]() { ensureCurveLodPump(); });

    // 「选中时隐藏本体」的判定实时求值：管理器不持有选中集/开关副本，
    // 避免拖动强制显示、轮廓预算翻转等路径漏同步导致选中本体被 LOD 重新画回。
    // 类型门槛同 canHideSelectedBody：位图/色块/文字没有轮廓替代视觉，不能隐藏本体。
    m_submitScheduler.setSelectionHiddenPredicate([this](uint64_t uid) {
        if (!hideSelectedEffective() || m_cachedSelectedIds.count(uid) == 0)
        {
            return false;
        }
        const Eg::AprEntity* entity =
            m_sceneManager != nullptr ? m_sceneManager->findEntityById(static_cast<Eg::EntityId>(uid)) : nullptr;
        return canHideSelectedBody(entity);
    });
}

SceneRefreshCoordinator::~SceneRefreshCoordinator()
{
    stop();
    // 必须解绑：视口只是弱引用调度器，调度器先走的话它会留着一个悬空指针，
    // 下一次覆盖层写入就会打到已析构对象上。
    if (m_renderWidget)
    {
        m_renderWidget->setRefreshScheduler(nullptr);
        m_renderWidget = nullptr;
    }
}

void SceneRefreshCoordinator::setRenderWidget(RenderWidget* widget)
{
    // 解绑旧视口：否则它会继续把刷新意图打到一个已经不属于自己的调度器上
    if (m_renderWidget && m_renderWidget != widget)
    {
        m_renderWidget->setRefreshScheduler(nullptr);
    }
    m_renderWidget = widget;
    // 拆分出的三个辅助类各自持有 widget 指针，同步更新
    m_bitmapReconciler.setRenderWidget(widget);
    m_textReconciler.setRenderWidget(widget);
    m_entityIdLabelReconciler.setRenderWidget(widget);
    m_submitScheduler.setRenderWidget(widget);
    // 反向注入：视口内部的覆盖层 / 位图 / 文字 / 视图矩阵这几类刷新
    // 原来是裸调 update() 完全绕过调度器的，注入后统一经 requestRepaint() 汇入。
    // 这是「所有 2D 刷新来源都能从 pendingLevel() 推理」的前提。
    if (m_renderWidget)
    {
        m_renderWidget->setRefreshScheduler(this);
    }
}

void SceneRefreshCoordinator::setSceneContext(Eg::ISceneContext* ctx)
{
    // 观察者注册收敛 — 切换场景时自动注销旧观察者、注册新观察者
    // 观察者模式是 2D 特有扩展；2D 路径唯一实现是 SceneManager，
    // 全局 -fvisibility=hidden 下 dynamic_cast 跨 DLL 不可靠，用 static_cast。
    if (m_sceneManager)
    {
        m_sceneManager->removeObserver(this);
    }
    // C5：维度不是 2D 时收起指针，后续观察者/刷新路径统一按 null 处理，
    // 不再把 3D 上下文硬转成 2D 场景（UB）。
    m_sceneManager = (ctx && ctx->dimension() == Eg::SceneDimension::TwoD)
        ? static_cast<Eg::SceneManager*>(ctx)
        : nullptr;
    m_submitScheduler.setSceneManager(m_sceneManager);
    // 场景切换后旧队列里的实体 ID 已不属于当前场景，直接丢弃；
    // 新场景由随后的全量刷新按当前缩放重新装配。
    m_submitScheduler.clearQueue();

    // 同步当前选中集缓存：场景可能带着已有选中集被 attach，后续 LOD 的
    // 「隐藏选中本体」过滤与增量刷新都要用这份快照。不在这里建立的话，
    // 要等到第一次选择变化才会填充，期间缩放会把选中本体重新画出来。
    m_lastSelectedIds.clear();
    m_cachedSelectedIds.clear();
    if (m_sceneManager)
    {
        m_sceneManager->forEachSelected([this](Eg::AprEntity* entity) {
            if (entity != nullptr)
            {
                m_cachedSelectedIds.insert(static_cast<uint64_t>(entity->id));
            }
        });
        m_lastSelectedIds = m_cachedSelectedIds;
        m_selectedIdsCacheValid = true;
        // 同一步锚定「上次实际生效的隐藏状态」：新场景的选中集可能一 attach
        // 就被隐藏，若这里仍保持默认 false，紧接着的取消选中不会走
        // 「上次摘掉过 → 需要加回」分支，被隐藏的本体会留在世界层外。
        m_lastHideSelectedEffective = hideSelectedEffective();

        // 同步游标到当前修订号，避免程序启动后立即触发 FullRefresh
        // （场景加载后 revision 可能已经很大，但 m_lastCursor 初始为 0）
        m_lastCursor = m_sceneManager->currentRevision();
        m_sceneManager->addObserver(this);
    }

    // 换场景后旧的覆盖范围不再成立：首次相机变化会强制做一次全量装配。
    m_builtVisibleBox = Ut::BBox2d{};
    // 标签账本与图元 ID 不能跨场景复用；同时清除旧的视口裁剪盒。
    m_entityIdLabelReconciler.reset();
}

std::unordered_set<uint64_t> SceneRefreshCoordinator::takePendingDirtyIds()
{
    std::unordered_set<uint64_t> result;
    result.reserve(m_pendingDirtyIds.size());
    for (auto id : m_pendingDirtyIds)
    {
        result.insert(static_cast<uint64_t>(id));
    }
    m_pendingDirtyIds.clear();
    return result;
}

std::unordered_set<uint64_t> SceneRefreshCoordinator::takePendingDeletedIds()
{
    std::unordered_set<uint64_t> result;
    result.reserve(m_pendingDeletedIds.size());
    for (auto id : m_pendingDeletedIds)
    {
        result.insert(static_cast<uint64_t>(id));
    }
    m_pendingDeletedIds.clear();
    return result;
}

void SceneRefreshCoordinator::stop()
{
    if (m_sceneUpdateTimer)
    {
        m_sceneUpdateTimer->stop();
    }
    if (m_curveLodTimer)
    {
        m_curveLodTimer->stop();
    }
    // 停止后不再有消费泵：残留队列必须清掉，避免下次 attach 时消费过期 ID。
    m_submitScheduler.clearQueue();
    // 观察者注销 — 在 stop() 中统一处理，避免析构时 SceneManager 已销毁（UAF）
    if (m_sceneManager)
    {
        m_sceneManager->removeObserver(this);
        m_sceneManager = nullptr;
    }
}

void SceneRefreshCoordinator::markEntityDirty(uint64_t entityId)
{
    // 只补精度，不动级别：级别由 request* / onSceneChanged 决定
    m_pendingDirtyIds.insert(static_cast<Eg::EntityId>(entityId));
}

void SceneRefreshCoordinator::markEntityDeleted(uint64_t entityId)
{
    const auto id = static_cast<Eg::EntityId>(entityId);
    m_pendingDirtyIds.erase(id);
    m_pendingDeletedIds.insert(id);
}

UI::SceneRefreshLevel SceneRefreshCoordinator::pendingLevel() const
{
    return m_refreshLevel;
}

void SceneRefreshCoordinator::flushPendingRefresh()
{
    // 跳过节流立刻派发：定时器仍要停掉，否则待办已清空还会空跑一次
    if (m_sceneUpdateTimer)
    {
        m_sceneUpdateTimer->stop();
    }
    updateSceneRender();
}

void SceneRefreshCoordinator::beginRefreshSuppression()
{
    ++m_suppressionDepth;
}

void SceneRefreshCoordinator::endRefreshSuppression()
{
    if (m_suppressionDepth > 0)
    {
        --m_suppressionDepth;
    }
    if (m_suppressionDepth > 0)
    {
        return;
    }

    if (m_suppressedSceneChanged)
    {
        m_suppressedSceneChanged = false;
        // 重新走一遍变更收集：游标落在压实后的日志下界之前时 readChanges 会失败，
        // onSceneChanged 内部自动升级为全量刷新 —— 97 万图元级导入正是这种情形；
        // 小批量导入则收集出精确脏集合，保持增量路径。
        onSceneChanged();
    }

    // 抑制期间被压下的其它刷新意图（如视口适配触发的全量）在这里一次性补做；
    // 没有任何待办时是廉价空转。
    if (m_refreshLevel > RefreshLevel::None)
    {
        flushPendingRefresh();
    }
}

void SceneRefreshCoordinator::prepareForBulkAdd(size_t estimatedEntityCount)
{
    if (m_renderWidget)
    {
        m_renderWidget->prepareForBulkAdd(estimatedEntityCount);
    }
}

void SceneRefreshCoordinator::setPerfMonitorEnabled(bool enabled)

{
    if (enabled && !m_frameTimer)
    {
        m_frameTimer = std::make_unique<FrameTimer>();
        APR_DEBUG("[SceneRefreshCoordinator] Frame performance monitoring enabled");
    }
    else if (!enabled && m_frameTimer)
    {
        if (m_frameTimer->frameCount() > 0)
        {
            m_frameTimer->report();
        }
        m_frameTimer.reset();
        APR_DEBUG("[SceneRefreshCoordinator] Frame performance monitoring disabled");
    }
}

// 场景更新节流：通过定时器合并短时间内的多次场景变更到一次 updateSceneRender() 调用
void SceneRefreshCoordinator::scheduleSceneUpdate()
{
    if (m_refreshLevel < RefreshLevel::LightUpdate)
    {
        m_refreshLevel = RefreshLevel::LightUpdate;
    }
    if (m_suppressionDepth > 0)
    {
        // 批量写入抑制期间：级别已记录，不启动定时器 ——
        // 结束抑制后由 endRefreshSuppression 统一派发
        return;
    }
    if (m_sceneUpdateTimer && !m_sceneUpdateTimer->isActive())
    {
        m_sceneUpdateTimer->start();
    }
}

void SceneRefreshCoordinator::requestRepaint()
{
    // 纯视觉刷新：仅调用 update()，不启动定时器，不触碰渲染数据
    if (m_refreshLevel < RefreshLevel::Repaint)
    {
        m_refreshLevel = RefreshLevel::Repaint;
    }
    if (m_renderWidget)
    {
        m_renderWidget->update();
    }
}

void SceneRefreshCoordinator::scheduleFullRefresh()
{
    if (m_suppressionDepth > 0)
    {
        // 批量写入抑制期间：级别保持 FullRefresh，不启动定时器，
        // 结束抑制后由 endRefreshSuppression 统一派发
        return;
    }
    if (m_sceneUpdateTimer && !m_sceneUpdateTimer->isActive())
    {
        m_sceneUpdateTimer->start();
    }
    else if (!m_sceneUpdateTimer)
    {
        updateSceneRender();
    }
}

bool SceneRefreshCoordinator::hideSelectedEffective() const
{
    // 拖动中强制显示选中图元，忽略隐藏设置
    if (m_forceShowSelectedDuringDrag)
    {
        return false;
    }

    // 开关 + 「虚线此刻真的画得出来」二者必须同时成立，理由见头文件。
    return m_renderWidget != nullptr && m_renderWidget->hideSelectedOriginalEffective();
}

bool SceneRefreshCoordinator::canHideSelectedBody(const Eg::AprEntity* entity)
{
    if (!entity)
    {
        return false;
    }

    // 文字块虽然是 SMARTLINE（类型门槛放行），但一整块的视觉就是这些轮廓折线本身：
    // 本体摘掉后只剩 1px 虚线，字号一正常看过去就是「文字消失了」。文字必须留在世界层，
    // 与头文件里「位图/色块/文字没有替代视觉」的约定保持一致。
    if (isInsideTextGroup(entity))
    {
        return false;
    }

    // 位图/色块等离散不出轮廓路径：隐藏本体后没有任何替代视觉，等于把图元抹掉
    return Eg::SelectionOutlineBuilder::supportsSelectionOutline(entity);
}

std::unordered_set<uint64_t> SceneRefreshCoordinator::selectedBodyHideIds() const
{
    std::unordered_set<uint64_t> ids;
    if (!hideSelectedEffective() || m_sceneManager == nullptr)
    {
        return ids;
    }

    ids.reserve(m_cachedSelectedIds.size());
    for (uint64_t uid : m_cachedSelectedIds)
    {
        const Eg::AprEntity* entity = m_sceneManager->findEntityById(static_cast<Eg::EntityId>(uid));
        if (canHideSelectedBody(entity))
        {
            ids.insert(uid);
        }
    }
    return ids;
}

void SceneRefreshCoordinator::setForceShowSelectedDuringDrag(bool forceShow)
{
    if (m_forceShowSelectedDuringDrag != forceShow)
    {
        m_forceShowSelectedDuringDrag = forceShow;
        // 状态变化后需要刷新场景以应用新的隐藏/显示逻辑
        scheduleSceneUpdate();
    }
}

void SceneRefreshCoordinator::requestLightRefresh()
{
    // 增量刷新：通过定时器合并，收集脏 ID 后增量提交
    // 如果当前已经是 FullRefresh，不降级
    if (m_refreshLevel < RefreshLevel::LightUpdate)
    {
        m_refreshLevel = RefreshLevel::LightUpdate;
    }
    if (m_sceneUpdateTimer && !m_sceneUpdateTimer->isActive())
    {
        m_sceneUpdateTimer->start();
    }
}

void SceneRefreshCoordinator::requestFullRefresh()
{
    // 追踪：谁在反复调用 requestFullRefresh
    static std::chrono::steady_clock::time_point s_lastLog;
    auto now = std::chrono::steady_clock::now();
    if (now - s_lastLog >= std::chrono::milliseconds(1000))
    {
        s_lastLog = now;
        APR_DEBUGF(
            "[SceneRefreshCoordinator] requestFullRefresh called (prevLevel=%d)", static_cast<int>(m_refreshLevel));
    }

    // 全量刷新：重建所有渲染数据
    m_refreshLevel = RefreshLevel::FullRefresh;
    scheduleFullRefresh();
}

void SceneRefreshCoordinator::applyLayerVisibilityChanged(int layerId, bool visible)
{
    if (!m_renderWidget || !m_sceneManager)
    {
        return;
    }

    if (visible)
    {
        // 重新显示：要把该图层重新上传。全量路径带视口裁剪（只上传视口 1.25 倍余量内的
        // 几何），增量路径没有裁剪 —— 直接增量会把视口外的图元也塞进 GPU。
        requestFullRefresh();
        return;
    }

    // 隐藏：只摘掉该层当前在 GPU 上的几何。
    // 逐条 removeRenderEntities 每次都要切一次渲染上下文，隐藏一个大图层就是十万次调用；
    // 这里收集后一次批量提交。
    std::vector<uint64_t> toRemove;
    m_sceneManager->forEachEntity([layerId, &toRemove, this](Eg::AprEntity* entity) {
        if (!entity || entity->layerId() != layerId)
        {
            return;
        }
        const uint64_t uid = static_cast<uint64_t>(entity->id);
        if (m_renderedEntityIds.count(uid) != 0)
        {
            toRemove.push_back(uid);
        }
    });

    if (!toRemove.empty())
    {
        for (uint64_t uid : toRemove)
        {
            m_renderedEntityIds.erase(uid);
        }
        m_renderWidget->removeRenderEntities(toRemove);
    }

    // 位图 / 文字：它们的世界层条目由各自的 reconciler 维护，期望集合已排除隐藏图层，
    // 这里对账一次即可把该层的位图与文字摘掉。
    // hideSelected 固定传 false：位图/文字没有轮廓替代视觉，选中时本体必须保持显示。
    const std::unordered_set<Eg::EntityId> noDirty;
    m_bitmapReconciler.reconcile(m_sceneManager, false, m_cachedSelectedIds, false, noDirty);
    m_textReconciler.reconcile(m_sceneManager, false, m_cachedSelectedIds, false, noDirty);
    // 图层显隐不进入图元 dirty 流，必须用全量标签对账摘掉隐藏图层的残留。
    m_entityIdLabelReconciler.reconcile(m_sceneManager, true, noDirty);

    // 隐藏图层的曲线不再参与 LOD 收集：RenderSubmitScheduler 的 isRenderable 已按图层可见性过滤，
    // 队列里残留的条目在消费时会被跳过，这里不需要额外清理队列（清了反而会让下一次
    // 收集从头扫一遍）。

    m_renderWidget->update();
}

// 曲线 LOD 消费泵：启动独立的 LOD 定时器，与场景更新定时器完全解耦。
// 场景操作频繁时两个定时器互不干扰，LOD 分批能稳定每 32ms 推进一次。
void SceneRefreshCoordinator::ensureCurveLodPump()
{
    // 场景/视口已解绑时旧队列已失效：不启动定时器空转。
    if (!m_renderWidget || !m_sceneManager)
    {
        return;
    }
    if (m_curveLodTimer && !m_curveLodTimer->isActive())
    {
        m_curveLodTimer->start();
    }
    else if (!m_curveLodTimer)
    {
        processCurveLodBatch();
    }
}

// LOD 定时器 slot：执行一批；队列未空时由 RenderSubmitScheduler 的 pump 回调续跑。
void SceneRefreshCoordinator::onCurveLodTimer()
{
    if (m_submitScheduler.empty())
    {
        finishCurveLodQueue();
        return;
    }

    processCurveLodBatch();
}

void SceneRefreshCoordinator::finishCurveLodQueue()
{
    // finishQueue 内部会处理「排队期间又要求重新收集」的待办；重收集出的
    // 新队列会通过注入的 pump 回调自行重启定时器，这里无需再重复判断。
    m_submitScheduler.finishQueue();
}

void SceneRefreshCoordinator::requestCurveLodRefresh()
{
    if (!m_sceneManager || !m_renderWidget)
    {
        return;
    }

    // 过期判据与队列收集的语义已整体移交 RenderSubmitScheduler。
    // 队列未排空时它只记待办不打断批次；排空后由 finishCurveLodQueue 重新评估。
    m_submitScheduler.requestRefresh();
    if (!m_submitScheduler.empty())
    {
        ensureCurveLodPump();
    }
}

void SceneRefreshCoordinator::requestViewportRefresh()
{
    // 全量刷新只上传视口 1.25 倍余量内的几何（见 gatherGeometry 的视口裁剪）。
    // 相机移出该范围后，新进入视野的直线/点/填充等非曲线图元从未上过 GPU，
    // 仅 requestRepaint() 补不出来 —— 必须重新做一次全量装配。
    //
    // 范围之内仍然只推进曲线 LOD：普通图元不随缩放变化，无需重建；
    // 曲线精度由 LOD 的缩放滞后判据单独处理。
    if (m_sceneManager && m_renderWidget)
    {
        float bounds[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        if (m_renderWidget->visibleWorldBounds(bounds))
        {
            const Ut::BBox2d visibleBox(static_cast<double>(bounds[0]),
                static_cast<double>(bounds[1]),
                static_cast<double>(bounds[2]),
                static_cast<double>(bounds[3]));
            if (!m_builtVisibleBox.isValid())
            {
                // 尚未装配过（首载 / 换场景后）：无账本可做差分，走全量重建建立初始覆盖
                requestFullRefresh();
                return;
            }
            if (!m_builtVisibleBox.contains(visibleBox))
            {
                // 已装配过但相机移出覆盖范围（平移 / 缩小）：增量补入 + 回收，
                // 替代原先「移出即整场景全量重建」—— 这是缩放卡顿的主因。
                requestViewportExtension();
                return;
            }
        }
    }

    requestCurveLodRefresh();
}

// 相机移出已装配范围时的增量对账：以新可视盒（含 1.25 倍余量）为准，
// 与已渲染账本做差分 —— 补新进视野的图元、回收移出视野的图元，
// 跨多帧由扩展队列消费，避免一次性同步重建整份场景（消除缩放卡顿）。
void SceneRefreshCoordinator::requestViewportExtension()
{
    if (!m_sceneManager || !m_renderWidget)
    {
        return;
    }

    const Ut::BBox2d newBox = expandedVisibleBox();
    if (!newBox.isValid())
    {
        // 矩阵退化拿不到可视盒：无法做范围差分，退回全量重建兜底
        m_entityIdLabelReconciler.clearVisibleWorldBounds();
        requestFullRefresh();
        return;
    }

    // 标签与几何扩展路径同步更新查询盒。标签只依赖场景空间索引和文字账本，
    // 不等待几何扩展队列消费即可先在下一帧显示/摘除。
    m_entityIdLabelReconciler.setVisibleWorldBounds(newBox);
    m_entityIdLabelReconciler.reconcile(m_sceneManager, /*fullReconcile=*/true, {}, {});

    // 目标可见集：与全量账本收集共用同一判据（collectDesiredGeometryIds → isDesiredOnGeometryLayer）
    const bool hideSelected = hideSelectedEffective();
    std::unordered_set<uint64_t> inBox;
    collectDesiredGeometryIds(newBox, hideSelected, inBox);

    // 回收：账本里已不在新覆盖盒内的图元（平移/缩小移出视野）。增量补入只增不减，
    // 若不回收，长时间平移会让 GPU 几何无限增长 —— 这是替代全量重建必须补上的一环。
    std::vector<uint64_t> toRemove;
    for (uint64_t uid : m_renderedEntityIds)
    {
        if (inBox.find(uid) == inBox.end())
        {
            toRemove.push_back(uid);
        }
    }
    if (!toRemove.empty())
    {
        m_renderWidget->removeRenderEntities(toRemove);
        for (uint64_t uid : toRemove)
        {
            m_renderedEntityIds.erase(uid);
        }
    }

    // 补入：在新覆盖盒内但尚未上 GPU 的图元。分两档处理：
    //   - 可视盒内的必须**同步**补入：异步泵每 32ms 才消费一批，连续拖动时
    //     前缘会一直空着，直到松手后队列排空 —— 这正是「拖动时渲染异常、
    //     松手后恢复」的主因；
    //   - 只落在 1.25 倍余量环里的继续异步预取，平移时才不会每次都卡在同步上传上。
    const Ut::BBox2d visibleBox = visibleWorldBox();
    std::unordered_set<uint64_t> inVisible;
    if (visibleBox.isValid())
    {
        collectDesiredGeometryIds(visibleBox, hideSelected, inVisible);
    }

    std::vector<uint64_t> toAdd;
    std::vector<uint64_t> toAddNow;
    toAdd.reserve(inBox.size());
    for (uint64_t uid : inBox)
    {
        if (m_renderedEntityIds.find(uid) != m_renderedEntityIds.end())
        {
            continue;
        }
        if (inVisible.find(uid) != inVisible.end())
        {
            toAddNow.push_back(uid);
        }
        else
        {
            toAdd.push_back(uid);
        }
    }

    // 可视盒内要同步补入的量过大时改走一次全量重建：逐图元 upsert 绕开了
    // gatherGeometry 的网格排序批量装配，海量图元下比带裁剪的全量重建慢得多。
    // 典型触发：导入后 zoomToFit（导入末尾的全量刷新用的还是 fit 之前的相机，
    // fit 后几乎整份场景都落在「已构建盒」之外）。与 onSceneChanged 共用同一阈值。
    // 同步执行（不等 16ms 定时器）：上面已经回收了移出盒的图元，拖到下一拍会空一帧。
    if (toAddNow.size() > kBulkChangeThreshold)
    {
        APR_DEBUGF("[SceneRefreshCoordinator] viewport extension needs %zu sync upsert(s) > %zu, "
                   "escalating to full refresh",
            toAddNow.size(),
            kBulkChangeThreshold);
        requestFullRefresh();
        flushPendingRefresh();
        return;
    }

    // 可视盒内同步补入；失败（几何仓写入失败等）的条目回落到异步队列重试，
    // 只把真正提交成功的写进账本，避免账本与 GPU 内容不一致。
    if (!toAddNow.empty())
    {
        const bool ok = m_renderWidget->upsertRenderEntities(
            toAddNow,
            [this](uint64_t uid) -> const Eg::AprEntity* {
                return m_sceneManager->findEntityById(static_cast<Eg::EntityId>(uid));
            },
            [this](uint64_t uid) -> uint32_t {
                return layerIndexOfEntity(m_sceneManager, static_cast<Eg::EntityId>(uid));
            });
        if (ok)
        {
            for (uint64_t uid : toAddNow)
            {
                m_renderedEntityIds.insert(uid);
            }
        }
        else
        {
            APR_WARNF("[Scene] viewport extension sync upsert failed: %zu entities, fallback to async",
                toAddNow.size());
            toAdd.insert(toAdd.end(), toAddNow.begin(), toAddNow.end());
        }
    }

    // 每轮对账只回收扩展队列中**已消费的前缀**，未消费的剩余项保留，随后与本次
    // 差分去重追加：旧实现整队清空，连续平移时上一轮没提交完的条目被丢弃，
    // 前缘会反复缺块。
    m_submitScheduler.compactExtensionQueue();

    // 对账完成：不重置 LOD 队列（未消费的升级进度继续有效），也不推进已收集盒 ——
    // 对账只补入/回收 GPU 图元，不代表这块区域做过曲线精度收集。
    // 随即按「缩放滞后 + 已收集范围」重新评估一次：移出视野期间错过的升级
    // （放大后再平移回来）在这里补上，新进视野的曲线也按需追加进队列。
    requestCurveLodRefresh();

    // 覆盖盒前移到本轮对账目标：期间相机若再移出会重新触发对账（安全：重算差分即可）
    m_builtVisibleBox = newBox;

    if (!toAdd.empty())
    {
        m_submitScheduler.enqueueViewportExtension(toAdd);
        ensureCurveLodPump();
    }
}

// 「谁该在几何 GPU 层」的唯一判据 —— 全量账本收集与视口增量对账共用。
// 判据与 gatherGeometry（SceneManager::gatherGeometry）严格对齐：
//   几何非法 / 无图层 / 图层隐藏 / 本体隐藏 / bbox 无效 都不上 GPU。
// isValid() 必须与空间索引 isIndexableEntity 一致：非法几何不在索引里，
// 若 GPU 仍渲染，queryByBox 账本会漏记。旧实现「layer==null 也入账、bbox 无效也入账」
// 会把 GPU 上不存在的图元记进账本，增量路径对账时可能误走 modifyRenderEntity。
bool SceneRefreshCoordinator::isDesiredOnGeometryLayer(const Eg::AprEntity* e, bool hideSelected) const
{
    if (!e || !e->visible() || !e->isValid())
    {
        return false;
    }
    const Eg::AprLayer* layer = e->layer();
    if (!layer || !layer->isVisible())
    {
        return false;
    }
    if (!e->getBbox().isValid())
    {
        return false;
    }
    // 「选中时隐藏本体」：选中集里的本体不入几何层（由虚线轮廓覆盖层表达）。
    // 只有能离散出轮廓的类型才允许隐藏；位图/色块/文字没有替代视觉，本体必须留在世界层。
    if (hideSelected && m_cachedSelectedIds.count(static_cast<uint64_t>(e->id)))
    {
        return !canHideSelectedBody(e);
    }
    return true;
}

// 当前可视世界盒（不加余量）；矩阵退化（拿不到可视盒）返回无效盒。
Ut::BBox2d SceneRefreshCoordinator::visibleWorldBox() const
{
    if (!m_renderWidget)
    {
        return Ut::BBox2d{};
    }
    float bounds[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (!m_renderWidget->visibleWorldBounds(bounds))
    {
        return Ut::BBox2d{};
    }
    return Ut::BBox2d(static_cast<double>(bounds[0]),
        static_cast<double>(bounds[1]),
        static_cast<double>(bounds[2]),
        static_cast<double>(bounds[3]));
}

// 当前可视世界盒按 cull 余量外扩；矩阵退化（拿不到可视盒）返回无效盒。
Ut::BBox2d SceneRefreshCoordinator::expandedVisibleBox() const
{
    if (!m_renderWidget)
    {
        return Ut::BBox2d{};
    }
    float bounds[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (!m_renderWidget->visibleWorldBounds(bounds))
    {
        return Ut::BBox2d{};
    }
    constexpr double kCullMargin = 1.25;
    const double cx = 0.5 * (static_cast<double>(bounds[0]) + bounds[2]);
    const double cy = 0.5 * (static_cast<double>(bounds[1]) + bounds[3]);
    const double hw = 0.5 * (bounds[2] - bounds[0]) * kCullMargin;
    const double hh = 0.5 * (bounds[3] - bounds[1]) * kCullMargin;
    return Ut::BBox2d(cx - hw, cy - hh, cx + hw, cy + hh);
}

// 收集 box 内所有应上几何层的图元 ID：RTree 范围查询 O(log n + k) + 统一判据。
void SceneRefreshCoordinator::collectDesiredGeometryIds(const Ut::BBox2d& box, bool hideSelected,
    std::unordered_set<uint64_t>& out) const
{
    if (!m_sceneManager)
    {
        return;
    }
    const Eg::VecAprEntityPtr candidates = m_sceneManager->queryByBox(box, /*containedOnly=*/false);
    out.reserve(out.size() + candidates.size());
    for (Eg::AprEntity* e : candidates)
    {
        if (isDesiredOnGeometryLayer(e, hideSelected))
        {
            out.insert(static_cast<uint64_t>(e->id));
        }
    }
}

// 场景变更通知入口
// 通知链路：SceneNotifier::notifySceneChanged() → 此函数 → scheduleSceneUpdate() → updateSceneRender()
// 收集脏/删除图元 ID，升级到 LightUpdate 级别
void SceneRefreshCoordinator::onSceneChanged()
{
    // 批量写入（导入）抑制期间：只记「有待办」就返回。
    // 不读变更流、不 clone 快照、不启动定时器 —— 海量写入时这些每一步都是
    // 秒级开销，而且写入中途触发的重建对象是半成品场景，注定白做。
    // 结束抑制时 endRefreshSuppression 会重新调用本函数完成真正的收集与派发。
    if (m_suppressionDepth > 0)
    {
        m_suppressedSceneChanged = true;
        return;
    }

    // 追踪：每次场景变更都打一下，看看空场景下谁在反复触发
    static std::chrono::steady_clock::time_point s_lastLog;
    auto now = std::chrono::steady_clock::now();
    if (now - s_lastLog >= std::chrono::milliseconds(1000))
    {
        s_lastLog = now;
        APR_DEBUGF("[SceneRefreshCoordinator] onSceneChanged: lastCursor=%llu revision=%llu",
            static_cast<unsigned long long>(m_lastCursor),
            m_sceneManager ? static_cast<unsigned long long>(m_sceneManager->currentRevision()) : 0);
    }

    if (m_sceneManager)
    {
        Eg::SceneChangeSet changes;
        if (m_sceneManager->readChanges(m_lastCursor, changes))
        {
            // 批量写入（导入/算法落库）的单次大变更量：跳过快照与脏集合收集，直接全量。
            // 否则会对海量图元逐个 clone 快照（秒级耗时 + 内存翻倍）、再走无裁剪的
            // 增量 upsert —— 比一次带视口裁剪的全量重建更贵。
            if (changes.changes.size() > kBulkChangeThreshold)
            {
                m_lastCursor = changes.toRevision;
                m_refreshLevel = RefreshLevel::FullRefresh;
                scheduleFullRefresh();
                return;
            }

            // 在这里（UI 线程）就把变更图元 clone 成只读快照：增量刷新可能在
            // 工作线程里离散化，那时再去读活对象就会和用户的编辑并发。
            if (!m_sceneManager->captureSnapshot(changes, m_pendingSnapshot))
            {
                // 快照拿不全就别走增量 —— 否则失败的那些图元会被当成「没变」而漏刷
                m_refreshLevel = RefreshLevel::FullRefresh;
                scheduleFullRefresh();
                return;
            }

            for (const auto& change : changes.changes)
            {
                // 判据是「图元**此刻**还在不在场景里」，而不是 kinds 里的 Removed 位。
                //
                // 撤销删除的路径是「先 Removed（删除）、再 Added（撤销归还）」，
                // 只信 Removed 位会把刚回到场景的图元判成已删除并 removeRenderEntity() ——
                // 症状是图元在场景树里、能被选中、数据完好，但画面上永远不出现。
                // mergeSceneChangeKind 已保证掩码不会自相矛盾，这里再按活对象复核一次：
                // 两道防线互为兜底（掩码可能因变更日志被截断而丢失上下文）。
                const bool stillInScene = m_sceneManager->findEntityById(change.entityId) != nullptr;
                if (!stillInScene)
                {
                    m_pendingDeletedIds.insert(change.entityId);
                }
                else
                {
                    m_pendingDirtyIds.insert(change.entityId);
                }
            }
            m_lastCursor = changes.toRevision;
        }
        else
        {
            // readChanges 失败，触发 FullRefresh
            // 同时更新游标到当前修订号，避免后续每次 notifySceneChanged 都重复触发 FullRefresh
            m_lastCursor = m_sceneManager->currentRevision();
            m_refreshLevel = RefreshLevel::FullRefresh;
            scheduleFullRefresh();
            return;
        }
    }

    // 流水虚线轮廓覆盖层只在"选择集变化"时由 SelectTool 重建。于是当选中图元的几何被改动
    // （对齐/镜像/缩放/移动）时，选择集没变、轮廓也就不会重建，画面里的虚线会停在变换前的
    // 位置。这里补发一次轮廓失效通知（而非 selectionChanged：后者会让视口连带动属性面板
    // 重建与场景树选择重设，拖动时每步都做一遍太重）；消费端 syncSelectionToolState
    // 是从场景全量重读的，重复调用无副作用。

    if (!m_lastSelectedIds.empty())
    {
        // 只发"轮廓要重建"这一个意图：此处并非真的选择集变化，走公开的 selectionChanged
        // 会连带触发属性面板重建与场景树的选择重设 —— 拖动中每次几何变更都做一遍，是卡顿主因。
        emit selectionOutlineInvalidated();
    }

    scheduleSceneUpdate();
}

void SceneRefreshCoordinator::onSelectionChanged()
{
    // 观察者注册收敛 — 发射信号供视口同步工具状态
    emit selectionChanged();

    // 选择变化走增量渲染。选中态不改变主几何：图元本体始终以原色实线提交，
    // 选中反馈只由流水虚线轮廓覆盖层叠加表达（覆盖层由 SelectTool 在 selectionChanged 时重建）。
    // 因此这里无需把选中态翻转的图元加入脏集合——它们的顶点没有变化，重提交只是白做离散化。
    // 仍要维护 m_lastSelectedIds：onSceneChanged 靠它判断"当前有选中"，从而在几何被变换时
    // 补发一次 selectionOutlineInvalidated 让轮廓跟着更新。
    bool selectionSetChanged = false;
    if (m_sceneManager)
    {
        std::unordered_set<uint64_t> currentSelected;
        m_sceneManager->forEachSelected([&currentSelected](Eg::AprEntity* e) {
            currentSelected.insert(static_cast<uint64_t>(e->id));
        });

        // 对称差非空 = 选择集真的变了（有图元被选中或取消选中）
        for (uint64_t id : currentSelected)
        {
            if (!m_lastSelectedIds.count(id))
            {
                selectionSetChanged = true;
                break;
            }
        }
        if (!selectionSetChanged)
        {
            for (uint64_t id : m_lastSelectedIds)
            {
                if (!currentSelected.count(id))
                {
                    selectionSetChanged = true;
                    break;
                }
            }
        }

        // 「隐藏选中本体」有效时，选择集变化在世界层的效果就是：
        //   新选中的 → 本体要从世界层摘掉（m_selectionHideIds）
        //   取消选中的 → 本体要加回世界层（m_selectionRestoreIds）
        // 只记差集，交给 applyLightRefresh 增量处理。这里必须用**上一次实际生效**的
        // 隐藏状态来分情形，否则「有效状态翻转」那两种情形会漏掉整批本体：
        //   hidePrev=true, hideNow=false → 上次被摘掉的选中集（含本次已取消选中的）
        //                                  全都要加回来；
        //   hidePrev=false, hideNow=true → 当前所有选中都要摘掉。
        if (selectionSetChanged)
        {
            const bool hidePrev = m_lastHideSelectedEffective;
            const bool hideNow = hideSelectedEffective();
            if (hideNow && hidePrev)
            {
                for (uint64_t id : currentSelected)
                {
                    if (!m_lastSelectedIds.count(id))
                    {
                        m_selectionHideIds.insert(id);
                    }
                }
                for (uint64_t id : m_lastSelectedIds)
                {
                    if (!currentSelected.count(id))
                    {
                        m_selectionRestoreIds.insert(id);
                    }
                }
            }
            else if (hideNow)
            {
                m_selectionHideIds.insert(currentSelected.begin(), currentSelected.end());
            }
            else if (hidePrev)
            {
                // 上次摘掉过的本体必须回来：上次的选中集 ∪ 本次选中集
                m_selectionRestoreIds.insert(m_lastSelectedIds.begin(), m_lastSelectedIds.end());
                m_selectionRestoreIds.insert(currentSelected.begin(), currentSelected.end());
            }
        }

        m_lastSelectedIds = std::move(currentSelected);
        // 同步缓存：onSelectionChanged 是选中集变更的唯一入口
        m_cachedSelectedIds = m_lastSelectedIds;
        m_selectedIdsCacheValid = true;
    }

    // 这里判的是「这次刷新要做到什么级别」，因此看的是**有效**隐藏状态
    // （开关 && 虚线画得出来），而不是开关本身：
    //
    //   开关关着 / 开关开着但轮廓画不出来（选中集超预算）
    //       → 本体根本没被摘，选择集变化不动世界层 → 廉价的 Selection 级就够；
    //   开关开着且轮廓可画
    //       → 选中本体的增删需要动世界层，但只需要动**差集**那几个图元；
    //   有效状态本身翻转（上次摘了、这次不该摘；或反过来）
    //       → 差集可能是一整批，仍然只处理这批。
    //
    // 历史上第三种情形走的是 FullRefresh（重建整份场景）：29 万图元、高缩放下单次
    // 十几秒，而且顺带把视口外所有图元的 LOD 一并重建（用户感知就是"选一下/移动一下
    // 卡很久，然后连视图范围外的图元精度也全部恢复了"）。
    // 现在改由 m_selectionHideIds / m_selectionRestoreIds 记差集，applyLightRefresh
    // 里增删这几个图元即可 —— 效果与全量重建一致，代价与选中数量成正比。
    if (!m_selectionHideIds.empty() || !m_selectionRestoreIds.empty())
    {
        if (m_refreshLevel < RefreshLevel::LightUpdate)
        {
            m_refreshLevel = RefreshLevel::LightUpdate;
        }
    }
    else if (m_refreshLevel < RefreshLevel::Selection)
    {
        m_refreshLevel = RefreshLevel::Selection;
    }
    scheduleSceneUpdate();
}

void SceneRefreshCoordinator::applyRepaintRefresh()
{
    if (m_renderWidget)
    {
        m_renderWidget->update();
    }
}

void SceneRefreshCoordinator::applyLightRefresh(Eg::SceneManager* sm)
{
    if (!m_renderWidget || !sm)
    {
        return;
    }

    // 获取"选中时隐藏原图"的**有效**设置（开关 + 虚线画得出来），见 hideSelectedEffective()
    const bool hideSelected = hideSelectedEffective();

    // 有效状态翻转不一定由选择集变化触发：改轮廓预算、缩放导致轮廓顶点数越过预算都会翻，
    // 那些触发方补不出差集。这里统一兜底 —— 只要状态翻了，就按当前选中集补出整批差集，
    // 交给本函数下面的增量路径处理，不必再让任何触发方去走 O(场景) 的全量重建
    // （29 万图元、高缩放下单次十几秒，且会顺带把视口外所有图元的 LOD 一并重建）。
    if (hideSelected != m_lastHideSelectedEffective)
    {
        if (hideSelected)
        {
            m_selectionHideIds.insert(m_cachedSelectedIds.begin(), m_cachedSelectedIds.end());
        }
        else
        {
            m_selectionRestoreIds.insert(m_cachedSelectedIds.begin(), m_cachedSelectedIds.end());
        }
    }
    // 记下本次实际生效的隐藏状态：onSelectionChanged 判断「这次选择集变化要补哪些差集」
    // 时要用它识别「有效状态翻转」（见该处的注释）
    m_lastHideSelectedEffective = hideSelected;

    // 缓存的选中 ID 集合：判断某个图元的本体此刻该不该在世界层里，只看它。
    const std::unordered_set<uint64_t>& selectedIds = m_cachedSelectedIds;

    // 纯选择变更优化：脏集合、删除集合、选中差集都为空时，场景几何未变，
    // 无需创建 BatchGuard（GL 上下文切换）、无需 BitmapReconciler/TextReconciler 对账。
    // 选择轮廓/手柄已由 onSelectionChanged → syncSelectionToolState 直接更新到 GPU，
    // 此处只需触发一次 repaint 即可。
    if (m_pendingDirtyIds.empty() && m_pendingDeletedIds.empty() && m_selectionHideIds.empty() &&
        m_selectionRestoreIds.empty())
    {
        m_renderWidget->update();
        return;
    }

    // 删除图元：必须先从渲染世界摘掉本体，否则删除后残影常驻
    // （upsertEntities 对查不到的 id 只跳过、不回收旧段，删除必须显式表达）。
    // 台账同步抹除：不论此前是否入账，它都已不在场景里，之后不该再被当成"已渲染"。
    if (!m_pendingDeletedIds.empty())
    {
        std::vector<uint64_t> deletedToRemove;
        std::vector<uint64_t> deletedIds;
        deletedToRemove.reserve(m_pendingDeletedIds.size());
        deletedIds.reserve(m_pendingDeletedIds.size());
        for (auto id : m_pendingDeletedIds)
        {
            const auto uid = static_cast<uint64_t>(id);
            deletedIds.push_back(uid);
            if (m_renderedEntityIds.count(uid))
            {
                deletedToRemove.push_back(uid);
            }
            m_renderedEntityIds.erase(uid);
        }
        if (!deletedToRemove.empty())
        {
            m_renderWidget->removeRenderEntities(deletedToRemove);
        }
        // 收缩稳定文档序：这是唯一确认「图元真的从文档删掉」的入口。
        // 视口回收（平移移出视野）不能走这里，否则存活图元的位次会被清掉，
        // 平移回来会重新排到最上层。
        m_renderWidget->forgetEntityDocOrder(deletedIds);
    }

    // 增量装配：调用方只给「哪些图元变了」，离散化与内容比对都在
    // RenderSceneBuilder 内完成（与全量路径同一份公式），不再由本类
    // 逐图元算出顶点数组后往几何仓里塞。
    //
    // 图元来源是主线程 clone 好的快照：entityFor 只在主线程调用，
    // builder 内部的 emit* 回调同步完成离散化，不涉及其它线程。
    std::vector<uint64_t> entityIdsToProcess;
    entityIdsToProcess.reserve(m_pendingDirtyIds.size() + m_selectionRestoreIds.size());

    // 本轮脏集合里是否出现过位图 / 文字图元。下面用它决定要不要跑 reconcile*：
    // BitmapReconciler/TextReconciler 现在使用 getEntitiesByType 按类型索引获取，
    // 避免全场景扫描。标志在这个循环里顺手收集，不额外多做一次 findEntityById。
    bool touchedImage = false;
    bool touchedText = false;

    // 本轮要从 GPU 摘掉的图元（不可见 / 隐藏选中本体）。
    // 统一收集后一次 removeRenderEntities：逐条调用每次都要切一次渲染上下文，
    // 隐藏一个大图层时是十万次调用 —— 批量之后只是一次。
    std::vector<uint64_t> invisibleToRemove;
    invisibleToRemove.reserve(m_pendingDirtyIds.size());

    for (auto id : m_pendingDirtyIds)
    {
        // 读快照而不是活对象：快照副本是主线程 clone 好的
        const Eg::RenderEntitySnapshot* snapshot = m_pendingSnapshot.find(id);
        if (snapshot == nullptr || snapshot->entity() == nullptr)
        {
            continue;
        }

        auto uid = static_cast<uint64_t>(id);

        // 图元可见性 = 自身可见 且 所在图层可见。快照 clone 复制了图层指针，
        // 因此这里读到的是图层**当前**的可见性。
        if (!snapshot->effectiveVisible())
        {
            // 图元不可见：从渲染中移除（如果之前有渲染的话）
            if (m_renderedEntityIds.count(uid))
            {
                invisibleToRemove.push_back(uid);
                m_renderedEntityIds.erase(uid);
            }
            continue;
        }

        // 如果启用了"选中时隐藏原图"且实体被选中，则跳过渲染。
        // 仅对能画出虚线轮廓的类型生效：位图/色块/文字隐藏后没有替代视觉，必须继续渲染本体。
        if (hideSelected && selectedIds.count(uid) && canHideSelectedBody(snapshot->entity()))
        {
            // 从渲染中移除（如果之前有渲染的话）
            if (m_renderedEntityIds.count(uid))
            {
                invisibleToRemove.push_back(uid);
                m_renderedEntityIds.erase(uid);
            }
            continue;
        }

        // 位图（AprImage）不走折线/线框顶点路径，统一由 BitmapReconciler 处理
        if (snapshot->type == Eg::EType::IMAGE)
        {
            touchedImage = true;
            continue;
        }

        // 文本（AprText）同理：字形四边形由 TextReconciler 一路处理。
        if (snapshot->type == Eg::EType::TEXT)
        {
            touchedText = true;
            continue;
        }

        entityIdsToProcess.push_back(uid);
    }

    // 摘除不可见图元：一次批量提交（逐条提交在隐藏大图层时是十万次上下文切换）
    if (!invisibleToRemove.empty())
    {
        m_renderWidget->removeRenderEntities(invisibleToRemove);
    }

    // 「隐藏选中本体」取消选中的那批：把本体重新加回世界层。
    // 没有快照可用（选择变更不进变更流），这里在主线程直接读活对象 ——
    // 装配入口与上面完全同一条（都走 sink），结果与全量重建一致。
    // 位图/文字不走这条顶点路径，交给下面的 reconcile*。
    if (!m_selectionRestoreIds.empty())
    {
        for (uint64_t uid : m_selectionRestoreIds)
        {
            const Eg::AprEntity* e = sm->findEntityById(static_cast<Eg::EntityId>(uid));
            if (e == nullptr || !e->visible())
            {
                continue;
            }

            // 此刻仍该被摘的（仍然被选中且隐藏有效且类型能画轮廓）不动它 —— 与 hide 侧同一个判据，
            // 两边对称，连续两次选择变化时过期的差集条目不会把本体错误地放回去。
            if (hideSelected && selectedIds.count(uid) && canHideSelectedBody(e))
            {
                continue;
            }

            // 已经在世界层里（例如同时也在脏集合里被重提交过）就不重复加
            if (m_renderedEntityIds.count(uid))
            {
                continue;
            }

            const Eg::AprLayer* layer = e->layer();
            if (layer != nullptr && !layer->isVisible())
            {
                continue;
            }

            if (e->eType == Eg::EType::IMAGE)
            {
                touchedImage = true;
                continue;
            }
            if (e->eType == Eg::EType::TEXT)
            {
                touchedText = true;
                continue;
            }

            entityIdsToProcess.push_back(uid);
        }
        m_selectionRestoreIds.clear();
    }

    // 一次装配全部脏图元：上下文只切一次，重绘只请求一次
    // （对比旧实现逐图元一对 makeCurrent/update）。
    if (!entityIdsToProcess.empty())
    {
        m_renderWidget->upsertRenderEntities(
            entityIdsToProcess,
            [this, sm](uint64_t uid) -> const Eg::AprEntity* {
                // 先查本轮快照（clone 副本，主线程可读）；不在快照里再查活对象
                // （恢复本体的那批没有快照）。
                const Eg::RenderEntitySnapshot* snapshot = m_pendingSnapshot.find(static_cast<Eg::EntityId>(uid));
                if (snapshot != nullptr && snapshot->entity() != nullptr)
                {
                    return snapshot->entity();
                }
                return sm->findEntityById(static_cast<Eg::EntityId>(uid));
            },
            [this, sm](uint64_t uid) -> uint32_t {
                return layerIndexOfEntity(sm, static_cast<Eg::EntityId>(uid));
            });

        for (uint64_t uid : entityIdsToProcess)
        {
            m_renderedEntityIds.insert(uid);
        }
    }

    // 「隐藏选中本体」新选中的那批：从世界层摘掉本体。
    // 与删除同一条形态 —— 摘本体不需要离散化，只要 GPU 与台账同步。
    // 必须放在脏图元装配**之后**：同一图元既被变换（脏）又被摘除时，摘除应当是终态，
    // 否则本体刚被重新装配上去就留在画面上，虚线轮廓被实线本体盖住（视觉上"选中没反馈"）。
    // 这里再按「此刻该不该摘」复核一次：差集是上一轮选择变化记下的，这一轮之前
    // 选择集或有效隐藏状态还可能再翻（例如连续两次选择变化），过期条目在这里被过滤，
    // 保证终态只由**当前**的 hideSelected + selectedIds 决定。
    if (!m_selectionHideIds.empty())
    {
        std::vector<uint64_t> hiddenToRemove;
        hiddenToRemove.reserve(m_selectionHideIds.size());
        for (uint64_t uid : m_selectionHideIds)
        {
            if (!hideSelected || !selectedIds.count(uid))
            {
                continue;
            }
            // 位图/色块/文字等没有轮廓替代视觉，本体必须留在世界层
            const Eg::AprEntity* hiddenEntity = sm->findEntityById(static_cast<Eg::EntityId>(uid));
            if (!canHideSelectedBody(hiddenEntity))
            {
                continue;
            }
            if (m_renderedEntityIds.count(uid))
            {
                hiddenToRemove.push_back(uid);
                m_renderedEntityIds.erase(uid);
            }
        }
        if (!hiddenToRemove.empty())
        {
            m_renderWidget->removeRenderEntities(hiddenToRemove);
        }
        m_selectionHideIds.clear();
    }

    // 位图层协调：以场景为真源，增量处理新增/修改/删除/图层显隐。
    //
    // 两个短路条件是「或」而不是「与」，缺哪个都会漏画：
    //   - touchedImage：本轮有位图变脏/新增，必须对账；
    //   - 账本非空：图元或图层转为不可见**不会**进脏集合（LayerManager::setLayerVisible
    //     只改标志位），只能靠这里的全量对账发现。账本非空时跳过就会留下残影。
    // 两者都不成立时（账本空 && 本轮没碰位图）对账必然是空转，可以安全跳过。
    if (touchedImage || !m_bitmapReconciler.empty())
    {
        // 位图没有可离散的选择轮廓：hideSelected 固定传 false，选中时本体保持显示，
        // 否则图像会在选中后整片消失（选中态只剩一个选框）。
        m_bitmapReconciler.reconcile(sm, /*fullReconcile=*/false, m_cachedSelectedIds, false, m_pendingDirtyIds);
    }

    // 世界文字层协调：同上。文本自己一路后，增量刷新不再因文本升级为全量。
    if (touchedText || !m_textReconciler.empty())
    {
        // 文字同理没有轮廓替代视觉，选中时保留本体
        m_textReconciler.reconcile(sm, /*fullReconcile=*/false, m_cachedSelectedIds, false, m_pendingDirtyIds);
    }

    // 图元 ID 标注层协调：有脏图元、已删除图元或账本非空时对账。
    // 账本非空兜底原因与位图/文字相同：图层显隐只改标志位不进脏集合，需靠对账摘除残影。
    if (!m_pendingDirtyIds.empty() || !m_pendingDeletedIds.empty() || !m_entityIdLabelReconciler.empty())
    {
        m_entityIdLabelReconciler.reconcile(sm, /*fullReconcile=*/false, m_pendingDirtyIds,
            m_pendingDeletedIds);
    }
}

void SceneRefreshCoordinator::processCurveLodBatch()
{
    // 批量重建 + GL 上下文管理 + 账本写回已整体移交 RenderSubmitScheduler。
    // 批次未消费完时，它通过构造时注入的 pump 回调重启本类的 LOD 定时器；
    // 单次定时器触发完不会自己续跑，续跑责任必须在管理器内部闭环。
    m_submitScheduler.processBatch(m_renderedEntityIds);
}

void SceneRefreshCoordinator::applyFullRefresh(Eg::SceneManager* sm)
{
    if (!m_renderWidget || !sm)
    {
        return;
    }

    // 追踪 FullRefresh 触发原因与游标状态，定位空场景下的循环触发源头
    static std::chrono::steady_clock::time_point s_lastFullRefreshLog;
    auto now = std::chrono::steady_clock::now();
    if (now - s_lastFullRefreshLog >= std::chrono::milliseconds(1000))
    {
        s_lastFullRefreshLog = now;
        APR_DEBUGF("[SceneRefreshCoordinator] applyFullRefresh: lastCursor=%llu revision=%llu pendingDirty=%zu "
                  "pendingDeleted=%zu",
            static_cast<unsigned long long>(m_lastCursor),
            static_cast<unsigned long long>(sm->currentRevision()),
            m_pendingDirtyIds.size(),
            m_pendingDeletedIds.size());
    }

    // 全量重建：几何与台账都由 RenderSceneBuilder 的装配轮次自行对齐
    // （本轮没出现的图元会被回收），这里不需要再做任何缓存失效
    //
    // 提交失败（拿不到 GL 上下文 / 场景几何仓无效）时 GPU 上什么都没变：
    // 绝不能往下更新游标、账本和已构建盒，否则之后的增量刷新与视口扩展都以为图元
    // 已经在 GPU 上，画面会一直缺块直到下一次全量刷新。保持全量级别，交给定时器重试。
    const bool submitted =
        m_fullSubmitCallback ? m_fullSubmitCallback(sm) : m_renderWidget->submitSceneFromDataSource(sm);
    if (!submitted)
    {
        static std::chrono::steady_clock::time_point s_lastSubmitFailLog;
        const auto failNow = std::chrono::steady_clock::now();
        if (failNow - s_lastSubmitFailLog >= std::chrono::milliseconds(1000))
        {
            s_lastSubmitFailLog = failNow;
            APR_WARN("[SceneRefreshCoordinator] applyFullRefresh: submitSceneFromDataSource failed, will retry");
        }
        m_refreshLevel = RefreshLevel::FullRefresh;
        if (m_sceneUpdateTimer && !m_sceneUpdateTimer->isActive())
        {
            m_sceneUpdateTimer->start();
        }
        return;
    }

    // 游标必须对齐到当前修订号：全量重建走到这里通常是因为 readChanges 判定 cursor stale
    // （变更日志被 prune 截断，旧游标落在 floor 之前）。若不更新游标，之后每次
    // notifySceneChanged 都会再次 stale，70 万图元场景下退化成「每次编辑都全量重建」。
    // 全量结果已反映当前场景状态，直接把游标锚定到最新修订号即可恢复后续增量链路。
    m_lastCursor = sm->currentRevision();

    m_renderedEntityIds.clear();

    // 获取"选中时隐藏原图"的**有效**设置（开关 + 虚线画得出来），见 hideSelectedEffective()
    const bool hideSelected = hideSelectedEffective();
    // 记下本次实际生效的隐藏状态：onSelectionChanged 判断「这次选择集变化要不要全量重建」
    // 时要用它识别「有效状态翻转」（见该处的注释）
    m_lastHideSelectedEffective = hideSelected;

    // 如果启用隐藏选中实体，使用缓存的选中 ID 集合
    const std::unordered_set<uint64_t>& selectedIds = m_cachedSelectedIds;

    // 账本必须与 GPU 实际内容严格一致。视口裁剪生效时，gatherGeometry 只提交了
    // 视口内图元；视口外图元已被 RenderSceneBuilder::endRebuild 回收。
    // 因此账本只记视口内已提交的图元：视口外图元不入账，下次它们出现在脏集合时，
    // 增量路径会走 addRenderEntity 补传，而不是误用 modifyRenderEntity（找不到 GPU 块）。
    const Ut::BBox2d accountBox = expandedVisibleBox();
    const bool hasAccountBox = accountBox.isValid();

    // 目标账本集合 = 当前可见盒内所有应上几何层的图元，判据与 gatherGeometry 严格对齐
    //（统一收敛到 collectDesiredGeometryIds → isDesiredOnGeometryLayer）。
    if (hasAccountBox)
    {
        m_builtVisibleBox = accountBox;
        collectDesiredGeometryIds(accountBox, hideSelected, m_renderedEntityIds);
    }
    else
    {
        // 矩阵退化拿不到视口盒时退化为全量遍历（与 gatherGeometry 无裁剪分支一致）。
        // 逐图元判据与 collectDesiredGeometryIds 同源。
        sm->forEachEntity([this, hideSelected](Eg::AprEntity* e) {
            if (isDesiredOnGeometryLayer(e, hideSelected))
            {
                m_renderedEntityIds.insert(static_cast<uint64_t>(e->id));
            }
        });
        // 矩阵退化时没有裁剪范围，重置账本无效
        m_builtVisibleBox = Ut::BBox2d{};
    }

    // "选中时隐藏原图"：上面的 submitSceneFromDataSource 已把全部图元（含选中）上传到 GPU，
    // 这里把选中图元的本体从 GPU 移除，使画面只剩流水虚线轮廓。账本已在上面循环中排除它们，
    // GPU 与账本因此保持一致。
    if (hideSelected)
    {
        // 只摘能画出虚线轮廓的选中本体；位图/色块/文字没有替代视觉，必须留在 GPU 上
        std::vector<uint64_t> toRemove;
        toRemove.reserve(selectedIds.size());
        for (uint64_t uid : selectedIds)
        {
            const Eg::AprEntity* selectedEntity = sm->findEntityById(static_cast<Eg::EntityId>(uid));
            if (canHideSelectedBody(selectedEntity))
            {
                toRemove.push_back(uid);
            }
        }
        if (!toRemove.empty())
        {
            m_renderWidget->removeRenderEntities(toRemove);
        }
    }

    // 全量重建已按当前选中集把本体的增删做到位，待处理的选中差集就此过期：
    // 留着会在下一轮增量里多摘/多加一次（比如上一轮的"取消选中要加回来"撞上本次重建的"应摘除"）。
    m_selectionHideIds.clear();
    m_selectionRestoreIds.clear();

    // 全量重建还把整份场景按当前缩放重新离散了一遍，曲线 LOD 的「已收集区域」记录
    // 就此作废：重新锚定缩放基准（否则下一帧拿旧基准比较会白白重收集一次），
    // 并把区域记录置为无效 —— 全场景都已是当前精度，平移不需要再补收集。
    const float pxToWorldNow = m_renderWidget->pixelToWorldScale();
    m_submitScheduler.clearAfterFullRefresh(pxToWorldNow > 0.0f ? 1.0 / static_cast<double>(pxToWorldNow) : 0.0);

    // 位图层全量协调：submitSceneFromDataSource 内部 renderBeginScene 已清空 GPU 位图，
    // 这里以场景为真源整体重建，保证与场景生命周期完全一致。
    // hideSelected 固定传 false：位图没有轮廓替代视觉，选中时仍保持图像显示。
    m_bitmapReconciler.reconcile(sm, /*fullReconcile=*/true, m_cachedSelectedIds, false, {});

    // 世界文字层全量协调：同上
    m_textReconciler.reconcile(sm, /*fullReconcile=*/true, m_cachedSelectedIds, false, {});

    // 图元 ID 标注全量协调：以场景为真源整体重建。
    // 标签查询盒与几何层共用同一个 1.25 倍余量盒：可见集与 GPU 上实际存在的图元同口径。
    if (hasAccountBox)
    {
        m_entityIdLabelReconciler.setVisibleWorldBounds(accountBox);
    }
    else
    {
        m_entityIdLabelReconciler.clearVisibleWorldBounds();
    }
    m_entityIdLabelReconciler.reconcile(sm, /*fullReconcile=*/true, {}, {});
}

// 渲染刷新分发：按 RefreshLevel 级别选择刷新策略
void SceneRefreshCoordinator::updateSceneRender()
{
    if (m_suppressionDepth > 0)
    {
        // 抑制期间不消费级别与待办（flushPendingRefresh 可能被外部在抑制期调到）：
        // 原样保留，结束抑制后由 endRefreshSuppression 统一派发
        return;
    }

    if (!m_renderWidget || (m_refreshLevel == RefreshLevel::None && m_submitScheduler.empty()))
    {
        return;
    }

    const bool renderReady = m_renderReadyPredicate ? m_renderReadyPredicate() : m_renderWidget->isInitialized();
    if (!renderReady)
    {
        // 渲染控件尚未初始化时,脏集合不能被消费(GL 上下文不存在,提交也会空转)。
        // 这里确保定时器持续运行,一旦初始化完成立刻补发。pendingDirtyIds/pendingDeletedIds
        // 保留到下一帧——onSceneChanged 已把 m_lastCursor 推进到变更后的修订号,初始化完成后
        // 正常执行 applyLightRefresh/applyFullRefresh 就能正确消费这批脏 ID,
        // 不会漏刷(初始化完成时 renderWidget 的 resizeEvent/first paint 会再触发一次 updateSceneRender)。
        // curveLodManager 清理同理:FullRefresh 时的 LOD 队列需要等到真正全量重建那一刻才能清,
        // 提前清会让后续帧丢掉"缩放变更后需要重新离散"的那批曲线——初始化未就绪时场景缩放可能
        // 还没锚定,提前清掉队列反而会让曲线永久停留在旧精度。故此处不做 curveLod 清理,
        // 让 FullRefresh 的队列在 isInitialized 后的真正重建那一刻再清。
        if (m_sceneUpdateTimer && !m_sceneUpdateTimer->isActive())
        {
            m_sceneUpdateTimer->start();
        }
        return;
    }

    // P5 收口: RAII 帧计时器，自动管理 beginFrame/endFrame，消除散落的手动调用
    ScopedFrameTimer scopedTimer(m_frameTimer.get());

    auto* sm = m_sceneManager;
    if (!sm)
    {
        return;
    }

    /// 本帧是否真的跑过一条场景级刷新路径（决定要不要清账）
    bool consumed = false;

    // 全量刷新时才清空曲线 LOD 队列：全量重建会以最新缩放重新离散所有图元，
    // 此时 LOD 队列里的旧任务确实已过期。
    // 增量刷新（LightUpdate / Selection / Repaint）只更新脏图元，未变更的曲线图元
    // 仍保持旧 LOD 精度，需要保留队列继续分批重建。否则会出现"部分曲线永久低精度"——
    // 因为 RenderSubmitScheduler 的缩放基准已被更新为新缩放值，后续不会再触发 LOD 重建。
    // 注意：applyFullRefresh 内部已按当前缩放重新锚定基准，这里只需在未走到全量
    // 路径时兜底清空（例如全量被 isInitialized 提前返回的那一帧）。
    if (m_refreshLevel == RefreshLevel::FullRefresh && !m_submitScheduler.empty())
    {
        m_submitScheduler.clearQueue();
    }

    RefreshLevel level = m_refreshLevel;
    m_refreshLevel = RefreshLevel::None;

    if (level == RefreshLevel::Repaint)
    {
        // Repaint 只做视觉重绘；但若同时有待处理的图元变更（pendingDirtyIds/pendingDeletedIds 非空），
        // 说明场景侧刚改完图元、视口侧先来了 repaint 请求——直接 repaint 会让这批增量永久滞留
        // 导致刷新死锁（拖动残影 / 删除不消失）。这里升级为 LightUpdate 把变更消费掉，
        // 继续走下面的 LightUpdate 分支，清账与 LOD 推进由后续统一处理。
        if (!m_pendingDirtyIds.empty() || !m_pendingDeletedIds.empty())
        {
            level = RefreshLevel::LightUpdate;
            // 继续走下方的增量刷新分支
        }
        else
        {
            applyRepaintRefresh();
            ++m_executedRepaintCount;
            // 场景刷新帧顺带推进 LOD 一次，独立定时器负责持续续跑
            if (!m_submitScheduler.empty())
            {
                processCurveLodBatch();
            }
            return;
        }
    }

    // 全量优先，且两条路径互斥。
    //
    // 曾经这里是「先判 needApplyLight 跑增量，再判 level >= FullRefresh 跑全量」两个
    // 独立的 if：当 level == FullRefresh 且有待删图元时两者同时命中，于是先逐个
    // remove/upsert 一遍，紧接着 submitSceneFromDataSource 把成果整体丢弃。
    // 全量重建以场景为真源，被删掉的图元本来就不会出现在重建结果里
    // （reconcile* 的 fullReconcile 分支同样是清空后整体重传），不需要增量兜底。
    if (level >= RefreshLevel::FullRefresh)
    {
        applyFullRefresh(sm);
        ++m_executedFullCount;
        consumed = true;
    }
    // LightUpdate / Selection 增量刷新：
    // 删除图元（m_pendingDeletedIds）必须被处理，否则会从渲染世界中被永久遗漏
    // （典型症状：删除后视图不更新）。Selection 级别的样式变更同样由 applyLightRefresh
    // 覆盖——其内部已对脏图元走一遍 sink 装配。
    // 注意：onSelectionChanged 会先把 m_refreshLevel 提升为 Selection(3)，若紧随其后发生场景删除
    // （onSceneChanged），scheduleSceneUpdate 不会将其降级回 LightUpdate(2)，因此这里必须显式包含
    // Selection 级别，否则待删除图元会在 Selection 分支中被跳过。
    else if ((level == RefreshLevel::LightUpdate) || (level == RefreshLevel::Selection) || !m_pendingDeletedIds.empty())
    {
        applyLightRefresh(sm);
        ++m_executedLightCount;
        consumed = true;
    }

    // 只在真的跑过一次场景级刷新时清账：否则「纯 LOD 批」的那一帧（level == None）
    // 会把还没被消费的脏/删除集合与快照一起丢掉。
    if (consumed)
    {
        m_pendingDirtyIds.clear();
        m_pendingDeletedIds.clear();
        // 本批快照已消费完：清掉条目，避免把整份 clone 副本一直挂在内存里。
        // 修订号保留在游标上（m_lastCursor），下批快照从新修订号继续累积。
        m_pendingSnapshot.reset(m_lastCursor);
    }

    // 曲线 LOD 分批：场景刷新帧顺带推进一次。
    // LOD 的持续推进主要由独立的 m_curveLodTimer（32ms）承担；
    // 这里额外推进一次是为了利用"场景刷新已经切过 GL 上下文"的时机，
    // 减少单独触发时的上下文切换开销。processBatch 内部有剩余时
    // 会通过注入的 pump 回调续跑独立定时器。
    if (!m_submitScheduler.empty())
    {
        processCurveLodBatch();
    }
}
