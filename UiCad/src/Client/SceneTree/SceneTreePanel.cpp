/**
 * @file UiSceneTreePanel.cpp
 * @brief 场景树面板实现
 *
 * 显示文档中的图元层次结构。
 */
#include "UiCad/Kit/SceneTreePanel.h"

#include "UiCad/Kit/SceneTree.h"
#include "UiCad/Kit/Widgets.h"
#include "UiShell/Export.h"

#include <QAbstractItemModel>
#include <QAction>
#include <QApplication>
#include <QEvent>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QMenu>
#include <QModelIndex>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QStandardItemModel>
#include <QStyle>
#include <QStyleOptionButton>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QShortcut>
#include <QTreeView>
#include <QVariant>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

namespace
{
    constexpr int kIdRole = Qt::UserRole;
    constexpr int kNameRole = Qt::UserRole + 1;
    constexpr int kVisRole = Qt::UserRole + 2;
    constexpr int kIsGroupRole = Qt::UserRole + 3;

    /// Vis 列勾选指示器矩形（与列内位置、行高无关的统一布局）。
    QRect visibilityIndicatorRect(const QStyleOptionViewItem& option)
    {
        QStyle* style = option.widget ? option.widget->style() : QApplication::style();
        int width = style->pixelMetric(QStyle::PM_IndicatorWidth, nullptr, option.widget);
        int height = style->pixelMetric(QStyle::PM_IndicatorHeight, nullptr, option.widget);
        if (width <= 0)
        {
            width = 14;
        }
        if (height <= 0)
        {
            height = 14;
        }
        const QRect row = option.rect;
        const int left = row.left() + 6;
        return QRect(left, row.top() + (row.height() - height) / 2, width, height);
    }
}  // namespace

// ---- Vis 列委托 ----

/// Vis 列委托：自绘可见性勾选指示器并处理点击切换。
///
/// 不依赖平台样式的条目勾选原语：Qt 的 macOS 样式（QMacStyle）对
/// PE_IndicatorItemViewItemCheck 不产出任何像素，条目视图自带的勾选框因此整列空白
/// （已用同进程内的普通 QTreeView + QStandardItemModel 复现）。这里统一用
/// PE_IndicatorCheckBox 自绘，各平台呈现一致，并自行命中测试保证点击可切换。
class VisColumnDelegate final : public QStyledItemDelegate
{
public:
    explicit VisColumnDelegate(QObject* parent = nullptr)
        : QStyledItemDelegate(parent)
    {
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (index.column() != 0)
        {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }

        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        // 屏蔽平台样式的条目勾选框，避免在会绘制的平台上与本委托重复画一次。
        opt.features &= ~QStyleOptionViewItem::HasCheckIndicator;

        QStyle* style = opt.widget ? opt.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

        const QVariant checkState = index.data(Qt::CheckStateRole);
        if (!checkState.isValid())
        {
            return;
        }

        const QRect indicatorRect = visibilityIndicatorRect(option);
        // macOS(QMacStyle) 的 PE_IndicatorCheckBox 忽略 rect 与 painter 变换，永远画在
        // painter 原点；逐行直接绘制会让所有勾选框叠在视图左上角。先渲染到独立 Pixmap，
        // 再按行矩形 blit，保证每行都在自己的 cell 内。Pixmap 按设备像素比建，
        // 避免 Retina 下被放大后发虚。
        const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
        QPixmap indicatorPixmap(
            QSize(qRound(indicatorRect.width() * dpr), qRound(indicatorRect.height() * dpr)));
        indicatorPixmap.setDevicePixelRatio(dpr);
        indicatorPixmap.fill(Qt::transparent);

        QStyleOptionButton indicator;
        indicator.rect = QRect(QPoint(0, 0), indicatorRect.size());
        indicator.state = QStyle::State_Enabled;
        if (qvariant_cast<Qt::CheckState>(checkState) == Qt::Checked)
        {
            indicator.state |= QStyle::State_On;
        }
        else
        {
            indicator.state |= QStyle::State_Off;
        }
        {
            QPainter pixmapPainter(&indicatorPixmap);
            style->drawPrimitive(QStyle::PE_IndicatorCheckBox, &indicator, &pixmapPainter, nullptr);
        }
        painter->drawPixmap(indicatorRect.topLeft(), indicatorPixmap);
    }

    bool editorEvent(
        QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option, const QModelIndex& index) override
    {
        if (index.column() != 0)
        {
            return QStyledItemDelegate::editorEvent(event, model, option, index);
        }
        if (!(model->flags(index) & Qt::ItemIsUserCheckable))
        {
            return false;
        }

        bool toggle = false;
        if (event->type() == QEvent::MouseButtonRelease)
        {
            auto* mouse = static_cast<QMouseEvent*>(event);
            // 命中区略大于指示器，便于点中小尺寸勾选框。
            toggle = visibilityIndicatorRect(option).adjusted(-3, -3, 3, 3)
                .contains(mouse->position().toPoint());
        }
        else if (event->type() == QEvent::KeyPress)
        {
            const int key = static_cast<QKeyEvent*>(event)->key();
            toggle = (key == Qt::Key_Space || key == Qt::Key_Select);
        }
        if (!toggle)
        {
            return false;
        }

        const bool checked = model->data(index, Qt::CheckStateRole).toInt() == Qt::Checked;
        return model->setData(index, checked ? Qt::Unchecked : Qt::Checked, Qt::CheckStateRole);
    }
};

// ---- 2D 模型：懒加载模型（从 UiSceneTreePanel2D.cpp 提取） ----

class SceneTreeTableModel2D : public QAbstractItemModel
{
public:
    SceneTreeTableModel2D(QObject* parent = nullptr)
        : QAbstractItemModel(parent)
    {
    }

    void setTopology(const SceneTreeTopology2D& topology,
        CadUi::SceneTreePanel::MetaProvider2D metaProvider,
        CadUi::SceneTreePanel::ChildrenProvider2D childrenProvider)
    {
        // 行集合完全没变时只更新元数据回调 + 发 dataChanged：
        // 可见性/锁定/改名这类"只有行内容变了"的刷新不必 reset 模型 —— reset 会重建
        // 顶层行索引（万级行是 O(N log N) 的 QMap 插入）并让视图丢掉展开状态与滚动位置。
        // 约束：只在没有已展开的群组时走这条快径（m_groupChildren/m_childParent 都是空的），
        // 否则群组成员可能已变、缓存会被落成陈旧行。
        if (m_groupChildren.isEmpty() && m_childParent.isEmpty() && rowsEqual(topology.topLevel))
        {
            m_metaProvider = std::move(metaProvider);
            m_childrenProvider = std::move(childrenProvider);
            if (!m_topLevel.isEmpty())
            {
                emit dataChanged(index(0, 0), index(m_topLevel.size() - 1, columnCount(QModelIndex()) - 1));
            }
            return;
        }

        beginResetModel();
        m_topLevel = topology.topLevel;
        m_topLevelRowById.clear();
        for (int i = 0; i < m_topLevel.size(); ++i)
        {
            m_topLevelRowById[m_topLevel[i].id] = i;
        }
        m_metaProvider = std::move(metaProvider);
        m_childrenProvider = std::move(childrenProvider);
        m_groupChildren.clear();
        m_childParent.clear();
        m_childRowById.clear();
        m_isGroup.clear();
        for (const auto& row : m_topLevel)
        {
            if (row.isGroup)
            {
                m_isGroup.insert(row.id);
            }
        }
        endResetModel();
    }

    /// 增量追加顶层行（仅用于可安全增量表达的纯新增：无群组拓扑变化、无删除）。
    /// 本模型最终行序由拓扑构建顺序决定（排序在本模型下无实际效果），新行追加在
    /// 末尾与全量重建的展示顺序一致；视图的展开/滚动状态因此得以保留。
    void appendTopLevelRows(const QVector<SceneTreeRow2D>& rows)
    {
        if (rows.isEmpty())
        {
            return;
        }
        // 去重：忽略已在上层、或已是某已展开群组成员的行
        QVector<SceneTreeRow2D> fresh;
        fresh.reserve(rows.size());
        for (const auto& r : rows)
        {
            if (m_topLevelRowById.contains(r.id))
            {
                continue;
            }
            if (m_childParent.contains(r.id))
            {
                continue;
            }
            fresh.push_back(r);
        }
        if (fresh.isEmpty())
        {
            return;
        }

        const int first = m_topLevel.size();
        const int last = first + fresh.size() - 1;
        beginInsertRows(QModelIndex(), first, last);
        for (const auto& r : fresh)
        {
            m_topLevelRowById[r.id] = m_topLevel.size();
            m_topLevel.push_back(r);
            if (r.isGroup)
            {
                m_isGroup.insert(r.id);
            }
        }
        endInsertRows();
    }

    QModelIndex index(int row, int column, const QModelIndex& parent = QModelIndex()) const override
    {
        // 首先检查 row 是否有效
        if (row < 0)
        {
            return {};
        }
        // 检查顶层索引时，row 不能超过 m_topLevel 的大小
        if (!parent.isValid())
        {
            if (row >= m_topLevel.size())
            {
                return {};
            }
            return createIndex(row, column, static_cast<quintptr>(m_topLevel[row].id));
        }
        const qint64 parentId = static_cast<qintptr>(parent.internalId());
        auto it = m_groupChildren.constFind(parentId);
        if (it == m_groupChildren.constEnd() || row >= it->size())
        {
            return {};
        }
        const auto& child = (*it)[row];
        return createIndex(row, column, static_cast<quintptr>(child.id));
    }

    QModelIndex parent(const QModelIndex& index) const override
    {
        if (!index.isValid())
        {
            return {};
        }
        const qint64 id = static_cast<qintptr>(index.internalId());
        auto it = m_childParent.constFind(id);
        if (it == m_childParent.constEnd())
        {
            return {};
        }
        return indexForGroup(it.value());
    }

    int rowCount(const QModelIndex& parent) const override
    {
        if (!parent.isValid())
        {
            return m_topLevel.size();
        }
        const qint64 gid = static_cast<qintptr>(parent.internalId());
        auto it = m_groupChildren.constFind(gid);
        return (it == m_groupChildren.constEnd()) ? 0 : it->size();
    }

    int columnCount(const QModelIndex& /*parent*/) const override
    {
        return 3;
    }

    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override
    {
        if (!index.isValid())
        {
            return {};
        }
        // 检查行索引有效性，防止越界访问
        if (index.row() < 0 || index.row() >= rowCount(index.parent()))
        {
            return {};
        }
        const qint64 id = static_cast<qintptr>(index.internalId());
        const bool isGroup = m_isGroup.contains(id);

        if (role == kIsGroupRole)
        {
            return isGroup;
        }

        auto meta = m_metaProvider ? m_metaProvider(id, isGroup) : SceneTreeRowMeta2D{};

        if (role == Qt::CheckStateRole && index.column() == 0)
        {
            return meta.visible ? Qt::Checked : Qt::Unchecked;
        }
        // 复选框左对齐（文本对齐）
        if (role == Qt::TextAlignmentRole && index.column() == 0)
        {
            return QVariant(Qt::AlignLeft | Qt::AlignVCenter);
        }
        // 双击重命名时，编辑框以当前名称为初值（在原有名字基础上编辑）
        if (role == Qt::EditRole && index.column() == 1)
        {
            return meta.displayName;
        }
        if (role == kIdRole)
        {
            return QString::number(id);
        }
        if (role == kNameRole)
        {
            return meta.displayName;
        }
        if (role == kVisRole)
        {
            return meta.visible;
        }
        if (role == Qt::DisplayRole)
        {
            switch (index.column())
            {
            case 1:
                return meta.displayName;
            case 2:
                return meta.typeName;
            default:
                return {};
            }
        }
        return {};
    }

    bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override
    {
        if (!index.isValid())
        {
            return false;
        }

        // 检查行列索引有效性，防止越界访问
        if (index.row() < 0 || index.row() >= rowCount(index.parent()) || index.column() < 0 ||
            index.column() >= columnCount(index.parent()))
        {
            return false;
        }

        // 检查 internalId 是否有效（防止无效指针访问）
        if (index.internalId() == 0)
        {
            return false;
        }

        const qint64 id = static_cast<qintptr>(index.internalId());

        if (index.column() == 0 && role == Qt::CheckStateRole)
        {
            // 先保存必要的值，因为回调可能导致模型被重置
            const QModelIndex idx = index;
            if (m_visibilityCallback)
            {
                m_visibilityCallback(id, value.toInt() == Qt::Checked);
            }
            // 检查索引是否仍然有效
            if (idx.isValid())
            {
                emit dataChanged(idx, idx, { Qt::CheckStateRole });
            }
            return true;
        }
        if (index.column() == 1 && role == Qt::EditRole)
        {
            // 先保存必要的值，因为回调可能导致模型被重置
            const QModelIndex idx = index;
            if (m_renameCallback)
            {
                m_renameCallback(id, value.toString());
            }
            // 检查索引是否仍然有效
            if (idx.isValid())
            {
                emit dataChanged(idx, idx, { Qt::DisplayRole, Qt::EditRole });
            }
            return true;
        }
        return false;
    }

    void setVisibilityCallback(std::function<void(qint64, bool)> callback)
    {
        m_visibilityCallback = std::move(callback);
    }

    void setRenameCallback(std::function<void(qint64, const QString&)> callback)
    {
        m_renameCallback = std::move(callback);
    }

    Qt::ItemFlags flags(const QModelIndex& index) const override
    {
        if (!index.isValid())
        {
            return Qt::NoItemFlags;
        }
        Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
        if (index.column() == 0)
        {
            f |= Qt::ItemIsUserCheckable;
        }
        if (index.column() == 1)
        {
            f |= Qt::ItemIsEditable;
        }
        return f;
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override
    {
        if (orientation == Qt::Horizontal && role == Qt::DisplayRole)
        {
            switch (section)
            {
            case 0:
                return QObject::tr("Vis");
            case 1:
                return QObject::tr("Name");
            case 2:
                return QObject::tr("Type");
            default:
                return {};
            }
        }
        return {};
    }

    bool canFetchMore(const QModelIndex& parent) const override
    {
        if (!parent.isValid())
        {
            return false;
        }
        const qint64 gid = static_cast<qintptr>(parent.internalId());
        return m_isGroup.contains(gid) && !m_groupChildren.contains(gid);
    }

    void fetchMore(const QModelIndex& parent) override
    {
        if (!parent.isValid())
        {
            return;
        }
        const qint64 gid = static_cast<qintptr>(parent.internalId());
        if (!m_isGroup.contains(gid) || m_groupChildren.contains(gid))
        {
            return;
        }
        auto children = m_childrenProvider ? m_childrenProvider(gid) : QVector<SceneTreeRow2D>{};
        m_groupChildren[gid] = children;
        for (int i = 0; i < children.size(); ++i)
        {
            const SceneTreeRow2D& child = children[i];
            m_childParent[child.id] = gid;
            // 行号与 m_childParent 同处维护：indexForId 靠它 O(1) 定位群组成员
            m_childRowById[child.id] = i;
            if (child.isGroup)
            {
                m_isGroup.insert(child.id);
            }
        }
    }

    QModelIndex indexForId(qint64 id) const
    {
        auto it = m_topLevelRowById.constFind(id);
        if (it != m_topLevelRowById.constEnd())
        {
            return createIndex(it.value(), 0, static_cast<quintptr>(id));
        }

        // 群组成员：直接查 id → 行号。逐个线性扫描所有**已展开群组**的成员来找 id，
        // 选中一个大群组时是 O(选中数 × 全体已加载成员数)。
        auto rowIt = m_childRowById.constFind(id);
        if (rowIt == m_childRowById.constEnd())
        {
            return {};
        }
        return createIndex(rowIt.value(), 0, static_cast<quintptr>(id));
    }

    /// 对 [first, last] 索引发 dataChanged（显隐/锁定等行内容变化用，不重建拓扑）。
    /// 信号是类的 protected 成员，外部无法直接 emit，故由模型自己暴露这个入口。
    /// 入参带 parent，因此群组成员的区间也能正确刷新。
    void notifyRowsChanged(const QModelIndex& first, const QModelIndex& last)
    {
        if (!first.isValid() || !last.isValid())
        {
            return;
        }
        emit dataChanged(first, last);
    }

private:
    /// 顶层行集合是否与当前一致（同 id、同分组标志、同顺序）
    bool rowsEqual(const QVector<SceneTreeRow2D>& rows) const
    {
        if (rows.size() != m_topLevel.size())
        {
            return false;
        }
        for (int i = 0; i < rows.size(); ++i)
        {
            if (rows[i].id != m_topLevel[i].id || rows[i].isGroup != m_topLevel[i].isGroup)
            {
                return false;
            }
        }
        return true;
    }

    QModelIndex indexForGroup(qint64 gid) const
    {
        auto it = m_topLevelRowById.constFind(gid);
        if (it != m_topLevelRowById.constEnd())
        {
            return createIndex(it.value(), 0, static_cast<quintptr>(gid));
        }
        auto pit = m_childParent.constFind(gid);
        if (pit != m_childParent.constEnd())
        {
            const qint64 parentGid = pit.value();
            auto kids = m_groupChildren.constFind(parentGid);
            if (kids != m_groupChildren.constEnd())
            {
                for (int r = 0; r < kids->size(); ++r)
                {
                    if ((*kids)[r].id == gid)
                    {
                        return createIndex(r, 0, static_cast<quintptr>(gid));
                    }
                }
            }
        }
        return {};
    }

    QVector<SceneTreeRow2D> m_topLevel;
    QMap<qint64, int> m_topLevelRowById;
    QMap<qint64, QVector<SceneTreeRow2D>> m_groupChildren;
    QMap<qint64, qint64> m_childParent;
    /// 群组成员 id → 它在其父群组里的行号（与 m_childParent 同处维护）。
    /// 供 indexForId 做 O(1) 定位，取代原先对所有已展开群组的线性扫描。
    QMap<qint64, int> m_childRowById;
    QSet<qint64> m_isGroup;
    CadUi::SceneTreePanel::MetaProvider2D m_metaProvider;
    CadUi::SceneTreePanel::ChildrenProvider2D m_childrenProvider;
    std::function<void(qint64, bool)> m_visibilityCallback;
    std::function<void(qint64, const QString&)> m_renameCallback;

    friend class SceneTreePanel;
};

// ---- 3D 模型：使用 QStandardItemModel ----

class SceneTreeTableModel3D : public QStandardItemModel
{
public:
    SceneTreeTableModel3D()
        : QStandardItemModel(0, 3)
    {
        resetColumns();
    }

    void setData(const SceneTreeModel3D& model)
    {
        // 优化：使用 clear() 一次性清空模型，避免循环 removeRow(0) 触发多次更新事件
        clear();
        m_nodeMap.clear();
        // clear() 把根节点换成了全新的 QStandardItem（columns==0），列结构与表头文字一并丢失：
        // 3D 场景为空时不会再有行来补回列数，模型零列 → QTreeView 表头零节 →
        // setMode3D 里的 setSectionResizeMode() 会命中 QHeaderView 的 Q_ASSERT(visual != -1)。
        resetColumns();

        for (const auto& node : model.nodes)
        {
            addNode(nullptr, node);
        }
    }

    /// 增量追加顶层节点（仅用于可安全增量表达的纯新增：无删除、无重命名）。
    /// 本模型行序由 forEachEntity 顺序决定，新图元 append 到 m_entities 末尾，
    /// 追加在末尾与全量重建的展示顺序一致；视图展开/滚动状态因此得以保留。
    void appendTopLevelNodes(const QList<SceneTreeNode3D>& nodes)
    {
        if (nodes.isEmpty())
        {
            return;
        }
        // 去重：忽略已在树上的节点（撤销-重做竞态下同批变更可能重复）
        QList<SceneTreeNode3D> fresh;
        fresh.reserve(nodes.size());
        for (const auto& n : nodes)
        {
            if (m_nodeMap.contains(n.id))
            {
                continue;
            }
            fresh.push_back(n);
        }
        if (fresh.isEmpty())
        {
            return;
        }
        for (const auto& n : fresh)
        {
            addNode(nullptr, n);
        }
    }

    bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override
    {
        if (!index.isValid())
        {
            return false;
        }

        if (index.row() < 0 || index.row() >= rowCount(index.parent()) || index.column() < 0 ||
            index.column() >= columnCount(index.parent()))
        {
            return false;
        }

        if (index.column() == 0 && role == Qt::CheckStateRole)
        {
            const QString id = index.sibling(index.row(), 1).data(kIdRole).toString();
            // 先更新本地复选框状态，再异步通知回调，避免重建整棵树导致闪烁/重排
            bool ok = QStandardItemModel::setData(index, value, role);
            if (m_visibilityCallback)
            {
                m_visibilityCallback(id, value.toInt() == Qt::Checked);
            }
            return ok;
        }
        if (index.column() == 1 && role == Qt::EditRole)
        {
            const QString id = index.data(kIdRole).toString();
            if (m_renameCallback)
            {
                m_renameCallback(id, value.toString());
            }
            return QStandardItemModel::setData(index, value, role);
        }
        return QStandardItemModel::setData(index, value, role);
    }

    void setVisibilityCallback(std::function<void(const QString&, bool)> callback)
    {
        m_visibilityCallback = std::move(callback);
    }

    void setRenameCallback(std::function<void(const QString&, const QString&)> callback)
    {
        m_renameCallback = std::move(callback);
    }

    /// 按图元 id 定位到列 0 的索引（O(log N)）。供 setSelectedIds 批量选中使用，
    /// 取代原先「对每个 id 线性扫一遍全部行」的 O(选中数 × 行数) 查找。
    QModelIndex indexForId(const QString& id) const
    {
        auto it = m_nodeMap.constFind(id);
        if (it == m_nodeMap.constEnd() || it.value() == nullptr)
        {
            return {};
        }
        return it.value()->index();
    }

    /// 对 [first, last] 索引发 dataChanged（显隐/锁定等行内容变化用，不重建拓扑）。
    /// 入参带 parent，因此群组成员的区间也能正确刷新。
    void notifyRowsChanged(const QModelIndex& first, const QModelIndex& last)
    {
        if (!first.isValid() || !last.isValid())
        {
            return;
        }
        emit dataChanged(first, last);
    }

    /// 批量路径直接改写复选框态（不经 setData，避免回调回环）。
    /// 右键 Show/Hide 只改引擎 + 本方法 + refreshRows，不 reset 模型。
    void setRowVisibleState(const QString& id, bool visible)
    {
        const QModelIndex idx = indexForId(id);
        if (!idx.isValid())
        {
            return;
        }
        QStandardItem* item = itemFromIndex(idx);
        if (!item)
        {
            return;
        }
        item->setCheckState(visible ? Qt::Checked : Qt::Unchecked);
        item->setData(visible, kVisRole);
    }

private:
    /// 设定列结构（列数 + 表头文字）。clear() 后必须重做一次，否则模型会退化成零列
    void resetColumns()
    {
        setColumnCount(3);
        setHorizontalHeaderLabels({ QObject::tr("Vis"), QObject::tr("Name"), QObject::tr("Type") });
    }

    void addNode(QStandardItem* parent, const SceneTreeNode3D& node)
    {
        auto* visibleItem = new QStandardItem();
        visibleItem->setCheckable(true);
        visibleItem->setCheckState(node.visible ? Qt::Checked : Qt::Unchecked);
        visibleItem->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        visibleItem->setData(node.id, kIdRole);
        visibleItem->setData(node.visible, kVisRole);

        auto* nameItem = new QStandardItem(node.displayName);
        nameItem->setData(node.id, kIdRole);
        nameItem->setData(node.displayName, kNameRole);
        // 双击重命名时编辑框以当前名称为初值
        nameItem->setData(node.displayName, Qt::EditRole);

        auto* typeItem = new QStandardItem(node.typeName);

        QList<QStandardItem*> row = { visibleItem, nameItem, typeItem };

        if (parent)
        {
            parent->appendRow(row);
        }
        else
        {
            this->appendRow(row);
        }

        for (const auto& child : node.children)
        {
            addNode(visibleItem, child);
        }

        m_nodeMap[node.id] = visibleItem;
    }

    /// 增量移除顶层节点（按 id）：定位 m_nodeMap、删除行并维护索引。
public:
    void removeTopLevelNodes(const QVector<qint64>& ids)
    {
        for (qint64 id : ids)
        {
            auto it = m_nodeMap.find(QString::number(id));
            if (it == m_nodeMap.end() || !it.value())
            {
                continue;
            }
            QStandardItem* item = it.value();
            if (QStandardItem* parent = item->parent())
            {
                parent->removeRow(item->row());
            }
            else
            {
                removeRow(item->row());
            }
            m_nodeMap.erase(it);
        }
    }

    /// 增量更新顶层节点行内容（按 id 重写各列，不增不删；行序不变）。
    void updateTopLevelNodes(const QList<SceneTreeNode3D>& nodes)
    {
        for (const auto& node : nodes)
        {
            auto it = m_nodeMap.find(node.id);
            if (it == m_nodeMap.end() || !it.value())
            {
                continue;
            }
            QStandardItem* visibleItem = it.value();
            const int row = visibleItem->row();
            if (row < 0)
            {
                continue;
            }
            visibleItem->setCheckState(node.visible ? Qt::Checked : Qt::Unchecked);
            visibleItem->setData(node.visible, kVisRole);
            if (QStandardItem* nameItem = item(row, 1))
            {
                nameItem->setText(node.displayName);
                nameItem->setData(node.displayName, kNameRole);
                // 双击重命名时编辑框以当前名称为初值
                nameItem->setData(node.displayName, Qt::EditRole);
            }
            if (QStandardItem* typeItem = item(row, 2))
            {
                typeItem->setText(node.typeName);
            }
        }
    }

    QMap<QString, QStandardItem*> m_nodeMap;
    std::function<void(const QString&, bool)> m_visibilityCallback;
    std::function<void(const QString&, const QString&)> m_renameCallback;

    friend class SceneTreePanel;
};

// ---- SceneTreePanel 实现 ----

CadUi::SceneTreePanel::SceneTreePanel(QWidget* parent)
    : QWidget(parent)
    , m_model(nullptr)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_view = new QTreeView(this);
    m_view->header()->setStretchLastSection(false);
    m_view->setAlternatingRowColors(true);
    m_view->setSortingEnabled(true);
    m_view->sortByColumn(1, Qt::AscendingOrder);
    m_view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_view->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    m_view->setToolTip(
        tr("Scene hierarchy. Double-click to rename; right-click for Show/Hide, Lock, Delete and selection tools."));  // 场景层级。双击重命名；右键显示/隐藏、锁定、删除和选择工具。
    m_view->header()->setToolTip(tr("Click a column header to sort the tree"));  // 点击列标题对树进行排序
    layout->addWidget(m_view);

    // Vis 列勾选框由本控件自绘（平台样式的条目勾选原语在 macOS 上不绘制）。
    m_view->setItemDelegateForColumn(0, new VisColumnDelegate(m_view));

    // 注意：QItemSelectionModel 的 connect 延迟到 setMode2D/setMode3D 中执行，
    // 因为构造时 QTreeView 尚未 setModel()，selectionModel() 返回 nullptr。
    connect(m_view, &QTreeView::activated, this, [this](const QModelIndex& index) {
        if (index.isValid())
        {
            const QString id = index.sibling(index.row(), 1).data(kIdRole).toString();
            emit itemActivated(id);
        }
    });

    // 右键菜单
    m_view->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_view, &QTreeView::customContextMenuRequested, this, &CadUi::SceneTreePanel::showContextMenu);
    m_contextMenu = new QMenu(this);
    m_contextMenu->setToolTipsVisible(true);
    auto* actShow = m_contextMenu->addAction(tr("Show"));  // 显示
    actShow->setObjectName(QStringLiteral("ctxShow"));
    actShow->setToolTip(tr("Make the selected entities visible"));  // 使选定实体可见
    auto* actHide = m_contextMenu->addAction(tr("Hide"));  // 隐藏
    actHide->setObjectName(QStringLiteral("ctxHide"));
    actHide->setToolTip(tr("Hide the selected entities from the canvas"));  // 从画布隐藏选定的实体
    m_contextMenu->addSeparator();
    auto* actLock = m_contextMenu->addAction(tr("Lock"));  // 锁定
    actLock->setObjectName(QStringLiteral("ctxLock"));
    actLock->setToolTip(tr("Prevent the selected entities from being edited"));  // 阻止选定的实体被编辑
    auto* actUnlock = m_contextMenu->addAction(tr("Unlock"));  // 解锁
    actUnlock->setObjectName(QStringLiteral("ctxUnlock"));
    actUnlock->setToolTip(tr("Allow the selected entities to be edited again"));  // 允许再次编辑选定的实体
    m_contextMenu->addSeparator();
    auto* actDelete = m_contextMenu->addAction(tr("Delete"));  // 删除
    actDelete->setObjectName(QStringLiteral("ctxDelete"));
    actDelete->setToolTip(tr("Remove the selected entities from the document"));  // 从文档中删除选定的实体
    m_contextMenu->addSeparator();
    auto* actSelectAll = m_contextMenu->addAction(tr("Select All"));  // 全选
    actSelectAll->setObjectName(QStringLiteral("ctxSelectAll"));
    actSelectAll->setToolTip(tr("Select every entity in the scene"));  // 选择场景中的每个实体
    auto* actClear = m_contextMenu->addAction(tr("Clear Selection"));
    actClear->setObjectName(QStringLiteral("ctxClear"));
    actClear->setToolTip(tr("Deselect all currently selected entities"));

    connect(actShow, &QAction::triggered, this, [this]() {
        emit batchVisibilityRequested(selectedIdNumbers(), true);
    });
    connect(actHide, &QAction::triggered, this, [this]() {
        emit batchVisibilityRequested(selectedIdNumbers(), false);
    });
    connect(actLock, &QAction::triggered, this, [this]() {
        emit batchLockRequested(selectedIdNumbers(), true);
    });
    connect(actUnlock, &QAction::triggered, this, [this]() {
        emit batchLockRequested(selectedIdNumbers(), false);
    });
    connect(actDelete, &QAction::triggered, this, [this]() {
        emit deleteRequested(selectedIds());
    });
    connect(actSelectAll, &QAction::triggered, this, &CadUi::SceneTreePanel::selectAllRows);
    connect(actClear, &QAction::triggered, this, [this]() {
        if (m_view && m_view->selectionModel())
        {
            m_syncing = true;
            m_view->selectionModel()->clearSelection();
            m_syncing = false;
        }
    });

    // Ctrl+A 快捷键
    auto* shortcut = new QShortcut(QKeySequence(tr("Ctrl+A")), this);  // Ctrl+A
    shortcut->setContext(Qt::WidgetShortcut);
    connect(shortcut, &QShortcut::activated, this, &CadUi::SceneTreePanel::selectAllRows);

    if (auto* lm = LanguageManager::instance())
    {
        connect(lm, &LanguageManager::languageChanged, this, &CadUi::SceneTreePanel::retranslateMenu);
    }

    retranslateMenu();
}

CadUi::SceneTreePanel::~SceneTreePanel()
{
    delete m_model;
}

void CadUi::SceneTreePanel::setMode2D(
    const SceneTreeTopology2D& topology, MetaProvider2D metaProvider, ChildrenProvider2D childrenProvider)
{
    m_mode = Mode::Mode2D;
    m_metaProvider2D = std::move(metaProvider);
    m_childrenProvider2D = std::move(childrenProvider);

    // 换模型会让 QHeaderView 重建列、列宽回落默认值：先记下用户当前的列宽，建完写回
    const bool hasOldColumnWidths = m_view->model() != nullptr;
    const int visColumnWidth = hasOldColumnWidths ? m_view->columnWidth(0) : 70;
    const int typeColumnWidth = hasOldColumnWidths ? m_view->columnWidth(2) : 80;

    // 先清除旧模型（可能是 3D 模式下的 SceneTreeTableModel3D）。
    // 必须延迟销毁：本方法会在树行回调（勾选可见性 / 改名）中被同步调用，此时视图
    // 正在派发该模型的事件，立即 delete 会让回调返回后的 setData 与 Qt 委托代码访问
    // 已释放对象（勾选可见性即崩溃，崩在 emit dataChanged）。
    if (m_model)
    {
        m_model->deleteLater();
        m_model = nullptr;
    }

    auto* model = new SceneTreeTableModel2D(this);
    model->setTopology(topology, m_metaProvider2D, m_childrenProvider2D);
    m_model = model;
    m_view->setModel(m_model);
    connect(
        m_view->selectionModel(), &QItemSelectionModel::selectionChanged, this, &CadUi::SceneTreePanel::onModelSelectionChanged);

    // 复选框列与类型列设为 Interactive 模式，允许用户拖动调整列宽；名称列占满剩余宽度，
    // 面板变宽时名称列跟随放大（右侧不留空白带），变窄时先压缩名称列，避免横向滚动条
    m_view->header()->setStretchLastSection(false);
    m_view->header()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_view->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_view->header()->setSectionResizeMode(2, QHeaderView::Interactive);
    // 设置合理的默认列宽，复选框列宽一些以便完整显示；写回的是用户上一次拖出的宽度
    if (visColumnWidth > 0)
    {
        m_view->setColumnWidth(0, visColumnWidth);
    }
    if (typeColumnWidth > 0)
    {
        m_view->setColumnWidth(2, typeColumnWidth);
    }

    // 使用回调而非信号
    model->setVisibilityCallback([this](qint64 id, bool visible) {
        emit visibilityToggled(QString::number(id), visible);
    });
    static_cast<SceneTreeTableModel2D*>(m_model)->setRenameCallback([this](qint64 id, const QString& newName) {
        emit renameRequested(QString::number(id), newName);
    });
}

void CadUi::SceneTreePanel::appendTopLevelRows(const QVector<SceneTreeRow2D>& rows)
{
    if (m_mode != Mode::Mode2D || rows.isEmpty())
    {
        return;
    }
    if (auto* model2d = dynamic_cast<SceneTreeTableModel2D*>(m_model))
    {
        model2d->appendTopLevelRows(rows);
    }
}

void CadUi::SceneTreePanel::appendTopLevelNodes(const QList<SceneTreeNode3D>& nodes)
{
    if (m_mode != Mode::Mode3D || nodes.isEmpty())
    {
        return;
    }
    if (auto* model3d = dynamic_cast<SceneTreeTableModel3D*>(m_model))
    {
        model3d->appendTopLevelNodes(nodes);
    }
}

void CadUi::SceneTreePanel::removeTopLevelNodes(const QVector<qint64>& ids)
{
    if (m_mode != Mode::Mode3D || ids.isEmpty())
    {
        return;
    }
    if (auto* model3d = dynamic_cast<SceneTreeTableModel3D*>(m_model))
    {
        model3d->removeTopLevelNodes(ids);
    }
}

void CadUi::SceneTreePanel::updateTopLevelNodes(const QList<SceneTreeNode3D>& nodes)
{
    if (m_mode != Mode::Mode3D || nodes.isEmpty())
    {
        return;
    }
    auto* model3d = dynamic_cast<SceneTreeTableModel3D*>(m_model);
    if (!model3d)
    {
        return;
    }
    model3d->updateTopLevelNodes(nodes);
    QVector<qint64> ids;
    ids.reserve(nodes.size());
    for (const auto& node : nodes)
        ids.append(node.id.toLongLong());
    refreshRows(ids);
}

void CadUi::SceneTreePanel::setMode3D(const SceneTreeModel3D& model)
{
    m_mode = Mode::Mode3D;

    // 换模型会让 QHeaderView 重建列、列宽回落默认值：先记下用户当前的列宽，建完写回
    const bool hasOldColumnWidths = m_view->model() != nullptr;
    const int visColumnWidth = hasOldColumnWidths ? m_view->columnWidth(0) : 90;
    const int typeColumnWidth = hasOldColumnWidths ? m_view->columnWidth(2) : 80;

    // 先清除旧模型（可能是 2D 模式下的 SceneTreeTableModel2D）。
    // 必须延迟销毁：勾选可见性 / 改名会经回调同步走到这里，此时视图正在派发该模型的事件，
    // 立即 delete 会让回调返回后的 setData（3D 侧还要再调一次 QStandardItemModel::setData）
    // 与 Qt 委托代码访问已释放对象。
    if (m_model)
    {
        m_model->deleteLater();
        m_model = nullptr;
    }

    auto* model3d = new SceneTreeTableModel3D();
    model3d->setData(model);
    m_model = model3d;
    m_view->setModel(m_model);

    // 检查 selectionModel 是否有效
    if (!m_view->selectionModel())
    {
        return;
    }

    connect(
        m_view->selectionModel(), &QItemSelectionModel::selectionChanged, this, &CadUi::SceneTreePanel::onModelSelectionChanged);

    // 检查 header 是否有效
    QHeaderView* header = m_view->header();
    if (!header)
    {
        return;
    }

    // 复选框列与类型列设为 Interactive 模式，允许用户拖动调整列宽；名称列占满剩余宽度，
    // 面板变宽时名称列跟随放大（右侧不留空白带），变窄时先压缩名称列，避免横向滚动条
    header->setStretchLastSection(false);
    header->setSectionResizeMode(0, QHeaderView::Interactive);
    header->setSectionResizeMode(1, QHeaderView::Stretch);
    header->setSectionResizeMode(2, QHeaderView::Interactive);
    // 与 2D 共用同一面板实例，写回的是用户上一次拖出的宽度
    if (visColumnWidth > 0)
    {
        m_view->setColumnWidth(0, visColumnWidth);
    }
    if (typeColumnWidth > 0)
    {
        m_view->setColumnWidth(2, typeColumnWidth);
    }

    // 首次加载时展开所有节点
    m_view->expandAll();

    // 使用回调而非信号
    model3d->setVisibilityCallback([this](const QString& id, bool visible) {
        emit visibilityToggled(id, visible);
    });
    model3d->setRenameCallback([this](const QString& id, const QString& newName) {
        emit renameRequested(id, newName);
    });
}

void CadUi::SceneTreePanel::collectExpandedIds(const QModelIndex& index, QStringList& outIds) const
{
    if (!index.isValid() || !m_model)
    {
        return;
    }
    const QString id = index.data(kIdRole).toString();
    if (!id.isEmpty() && m_view->isExpanded(index))
    {
        outIds.append(id);
    }
    for (int r = 0; r < m_model->rowCount(index); ++r)
    {
        collectExpandedIds(m_model->index(r, 0, index), outIds);
    }
}

void CadUi::SceneTreePanel::expandId(const QString& id)
{
    if (!m_model || !m_view)
    {
        return;
    }
    findAndExpandId(m_model->index(0, 0), id);
}

bool CadUi::SceneTreePanel::findAndExpandId(const QModelIndex& index, const QString& id)
{
    if (!index.isValid())
    {
        return false;
    }
    if (index.data(kIdRole).toString() == id)
    {
        m_view->setExpanded(index, true);
        return true;
    }
    for (int r = 0; r < m_model->rowCount(index); ++r)
    {
        if (findAndExpandId(m_model->index(r, 0, index), id))
        {
            return true;
        }
    }
    return false;
}

void CadUi::SceneTreePanel::setSelectedIds(const QSet<QString>& ids)
{
    if (!m_view || !m_model || !m_view->selectionModel())
    {
        return;
    }

    // 2D 模式的 id 只需转数值一次：既用于下面「选择集未变」的短路，也用于批量选择。
    QSet<qint64> idSet2D;
    if (m_mode == Mode::Mode2D)
    {
        idSet2D.reserve(ids.size());
        for (const QString& s : ids)
        {
            bool ok = false;
            const qint64 v = s.toLongLong(&ok);
            if (ok)
            {
                idSet2D.insert(v);
            }
        }

        // 要选的就是当前这一批时直接返回：拖动 / 重复通知会以同一份选择高频打到这里，
        // 而下面那次 clearSelection + select 走的是 QItemSelectionModel 的 range 插入合并，
        // 选中项多时是超线性的，重做一遍纯属浪费，展开与滚动同样不必重做。
        // 行的 internalId 就是图元 id，直接比对即可，避免走 data() 触发 metaProvider 的引擎查询。
        const auto selectedRows = m_view->selectionModel()->selectedRows(1);
        if (selectedRows.size() == idSet2D.size())
        {
            bool sameSelection = true;
            for (const QModelIndex& idx : selectedRows)
            {
                if (!idSet2D.contains(static_cast<qint64>(idx.internalId())))
                {
                    sameSelection = false;
                    break;
                }
            }
            if (sameSelection)
            {
                return;
            }
        }
    }

    m_syncing = true;

    // 优化1: 阻止信号以减少触发次数，批量更新选择状态
    m_view->blockSignals(true);
    m_view->selectionModel()->blockSignals(true);
    m_view->selectionModel()->clearSelection();

    if (m_mode == Mode::Mode2D)
    {
        auto* model2d = dynamic_cast<SceneTreeTableModel2D*>(m_model);
        if (model2d)
        {
            // 批量选择：先把选中行号收集起来排序，再把连续行号合并成区间一次性 select。
            // 逐个调用 QItemSelection::select() 是 range 插入合并，选中项多时超线性
            // （全选 31.7 万图元时会 O(N²) 卡死）。
            std::vector<int> rows;
            rows.reserve(idSet2D.size());
            for (qint64 id : idSet2D)
            {
                const QModelIndex idx = model2d->indexForId(id);
                if (idx.isValid())
                {
                    rows.push_back(idx.row());
                }
            }

            if (!rows.empty())
            {
                std::sort(rows.begin(), rows.end());

                QItemSelection selection;
                int runStart = rows.front();
                int runEnd = runStart;
                for (size_t i = 1; i < rows.size(); ++i)
                {
                    const int r = rows[i];
                    if (r == runEnd || r == runEnd + 1)
                    {
                        runEnd = r;  // 去重 + 连续行合并进当前区间
                        continue;
                    }
                    selection.append(QItemSelectionRange(model2d->index(runStart, 0), model2d->index(runEnd, 0)));
                    runStart = runEnd = r;
                }
                selection.append(QItemSelectionRange(model2d->index(runStart, 0), model2d->index(runEnd, 0)));

                // 一次性应用选择
                m_view->selectionModel()->select(selection, QItemSelectionModel::Select | QItemSelectionModel::Rows);
                m_view->scrollTo(model2d->index(rows.front(), 0));
            }
        }
    }
    else  // Mode3D
    {
        auto* model3d = dynamic_cast<SceneTreeTableModel3D*>(m_model);
        if (model3d)
        {
            // 3D 批量选择：与 2D 同思路 —— 先按 id 定位行号（O(log N)），排序后合并连续区间
            // 一次性 select，避免「对每个 id 线性扫全部行」的 O(选中数 × 行数) 查找，
            // 也避免对每个 id 各一次 QItemSelection::select() 的超线性 range 插入合并。
            std::vector<int> rows;
            rows.reserve(ids.size());
            for (const QString& id : ids)
            {
                const QModelIndex idx = model3d->indexForId(id);
                if (idx.isValid())
                {
                    rows.push_back(idx.row());
                }
            }

            if (!rows.empty())
            {
                std::sort(rows.begin(), rows.end());

                QItemSelection selection;
                int runStart = rows.front();
                int runEnd = runStart;
                for (size_t i = 1; i < rows.size(); ++i)
                {
                    const int r = rows[i];
                    if (r == runEnd || r == runEnd + 1)
                    {
                        runEnd = r;  // 去重 + 连续行合并进当前区间
                        continue;
                    }
                    selection.append(QItemSelectionRange(model3d->index(runStart, 0), model3d->index(runEnd, 0)));
                    runStart = runEnd = r;
                }
                selection.append(QItemSelectionRange(model3d->index(runStart, 0), model3d->index(runEnd, 0)));

                m_view->selectionModel()->select(selection, QItemSelectionModel::Select | QItemSelectionModel::Rows);
            }
        }
    }

    // 上面屏蔽了 selectionModel 的信号，QTreeView 收不到选择变化、也就不会安排重绘；
    // 这里显式刷一次视口，让高亮立刻跟手，而不是等下一次无关重绘才出现。
    m_view->viewport()->update();

    // 恢复信号
    m_view->selectionModel()->blockSignals(false);
    m_view->blockSignals(false);
    m_syncing = false;
}

QStringList CadUi::SceneTreePanel::selectedIds() const
{
    QStringList ids;
    if (!m_view || !m_model)
    {
        return ids;
    }

    const auto selectedIndexes = m_view->selectionModel()->selectedRows(1);
    for (const QModelIndex& index : selectedIndexes)
    {
        if (index.isValid())
        {
            QString id = index.data(kIdRole).toString();
            if (id.isEmpty() && m_mode == Mode::Mode2D)
            {
                // 2D mode: get ID from first column
                id = index.sibling(index.row(), 0).data(kIdRole).toString();
            }
            if (!id.isEmpty())
            {
                ids.append(id);
            }
        }
    }
    return ids;
}

QVector<qint64> CadUi::SceneTreePanel::selectedIdNumbers() const
{
    QVector<qint64> ids;
    if (!m_view || !m_model || !m_view->selectionModel())
    {
        return ids;
    }

    const auto selectedIndexes = m_view->selectionModel()->selectedRows(1);
    ids.reserve(selectedIndexes.size());

    if (m_mode == Mode::Mode2D)
    {
        // 2D 模型的行 internalId 就是图元 id（见 createIndex），无需走
        // data()/kIdRole 的字符串往返 —— 全选百万图元时这一步是主要开销。
        for (const QModelIndex& index : selectedIndexes)
        {
            if (index.isValid())
            {
                ids.push_back(static_cast<qint64>(index.internalId()));
            }
        }
    }
    else
    {
        // 3D 模型是 QStandardItemModel，internalId 是内部项指针而非图元 id，
        // 必须从 kIdRole 取（与 selectedIds() 一致）。
        for (const QModelIndex& index : selectedIndexes)
        {
            if (!index.isValid())
            {
                continue;
            }
            bool ok = false;
            const qint64 v = index.data(kIdRole).toString().toLongLong(&ok);
            if (ok)
            {
                ids.push_back(v);
            }
        }
    }
    return ids;
}

void CadUi::SceneTreePanel::refreshRows(const QVector<qint64>& ids)
{
    if (!m_view || !m_model || ids.isEmpty())
    {
        return;
    }

    auto* model2d = dynamic_cast<SceneTreeTableModel2D*>(m_model);
    auto* model3d = dynamic_cast<SceneTreeTableModel3D*>(m_model);
    if (!model2d && !model3d)
    {
        return;
    }

    // 按 parent 分组收集行号：顶层行是绝大多数（单 parent），群组成员各归其父。
    // 分组后组内排序、合并连续区间，逐区间发一次 dataChanged —— 不重建拓扑、
    // 不 reset 模型，N 个 id 的信号被压成少量区间。
    std::vector<QModelIndex> parents;
    std::vector<std::vector<int>> rowsByParent;
    const auto addRef = [&parents, &rowsByParent](const QModelIndex& idx) {
        if (!idx.isValid())
        {
            return;
        }
        const QModelIndex p = idx.parent();
        size_t pi = 0;
        for (; pi < parents.size(); ++pi)
        {
            if (parents[pi] == p)
            {
                break;
            }
        }
        if (pi == parents.size())
        {
            parents.push_back(p);
            rowsByParent.emplace_back();
        }
        rowsByParent[pi].push_back(idx.row());
    };

    if (model2d)
    {
        for (qint64 id : ids)
        {
            addRef(model2d->indexForId(id));
        }
    }
    else
    {
        for (qint64 id : ids)
        {
            addRef(model3d->indexForId(QString::number(id)));
        }
    }

    for (size_t pi = 0; pi < parents.size(); ++pi)
    {
        auto& rows = rowsByParent[pi];
        if (rows.empty())
        {
            continue;
        }
        std::sort(rows.begin(), rows.end());
        const QModelIndex& parent = parents[pi];
        const int lastCol = m_model->columnCount(parent) - 1;
        const auto emitRun = [&](int a, int b) {
            const QModelIndex first = m_model->index(a, 0, parent);
            const QModelIndex last = m_model->index(b, lastCol, parent);
            if (model2d)
            {
                model2d->notifyRowsChanged(first, last);
            }
            else
            {
                model3d->notifyRowsChanged(first, last);
            }
        };
        int runStart = rows.front();
        int runEnd = runStart;
        for (size_t i = 1; i < rows.size(); ++i)
        {
            const int r = rows[i];
            if (r == runEnd || r == runEnd + 1)
            {
                runEnd = r;
                continue;
            }
            emitRun(runStart, runEnd);
            runStart = runEnd = r;
        }
        emitRun(runStart, runEnd);
    }
}

void CadUi::SceneTreePanel::setRowsVisible(const QVector<qint64>& ids, bool visible)
{
    if (m_mode != Mode::Mode3D)
    {
        refreshRows(ids);
        return;
    }
    auto* model3d = dynamic_cast<SceneTreeTableModel3D*>(m_model);
    if (!model3d)
    {
        return;
    }
    for (qint64 id : ids)
    {
        model3d->setRowVisibleState(QString::number(id), visible);
    }
    refreshRows(ids);
}

bool CadUi::SceneTreePanel::setCommandState(bool hasSelection, bool anyLocked)
{
    const bool lockChanged = (m_anyLocked != anyLocked);
    m_hasSelection = hasSelection;
    m_anyLocked = anyLocked;
    return lockChanged;
}

void CadUi::SceneTreePanel::onModelSelectionChanged()
{
    if (m_syncing)
    {
        return;
    }
    emit selectionChanged(selectedIds());
}

void CadUi::SceneTreePanel::retranslateMenu()
{
    if (m_view)
    {
        m_view->setToolTip(tr(
            "Scene hierarchy. Double-click to rename; right-click for Show/Hide, Lock, Delete and selection tools."));  // 场景层级。双击重命名；右键显示/隐藏、锁定、删除和选择工具。
        if (m_view->header())
        {
            m_view->header()->setToolTip(tr("Click a column header to sort the tree"));  // 点击列标题对树进行排序
        }
    }
    if (!m_contextMenu)
    {
        return;
    }
    for (QAction* act : m_contextMenu->actions())
    {
        const QString on = act->objectName();
        if (on == QStringLiteral("ctxShow"))
        {
            act->setText(tr("Show"));  // 显示
            act->setToolTip(tr("Make the selected entities visible"));  // 使选定实体可见
        }
        else if (on == QStringLiteral("ctxHide"))
        {
            act->setText(tr("Hide"));  // 隐藏
            act->setToolTip(tr("Hide the selected entities from the canvas"));  // 从画布隐藏选定的实体
        }
        else if (on == QStringLiteral("ctxLock"))
        {
            act->setText(tr("Lock"));  // 锁定
            act->setToolTip(tr("Prevent the selected entities from being edited"));  // 阻止选定的实体被编辑
        }
        else if (on == QStringLiteral("ctxUnlock"))
        {
            act->setText(tr("Unlock"));  // 解锁
            act->setToolTip(tr("Allow the selected entities to be edited again"));  // 允许再次编辑选定的实体
        }
        else if (on == QStringLiteral("ctxDelete"))
        {
            act->setText(tr("Delete"));  // 删除
            act->setToolTip(tr("Remove the selected entities from the document"));  // 从文档中删除选定的实体
        }
        else if (on == QStringLiteral("ctxSelectAll"))
        {
            act->setText(tr("Select All"));  // 全选
            act->setToolTip(tr("Select every entity in the scene"));  // 选择场景中的每个实体
        }
        else if (on == QStringLiteral("ctxClear"))
        {
            act->setText(tr("Clear Selection"));  // 清除选择
            act->setToolTip(tr("Deselect all currently selected entities"));  // 取消选择当前所有选中的实体
        }
    }
}

void CadUi::SceneTreePanel::setContextMenuHandler(ContextMenuHandler handler)
{
    m_contextMenuHandler = std::move(handler);
}

void CadUi::SceneTreePanel::showContextMenu(const QPoint& pos)
{
    if (!m_view)
    {
        return;
    }

    // 生产路径：控件只报告“用户在此处点了右键”，菜单内容由宿主按 profile 命令构建。
    if (m_contextMenuHandler)
    {
        m_contextMenuHandler(m_view->viewport()->mapToGlobal(pos));
        return;
    }

    if (!m_contextMenu)
    {
        return;
    }

    const bool hasSelection = !selectedIds().isEmpty();

    for (QAction* action : m_contextMenu->actions())
    {
        const QString name = action->objectName();
        if (name == QStringLiteral("ctxSelectAll") || name == QStringLiteral("ctxClear"))
        {
            action->setEnabled(true);
        }
        else if (name == QStringLiteral("ctxLock") || name == QStringLiteral("ctxUnlock"))
        {
            action->setEnabled(hasSelection);
        }
        else
        {
            action->setEnabled(hasSelection && !m_anyLocked);
        }
    }
    m_contextMenu->exec(m_view->viewport()->mapToGlobal(pos));
}

void CadUi::SceneTreePanel::selectAllRows()
{
    if (!m_view || !m_model)
    {
        return;
    }
    const int rows = m_model->rowCount(QModelIndex());
    if (rows <= 0)
    {
        return;
    }
    const QModelIndex first = m_model->index(0, 0, QModelIndex());
    const QModelIndex last = m_model->index(rows - 1, m_model->columnCount(QModelIndex()) - 1, QModelIndex());
    if (!first.isValid() || !last.isValid())
    {
        return;
    }
    m_syncing = true;
    m_view->selectionModel()->select(
        QItemSelection(first, last), QItemSelectionModel::Select | QItemSelectionModel::Rows);
    m_syncing = false;
}