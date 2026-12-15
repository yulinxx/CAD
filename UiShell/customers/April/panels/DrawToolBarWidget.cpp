/**
 * @file DrawToolBarWidget.cpp
 * @brief 绘图工具栏窗口实现
 *
 * 显示绘图工具按钮（选择、画线、圆等）。
 *
 * 高亮设计：Select/Pan 复合按钮的勾选态直接读 selectAction（与菜单、快捷键共享的
 * 同一个 QAction），不另存当前工具名；普通工具互斥仍由 QActionGroup 管理。
 *
 * 复合按钮布局：小的“切换”子按钮与图标重叠（叠在右下角），不并排占位；
 * 点击主体在选择/移动之间切换，点击小切换按钮弹出选择/移动菜单。
 */
#include "DrawToolBarWidget.h"
#include "../../_compat/CadPortsAliases.h"

#include "../../_compat/CadPortsAliases.h"

#include <QAction>
#include <QEvent>
#include <QToolButton>
#include <QVBoxLayout>
#include <QLayout>
#include <QSizePolicy>
#include <QMenu>
#include <QSize>
#include <QPoint>
#include <QVariant>

#include "UI2D/Operation/OperationId.h"
#include "UiCad/Kit/Widgets.h"

namespace
{
    // Select / Pan 按钮图标资源路径（Pan 复用已有 View 面板的平移手势图标）
    const QString kSelectIconPath = QStringLiteral(":/ui/common/Icons/Tools/select.svg");
    const QString kPanIconPath = QStringLiteral(":/ui/common/Icons/View/pan.svg");

    // 识别复合按钮所需的元数据键 / 工具名。
    const char kToolNameProperty[] = "toolName";
    const char kSelectToolName[] = "SelectTool";
}  // namespace

Apr::DrawToolBarWidget::DrawToolBarWidget(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("DrawToolBarWidget"));
    // 工具栏槽位宽度:min 48/max 56 是 24×24 图标按钮 + 两侧 12-16px padding,合理约束保留
    setMinimumWidth(48);
    setMaximumWidth(56);
}

Apr::DrawToolBarWidget::~DrawToolBarWidget() = default;

void Apr::DrawToolBarWidget::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
    {
        // Select/Pan 悬停提示是 tr() 动态设置的，语言切换后必须重算
        updateHighlight();
    }
}

void Apr::DrawToolBarWidget::setToolActions(const QVector<QAction*>& actions)
{
    m_toolActions = actions;
    rebuildButtons();
}

void Apr::DrawToolBarWidget::setPanModeToggleCallback(PanModeCallback callback)
{
    m_panModeToggleCallback = std::move(callback);
}

void Apr::DrawToolBarWidget::setIsPanModeCallback(IsPanModeCallback callback)
{
    m_isPanModeCallback = std::move(callback);
}

void Apr::DrawToolBarWidget::updateHighlight()
{
    // 安全检查：确保对象仍存活且在同一线程
    if (!m_selectButton)
    {
        return;
    }
    if (m_selectAction && m_selectAction->thread() != m_selectButton->thread())
    {
        return;
    }

    // 平移态只影响图标；高亮只反映“活动工具是否为 SelectTool”，
    // 唯一事实源是共享的 selectAction 勾选态。
    const bool isPanMode = m_isPanModeCallback ? m_isPanModeCallback() : false;
    const bool isSelectTool = m_selectAction && m_selectAction->isChecked();

    if (isPanMode)
    {
        IconHelper::setThemedIcon(m_selectButton, kPanIconPath);
        m_selectButton->setToolTip(tr("Pan (Click to Select)"));  // 平移（点击选择）
    }
    else
    {
        IconHelper::setThemedIcon(m_selectButton, kSelectIconPath);
        m_selectButton->setToolTip(tr("Select (Click to Pan)"));  // 选择（点击平移）
    }

    // 其他工具激活时取消高亮，但图标仍保留选择/移动记忆，不回退成选择。
    m_selectButton->setChecked(isSelectTool);

    // 重新摆放重叠的小切换按钮
    updateModeToggleGeometry();
}

void Apr::DrawToolBarWidget::rebuildButtons()
{
    // 清除旧按钮，重建布局。按钮只是 QAction 的展示壳，QAction 归中枢所有，此处不销毁它们。
    // 旧按钮是 deleteLater 异步销毁：先把成员指针摘掉，否则本函数返回后、删除事件派发前，
    // 任何一次 updateHighlight（工具切换、LanguageChange）都会解引用已摘除的按钮。
    QObject::disconnect(m_selectActionToggled);
    m_selectButton = nullptr;
    m_selectAction = nullptr;
    m_modeToggleButton = nullptr;

    if (QLayout* old = layout())
    {
        QLayoutItem* item = nullptr;
        while ((item = old->takeAt(0)) != nullptr)
        {
            if (item->widget())
            {
                item->widget()->deleteLater();
            }
            delete item;
        }
        delete old;
    }

    auto* box = new QVBoxLayout(this);
    box->setSpacing(4);
    // 左侧工具栏顶部对齐：顶部不留空隙，第一个按钮贴齐顶部；多余空间留在底部。
    box->setContentsMargins(0, 0, 0, 0);
    box->setAlignment(Qt::AlignTop);

    for (QAction* action : m_toolActions)
    {
        if (action)
        {
            buildToolButton(action, box);
        }
    }

    box->addStretch();
}

void Apr::DrawToolBarWidget::buildToolButton(QAction* action, QVBoxLayout* box)
{
    auto* button = new QToolButton(this);
    // 关闭 autoRaise：让 QSS :hover / :pressed 样式正常渲染（autoRaise=true 时 Qt 原生绘制会覆盖样式表）
    button->setAutoRaise(false);
    // 不抢占焦点：让 Esc 等快捷键始终由视口（ViewportInputRouter）处理
    button->setFocusPolicy(Qt::NoFocus);
    const int iconSize = UiMetrics::toolbarIconSizeLarge();
    button->setIconSize(QSize(iconSize, iconSize));
    // 无图标时回退为文字按钮，保证功能可见
    button->setToolButtonStyle(action->icon().isNull() ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
    // 派发来源标记：中枢的 detectOperationSource 读取本属性判定 LeftToolbar，
    // 不依赖宿主（QToolBar / QDockWidget）的 objectName，换承载方式也不会误判。
    button->setProperty("operationSource", static_cast<int>(OperationSource::LeftToolbar));

    if (isCompositeSelectAction(action))
    {
        setupCompositeSelectButton(button, action);
    }
    // 普通工具按钮：setDefaultAction 后图标/文案/提示/可勾选/勾选态/启用态全部跟随 QAction，
    // 点击即 trigger 该 QAction —— 与菜单、右键菜单共用同一条派发链。
    // 互斥由中枢的 QActionGroup 保证，无需 setAutoExclusive。
    else if (action->thread() == button->thread())
    {
        button->setDefaultAction(action);
    }

    // 顶部对齐：按钮不在垂直方向拉伸，多余空间留在底部。
    button->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    box->addWidget(button, 0, Qt::AlignTop);
}

bool Apr::DrawToolBarWidget::isCompositeSelectAction(const QAction* action) const
{
    return action
        && action->property(kToolNameProperty).toString() == QLatin1String(kSelectToolName)
        && m_panModeToggleCallback
        && m_isPanModeCallback;
}

void Apr::DrawToolBarWidget::setupCompositeSelectButton(QToolButton* button, QAction* action)
{
    m_selectButton = button;
    m_selectAction = action;

    // 复合按钮自绘图标，不使用 defaultAction 切换（避免点击时自动 trigger 干扰手动切换）。
    button->setDefaultAction(nullptr);
    button->setCheckable(true);

    // 虽然不绑定 defaultAction，高亮仍以 selectAction 为唯一事实源：
    // 动作勾选态被菜单 / 快捷键 / 视口回写改变时，复合按钮自行同步。
    m_selectActionToggled = connect(action, &QAction::toggled, this, [this](bool) {
        updateHighlight();
    });

    buildModeMenu();
    // 小的切换按钮与图标重叠（叠在右下角），不并排占位。
    createModeToggleButton(button);
    button->installEventFilter(this);

    updateHighlight();

    // 点击主体：默认选择；在本按钮上再次点击才在选择/移动之间切换。
    // 从其他工具切回时只恢复当前基态并高亮，不改变平移态、不切换。
    connect(button, &QToolButton::clicked, this, [this]() {
        const bool isSelectTool = m_selectAction && m_selectAction->isChecked();
        if (!isSelectTool)
        {
            if (m_selectAction)
            {
                m_selectAction->trigger();
            }
        }
        else if (m_panModeToggleCallback)
        {
            m_panModeToggleCallback();
        }
        // 回调是同步的；直接刷新，避免用定时器等待状态变化。
        updateHighlight();
    });
}

void Apr::DrawToolBarWidget::buildModeMenu()
{
    // 菜单只建一次；选择项显式驱动平移开关，不依赖“切换工具顺带清平移”。
    if (m_selectModeMenu)
    {
        return;
    }

    m_selectModeMenu = new QMenu(this);
    QAction* selectMode = m_selectModeMenu->addAction(tr("Select"));
    QAction* panMode = m_selectModeMenu->addAction(tr("Pan"));

    connect(selectMode, &QAction::triggered, this, [this]() {
        // 选择态：若当前在平移，退出平移；活动工具切回选择。
        if (m_isPanModeCallback && m_isPanModeCallback() && m_panModeToggleCallback)
        {
            m_panModeToggleCallback();
        }
        if (m_selectAction && !m_selectAction->isChecked())
        {
            m_selectAction->trigger();
        }
        updateHighlight();
    });
    connect(panMode, &QAction::triggered, this, [this]() {
        // 移动态：先确保活动工具回到 SelectTool，再开启平移；
        // 顺序不能反——setActiveTool 会按“选择/移动记忆”重算平移态，后开才会生效。
        if (m_selectAction && !m_selectAction->isChecked())
        {
            m_selectAction->trigger();
        }
        if (!(m_isPanModeCallback && m_isPanModeCallback()) && m_panModeToggleCallback)
        {
            m_panModeToggleCallback();
        }
        updateHighlight();
    });
}

void Apr::DrawToolBarWidget::createModeToggleButton(QToolButton* hostButton)
{
    if (!hostButton)
    {
        return;
    }

    // 小切换按钮：作为主按钮的子控件，叠在图标右下角，不参与布局占位（与图标重叠）。
    auto* toggle = new QToolButton(hostButton);
    toggle->setObjectName(QStringLiteral("selectPanModeToggle"));
    toggle->setFocusPolicy(Qt::NoFocus);
    toggle->setAutoRaise(true);
    toggle->setArrowType(Qt::DownArrow);
    toggle->setCheckable(false);
    toggle->setCursor(Qt::ArrowCursor);
    toggle->setToolTip(tr("Select / Pan"));
    // 不参与主按钮的操作派发，单独弹出选择/移动菜单。
    toggle->setProperty("operationSource", QVariant());

    const int toggleSize = 12;
    toggle->setFixedSize(toggleSize, toggleSize);

    connect(toggle, &QToolButton::clicked, this, [this, toggle]() {
        if (m_selectModeMenu)
        {
            m_selectModeMenu->popup(toggle->mapToGlobal(QPoint(0, toggle->height())));
        }
    });

    m_modeToggleButton = toggle;
    updateModeToggleGeometry();
    toggle->raise();
    toggle->show();
}

void Apr::DrawToolBarWidget::updateModeToggleGeometry()
{
    if (!m_selectButton || !m_modeToggleButton)
    {
        return;
    }

    const int w = m_selectButton->width();
    const int h = m_selectButton->height();
    const int toggleSize = m_modeToggleButton->width();
    // 右下角与图标重叠
    m_modeToggleButton->move(qMax(0, w - toggleSize), qMax(0, h - toggleSize));
    m_modeToggleButton->raise();
}

bool Apr::DrawToolBarWidget::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_selectButton && event->type() == QEvent::Resize)
    {
        updateModeToggleGeometry();
    }
    return QWidget::eventFilter(watched, event);
}
