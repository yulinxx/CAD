#pragma once

// 命令域直接转发 UiShell 的命令契约（UiContract 已是 UiCad 的 PUBLIC 依赖），
// 不在这里重复定义 AA::ICommandCatalog / ICommandInvoker / ICommandState。
#include "UiShell/Contract/Command.h"

// 命令 UI 公共基类与表面位标志（2D/3D 命令枢纽共用）。
#include "UI/Command/CommandActionHubBase.h"
#include "UI/Command/CommandSurfaceFlags.h"
#include "UI/Command/CommandUiSnapshotBase.h"
