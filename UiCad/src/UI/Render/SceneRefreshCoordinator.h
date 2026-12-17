/**
 * @file SceneRefreshCoordinator.h
 * @brief 2D 场景刷新协调器 — UI::ISceneRefreshScheduler 的 2D 实现
 *
 * 从 RenderViewport2D 中抽取，封装刷新级别管理、脏 ID 收集、
 * 定时器节流、GPU 数据提交等职责，降低视口类的复杂度。
 *
 * 刷新级别与调度语义定义在公共契约 UI/Render/ISceneRefreshScheduler.h，
 * 与 3D 侧共用同一套词汇（None/Repaint/LightUpdate/Selection/FullRefresh，
 * 严格单调升级不可降级）。本类只负责 2D 的重建与提交细节。
 *
 * 公开 API 语义：
 *   - requestRepaint():      纯视觉刷新，调用方知道渲染数据未变
 *   - requestLightRefresh():  增量刷新，调用方知道图元被修改/增删
 *   - requestFullRefresh():   全量刷新，调用方知道需要重建所有渲染数据
 *
 * P5 刷新语义统一 (2026-08-02)；2026-08-27 抽出 2D/3D 公共调度契约
 */
#pragma once

#include <QObject>
#include <QTimer>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_set>
#include <vector>

#include "Engine/EntityIdGenerator.h"
#include "Engine/Scene/SceneChangeSet.h"
#include "Engine/Scene/RenderSnapshot.h"
#include "Engine2D/Core/SceneNotifier.h"
#include "UI/Render/ISceneRefreshScheduler.h"
#include "Ut/BBox2d.h"
#include "BitmapReconciler.h"
#include "TextReconciler.h"
#include "EntityIdLabelReconciler.h"
#include "RenderSubmitScheduler.h"

class FrameTimer;

class RenderWidget;

namespace Eg
{
    class ISceneContext;
    class SceneManager;
}

class SceneRefreshCoordinator : public QObject,
                                public UI::ISceneRefreshScheduler,
                                private Eg::SceneNotifier::IObserver  // P5: 观察者注册收敛到协调器
{
    Q_OBJECT

public:
    explicit SceneRefreshCoordinator(QObject* parent = nullptr);
    ~SceneRefreshCoordinator() override;

    /// 设置渲染控件（必须）
    void setRenderWidget(RenderWidget* widget);

    /// 设置场景上下文（必须）— 同时负责观察者注册/注销
    void setSceneContext(Eg::ISceneContext* ctx);

    // ==================== ISceneRefreshScheduler 实现 ====================

    /// 轻量重绘 — 纯视觉刷新，不触碰渲染数据（选择变化、光标移动等）
    void requestRepaint() override;

    /// 增量刷新 — 提交脏/删除图元到渲染设备（图元修改、少量增删后）
    void requestLightRefresh() override;

    /// 全量刷新 — 完整 gather + submit（导入、大批量修改、文档加载后）
    void requestFullRefresh() override;

    /**
     * @brief 图层显隐变化
     *
     * 图层显隐不进变更流：它影响的是「整层图元是否上 GPU」，不是某个图元的内容变了。
     * 逐图元记 VisibilityChanged 会让增量路径去 clone 十万个图元、场景树去重建
     * 十万个条目 —— 比全量重建还贵。
     *
     * 隐藏：只把该层当前在 GPU 上的几何摘掉（一次批量提交），位图与文字交给各自的
     *       reconciler 对账（它们的期望集合已排除隐藏图层）。
     * 显示：走全量重建 —— 需要重新上传该层几何，且全量路径带视口裁剪，
     *       不会把视口外的图元也塞进 GPU。
     */
    void applyLayerVisibilityChanged(int layerId, bool visible);

    /**
     * @brief 曲线 LOD 分批重建 — 按缩放与可视区域判断是否需要（重新）收集
     *
     * 收集范围只覆盖当前可视区域（含少量余量）：曲线精度只对看得见的图元有意义，
     * 为了视野内几十个图元去重算 29 万图元既慢又白做。代价是视野移动后新进画面的
     * 图元需要补收集 —— 所以本函数在相机每次变化时都会被调用，由它自己判断是否过期：
     *   - 缩放跨过滞后阈值（放大 1.3 倍 / 缩小 2 倍），或
     *   - 可视区域越出了上次收集覆盖的矩形（平移）
     * 两者都不成立时它只做几次比较就返回。
     *
     * 收集到的 ID 放进 RenderSubmitScheduler 的队列，由 processCurveLodBatch 每帧消费一批，
     * 跨多帧完成，避免一次性重 tessellate 上万个曲线造成单帧卡顿。
     */
    void requestCurveLodRefresh();

    /**
     * @brief 相机变化后的视口范围检查
     *
     * 全量刷新按视口 1.25 倍余量裁剪上传几何。相机移动出该范围后，新进入
     * 视野的非曲线图元（直线/点/填充等）从未上过 GPU —— 仅重绘补不出来，
     * 必须重新全量装配。范围之内则只推进曲线 LOD（精度按缩放缓存）。
     */
    void requestViewportRefresh();

    void markEntityDirty(uint64_t entityId) override;
    void markEntityDeleted(uint64_t entityId) override;
    UI::SceneRefreshLevel pendingLevel() const override;

    /// 两条队列（LOD + 扩展）合计的**剩余未消费**图元数（诊断/回归测试用）：
    /// 与 RenderSubmitScheduler::size() 同一口径 —— 扣除游标已消费的部分，
    /// 随批次消费递减；0 表示本轮队列已排空。
    size_t pendingCurveLodCount() const
    {
        return m_submitScheduler.size();
    }

    /// 已执行的 LOD 批次数（诊断/回归测试用；用于验证单次定时器仍在续跑）。
    size_t curveLodBatchCount() const
    {
        return m_submitScheduler.processedBatchCount();
    }

    /// 已执行的刷新帧计数（只读诊断；按实际进入的刷新分支累计，不改变调度语义）。
    /// 供真实 GUI 回归网验证「一次场景变更只提交一次」与刷新级别判定。
    std::uint64_t executedRepaintCount() const
    {
        return m_executedRepaintCount;
    }
    std::uint64_t executedLightCount() const
    {
        return m_executedLightCount;
    }
    std::uint64_t executedFullCount() const
    {
        return m_executedFullCount;
    }

    /// 诊断/回归：当前选中集里真正会被「隐藏本体」摘出世界层的图元 ID。
    /// 只包含虚线轮廓能表达的类型；位图/色块/文字等没有轮廓替代视觉，不在其中，
    /// 选中后本体仍留在世界层（见 canHideSelectedBody）。
    std::unordered_set<uint64_t> selectedBodyHideIds() const;

    /// 测试缝隙：注入批次提交回调（转发内部 RenderSubmitScheduler），
    /// 让回归测试无 GL 验证队列/批次/账本语义。生产路径不调用。
    void setSubmitBatchCallback(RenderSubmitScheduler::SubmitBatchFn fn)
    {
        m_submitScheduler.setSubmitBatchCallback(std::move(fn));
    }

    /// 测试缝隙：替换「渲染控件是否就绪」判定（默认读 RenderWidget::isInitialized）。
    /// 无 GL 的回归测试注入 true，才能走到全量 / 增量 / 视口扩展的真实分支。生产路径不调用。
    void setRenderReadyPredicate(std::function<bool()> fn)
    {
        m_renderReadyPredicate = std::move(fn);
    }

    /// 测试缝隙：替换全量提交（默认调 RenderWidget::submitSceneFromDataSource）。
    /// 返回 false 模拟「拿不到上下文 / 几何仓无效」，用于验证提交失败后的重试语义。生产路径不调用。
    void setFullSubmitCallback(std::function<bool(Eg::SceneManager*)> fn)
    {
        m_fullSubmitCallback = std::move(fn);
    }

    void flushPendingRefresh() override;
    std::unordered_set<uint64_t> takePendingDirtyIds() override;
    std::unordered_set<uint64_t> takePendingDeletedIds() override;

    /// 停止定时器，防止析构过程中访问已释放资源
    void stop() override;

    // ==================== 批量写入的刷新抑制（导入专用） ====================

    /// 导入等大批量写入期间抑制刷新调度（支持嵌套，配合 RAII 守卫使用）。
    ///
    /// 抑制期间：场景变更只记「有待办」，不读变更流、不收集快照、刷新定时器不启动
    /// —— 否则导入的进度回调泵送事件循环时，定时器会在写入中途触发，对半成品场景
    /// 做全量重建（97 万图元导入耗时的大头就是这种中途重建）。
    ///
    /// 结束抑制（深度归零）后一次性补刷：
    ///   - 小批量写入：重收集出精确脏集合，走增量装配；
    ///   - 海量写入（变更量超过 kBulkChangeThreshold）：自动升级为一次全量重建
    ///     —— 全程唯一的一次重建，且带视口裁剪。
    void beginRefreshSuppression();
    void endRefreshSuppression();

    /// 大批量写入前按实体数预留几何仓容量（转发视口的 RenderSceneBuilder::
    /// prepareForBulkAdd，仅在预估超出当前容量时才真正扩容，避免写入过程中
    /// 顶点仓反复 grow-拷贝）。
    void prepareForBulkAdd(size_t estimatedEntityCount);

    /// 设置拖动中是否强制显示选中图元（拖动时暂时显示原图形，拖动结束后恢复隐藏）
    void setForceShowSelectedDuringDrag(bool forceShow);

    // ==================== 场景变更回调（IObserver 实现） ====================

    /// 广播优先级：渲染刷新最先收到变更通知（见 Eg::ObserverPriority）
    int observerPriority() const override
    {
        return Eg::ObserverPriority::Render;
    }

    /// 场景数据变更通知（图元增删改）
    void onSceneChanged() override;

    /// 选择变更通知 — 发射信号 + 纯视觉重绘
    void onSelectionChanged() override;

    /// 获取帧计时器（用于外部读取性能数据）
    FrameTimer* frameTimer() const
    {
        return m_frameTimer.get();
    }

    /// 启用/禁用帧性能监控
    void setPerfMonitorEnabled(bool enabled);

signals:
    /// 选择变更信号（视口连接后用于同步工具状态）
    void selectionChanged();

    /// 选中态的几何被改动（拖动/对齐/镜像/缩放等）—— 语义只有一句：轮廓要按当前场景重建。
    /// 与 selectionChanged 分开：后者还挂着属性面板重建、菜单刷新、场景树选择同步等 UI 扇出，
    /// 拖动过程中每个几何变更都发一次的话，UI 会跟着把同一份选择重做一遍（见 onSceneChanged）。
    void selectionOutlineInvalidated();

private slots:
    void updateSceneRender();
    /// 独立的曲线 LOD 消费 slot，由 m_curveLodTimer 触发
    void onCurveLodTimer();

private:
    // 级别语义与 3D 共用，见 UI/Render/ISceneRefreshScheduler.h
    using RefreshLevel = UI::SceneRefreshLevel;


    void scheduleSceneUpdate();
    void scheduleFullRefresh();
    void applyRepaintRefresh();
    void applyLightRefresh(Eg::SceneManager* sm);
    void applyFullRefresh(Eg::SceneManager* sm);
    void processCurveLodBatch();

    /// 相机移出已装配范围时的增量补入 + 回收：queryByBox 求新可见集，与已渲染
    /// 账本做差，只补新进视野的（入扩展队列跨帧消费）、只回收移出视野的
    /// （removeRenderEntities 释放 GPU 几何）—— 替代原先整场景全量重建。
    void requestViewportExtension();

    /// 同步“隐藏选中本体”有效状态翻转：把需要摘掉/恢复的选中本体补入差集。
    void syncHideSelectedTransition(bool hideSelected);

    /// 选择集变化时，按 hidePrev/hideNow 计算需要增删的选中本体差集。
    void updateSelectionHideDiffForChange(const std::unordered_set<uint64_t>& currentSelected, bool selectionSetChanged);

    /// 应用本轮待删除图元：从渲染器摘除已渲染项并收缩文档序。
    void applyPendingDeletedEntities();

    /// 收集本轮脏图元中需要重提的 ID，并摘除不可见/被隐藏选中本体。
    void collectDirtyEntitiesForLightRefresh(Eg::SceneManager& sm,
        bool hideSelected,
        const std::unordered_set<uint64_t>& selectedIds,
        std::vector<uint64_t>& entityIdsToProcess,
        bool& touchedImage,
        bool& touchedText);

    /// 将“取消选中后需恢复显示”的本体补回渲染层。
    void restoreSelectionHiddenEntities(Eg::SceneManager& sm,
        bool hideSelected,
        const std::unordered_set<uint64_t>& selectedIds,
        std::vector<uint64_t>& entityIdsToProcess,
        bool& touchedImage,
        bool& touchedText);

    /// 将“新选中且需隐藏本体”的图元从渲染层摘除。
    void removeSelectionHiddenEntities(Eg::SceneManager& sm,
        bool hideSelected,
        const std::unordered_set<uint64_t>& selectedIds);

    /// 位图/文字/ID 标注等辅助层对账。
    void reconcileAuxiliaryLayers(Eg::SceneManager& sm, bool touchedImage, bool touchedText);

    // ==================== 「谁该在几何 GPU 层」的唯一真源 ====================
    //
    // 全量重建的账本收集与视口增量对账曾各写一份「可见性过滤 + 视口外扩」——
    // 改一漏一就会出现「缩放后某类图元消失/残留」的漂移 bug。收敛为下面三个
    // 共享助手：可见性规则只改 isDesiredOnGeometryLayer 一处。

    /// 该图元此刻是否应出现在几何 GPU 层：自身可见 且 几何合法 且 图层可见
    /// 且 bbox 有效，且未被「选中时隐藏本体」过滤。判据与 gatherGeometry 严格对齐。
    bool isDesiredOnGeometryLayer(const Eg::AprEntity* e, bool hideSelected) const;

    /// 当前可视世界盒（不含 1.25 倍余量）；矩阵退化时返回无效盒。
    /// 用于区分「必须同步补入」与「可异步预取」两档范围。
    Ut::BBox2d visibleWorldBox() const;

    /// 当前可视世界盒按 cull 余量（1.25×）外扩；矩阵退化时返回无效盒，
    /// 调用方据此退化为「不裁剪 / 全量」。
    Ut::BBox2d expandedVisibleBox() const;

    /// 收集 box 内所有应上几何层的图元 ID（RTree queryByBox + 统一判据），写入 out。
    void collectDesiredGeometryIds(const Ut::BBox2d& box, bool hideSelected,
        std::unordered_set<uint64_t>& out) const;

    /// 确保曲线 LOD 的消费泵（节流定时器）在跑
    void ensureCurveLodPump();

    /// 队列排空后的收尾：清队列 + 处理「排队期间又要求重新收集」的待办
    void finishCurveLodQueue();

    /// 「隐藏选中本体」是否有效：设置开启且虚线轮廓能绘制
    bool hideSelectedEffective() const;

    /// 「隐藏选中本体」的类型门槛：只有选择轮廓能表达的类型才允许隐藏本体。
    /// 位图/色块/文字等没有轮廓替代视觉，隐藏后会在画面上整片消失。
    static bool canHideSelectedBody(const Eg::AprEntity* entity);

    RenderWidget* m_renderWidget{ nullptr };
    Eg::SceneManager* m_sceneManager{ nullptr };

    // 场景更新节流定时器
    QTimer* m_sceneUpdateTimer{ nullptr };

    // 曲线 LOD 分批消费专用定时器（独立于场景更新，避免场景操作频繁时 LOD 进度被阻塞）
    // 间隔 32ms（约 30fps），低优先级后台任务，不与场景刷新竞争同一个时间槽。
    QTimer* m_curveLodTimer{ nullptr };

    RefreshLevel m_refreshLevel{ RefreshLevel::None };
    /// 已执行刷新帧计数（只读诊断；见 executed*Count()）。
    std::uint64_t m_executedRepaintCount{ 0 };
    std::uint64_t m_executedLightCount{ 0 };
    std::uint64_t m_executedFullCount{ 0 };
    /// 上一次刷新生效的「隐藏选中本体」状态，用于判断是否需要全量重建
    bool m_lastHideSelectedEffective{ false };

    /// 拖动中强制显示选中图元（覆盖 hideSelectedEffective）
    bool m_forceShowSelectedDuringDrag{ false };

    // ==================== 批量写入的刷新抑制状态 ====================
    // 嵌套计数：两个导入的 phase 3-5 可能经进度回调泵送事件循环而嵌套执行，
    // 深度归零才真正恢复调度并补刷。
    int m_suppressionDepth{ 0 };
    // 抑制期间发生过场景变更：结束时需要重新收集（读变更流 + 按需快照）再统一刷新
    bool m_suppressedSceneChanged{ false };

    // 脏标记集合（增量渲染）
    std::unordered_set<Eg::EntityId> m_pendingDirtyIds;
    std::unordered_set<Eg::EntityId> m_pendingDeletedIds;

    // 已提交到渲染系统的图元 ID 集合（区分新增 vs 修改）
    std::unordered_set<uint64_t> m_renderedEntityIds;

    // 变更流游标（用于 readChanges 增量消费）
    Eg::ISceneChangeStream::Cursor m_lastCursor{ 0 };

    // 上次全量刷新实际覆盖的世界范围（视口矩形按 gatherGeometry 同一 1.25 倍余量扩展）。
    // 相机移出这里后，新进入视野的非曲线图元必须重新全量上传（见 requestViewportRefresh）。
    Ut::BBox2d m_builtVisibleBox;

    // 本轮待刷新的图元快照：在 UI 线程（onSceneChanged）按变更集 clone 出来，
    // 增量刷新 —— 含并行离散化那条工作线程路径 —— 只读这份只读副本，
    // 不再去碰场景里的活对象（SceneManager 的契约是只有主线程可以访问）。
    // 按批次累积，刷完由 updateSceneRender 清空。
    Eg::SceneSnapshot m_pendingSnapshot;

    // 上一帧已同步的选中集合：用于在选择变更时计算“发生选中态翻转”的图元，
    // 将其加入待处理脏集合，驱动增量路径正确增删（见 onSelectionChanged）。
    std::unordered_set<uint64_t> m_lastSelectedIds;

    // 「隐藏选中本体」生效时，选择集变化在世界层上等价于：新选中的要从世界层摘掉，
    // 取消选中的要把本体加回来。这里只记这两个差集，由 applyLightRefresh 增量处理 ——
    // 曾经这条路径直接升 FullRefresh（重建整份场景 29 万图元），选中/取消一次要十几秒，
    // 而且顺带把视口外所有图元的 LOD 也一起重建了。
    std::unordered_set<uint64_t> m_selectionHideIds;    ///< 新选中：需从世界层移除本体
    std::unordered_set<uint64_t> m_selectionRestoreIds; ///< 取消选中：需把本体加回世界层

    // 缓存的选中 ID 集合：供 applyLightRefresh/applyFullRefresh/reconcile* 使用
    // 避免每次刷新都遍历选择集构建哈希表
    mutable std::unordered_set<uint64_t> m_cachedSelectedIds;
    mutable bool m_selectedIdsCacheValid{ false };

    // ==================== 拆分出去的职责（辅助类） ====================
    //
    // 位图层 / 世界文字层 / 曲线 LOD 分批原是本类的三段私有实现 + 一份账本成员。
    // 三者各自满足「独立状态 + 独立真源规则」的拆分条件，独立为策略类后：
    //   - 本类只保留刷新级别调度与变更流消费，代码量减半
    //   - 各协调器的账本不再暴露给调度逻辑，状态归属清晰
    BitmapReconciler m_bitmapReconciler{ nullptr };
    TextReconciler m_textReconciler{ nullptr };
    // 图元 ID 标注账本：与位图/文字同构，独立通道逐帧绘制（世界锚点 + 屏幕定尺寸）
    EntityIdLabelReconciler m_entityIdLabelReconciler{ nullptr };
    RenderSubmitScheduler m_submitScheduler{ nullptr };

    // 测试缝隙（见 setRenderReadyPredicate / setFullSubmitCallback）：为空时走 RenderWidget
    std::function<bool()> m_renderReadyPredicate;
    std::function<bool(Eg::SceneManager*)> m_fullSubmitCallback;

    // 帧耗时追踪器（性能监控基础设施）
    std::unique_ptr<FrameTimer> m_frameTimer;
};