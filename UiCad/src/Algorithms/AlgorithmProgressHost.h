#pragma once

// 4g 批 0：命令层的算法进度宿主。
// 进度对话框与界面交互锁归命令层所有；算法服务保持零 UI 职责。
// 从旧 UI::AlgorithmApplicationService 的 runAsync 等价逻辑抽出（P0-1 生命周期规则不变）：
//   - 对话框父对象为调用方窗口，WA_DeleteOnClose，跨异步边界只经 QPointer 访问；
//   - 工作线程只写线程安全的 ProgressTracker，不触碰任何 QWidget；
//   - 落库/结果写回/交互恢复与对话框是否存活无关。

#include <functional>
#include <memory>

#include "UiShell/Contract/IAlgorithmService.h"

class QWidget;

namespace CadUi
{
class AlgorithmProgressHost
{
public:
    // 包住一次 submit：显示进度对话框、持交互锁、处理取消；onFinished 恰好一次。
    // 返回底层任务句柄（可为空：已有其它操作持锁时立即以失败回调并返回空）。
    // blockMainUi=false 时只保留逻辑忙锁（防重入），不禁用主界面控件（短任务用）。
    static std::shared_ptr<AA::IAlgorithmTask> submit(
        AA::IAlgorithmService& service,
        const AA::AlgorithmRequest& request,
        const QString& title,
        QWidget* parent,
        std::function<void(const AA::AlgorithmResult&)> onFinished = {},
        bool blockMainUi = true);
};
} // namespace CadUi
