#pragma once

#include <QWidget>
#include <QVector>
#include <QString>
#include <QAction>
#include <QPointer>
#include <functional>

#include "UiShell/Export.h"

class QToolButton;
class QMenu;
class QVBoxLayout;

/**
 * @brief 左侧绘图工具面板（纯展示层）
 *
 * 将命令中枢托管的 QAction 展示为一列按钮。Select/Pan 是同一枚复合按钮：
 * - 图标随“平移态”在选择 / 移动之间切换；
 * - 从其他工具点回本按钮时只恢复当前基态并高亮，不切换；
 * - 已处于本按钮时再次点击才在选择 / 移动之间切换。
 *
 * 本类不持有业务状态：复合按钮是否高亮直接读 selectAction 的勾选态
 * （“活动工具是否为 SelectTool”的唯一事实源）；平移态通过
 * setIsPanModeCallback() / setPanModeToggleCallback() 回调读写。
 */
namespace Apr
{
class UI_CUSTOMER_API DrawToolBarWidget : public QWidget
{
    Q_OBJECT

public:
    explicit DrawToolBarWidget(QWidget* parent = nullptr);
    ~DrawToolBarWidget() override;

    /// 用中枢托管的工具 QAction 重建按钮列（按钮只是 QAction 的展示壳）
    void setToolActions(const QVector<QAction*>& actions);

    /// 切换选择 / 移动态（由复合按钮触发，返回后由调用方驱动视口状态）
    using PanModeCallback = std::function<void()>;
    void setPanModeToggleCallback(PanModeCallback callback);

    /// 查询当前是否处于平移态，用于决定复合按钮图标
    using IsPanModeCallback = std::function<bool()>;
    void setIsPanModeCallback(IsPanModeCallback callback);

    /// 根据 selectAction 勾选态 / 平移态刷新复合按钮的图标、提示与高亮
    void updateHighlight();

protected:
    /// 语言切换时重译 Select/Pan 悬停提示（本类不是 ToolBarBase，需自行处理 LanguageChange）
    void changeEvent(QEvent* event) override;

    /// 监听复合按钮尺寸变化，重新摆放与图标重叠的小切换按钮
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void rebuildButtons();
    void buildToolButton(QAction* action, QVBoxLayout* box);
    void setupCompositeSelectButton(QToolButton* button, QAction* action);
    void buildModeMenu();
    bool isCompositeSelectAction(const QAction* action) const;

    /// 在复合按钮上创建与图标重叠的小切换按钮（弹出选择/移动菜单）
    void createModeToggleButton(QToolButton* hostButton);

    /// 把小切换按钮摆到复合按钮右下角，与图标重叠
    void updateModeToggleGeometry();

    QVector<QAction*> m_toolActions;

    PanModeCallback m_panModeToggleCallback;
    IsPanModeCallback m_isPanModeCallback;
    // 按钮由 rebuildButtons 销毁重建，与 m_selectAction 同因：旧按钮 deleteLater 生效前，
    // 本控件仍可能收到 updateHighlight（LanguageChange / 工具切换），裸指针会解引用已删对象。
    QPointer<QToolButton> m_selectButton;
    // 中枢托管，工作台切换（2D→3D）时会先于本控件销毁；用 QPointer 自动置空，
    // 避免本控件在 LanguageChange 等事件里解引用已释放的 QAction。
    QPointer<QAction> m_selectAction;
    // 复合按钮未绑定 defaultAction，靠监听 selectAction 勾选态自同步高亮。
    QMetaObject::Connection m_selectActionToggled;
    // 复合 Select/Pan 按钮的下拉菜单（只建一次，parent=this）
    QPointer<QMenu> m_selectModeMenu;
    // 与图标重叠的小切换按钮（复合按钮子控件，随复合按钮重建）
    QPointer<QToolButton> m_modeToggleButton;
};
}  // namespace Apr
