# Vision Legacy 决策记录：冻结保留

- 日期：2026-12-22
- 决策：**A · 冻结关闭**（不删除、不迁移）

## 事实

- `Vision` 是独立子模块；`Vision/Vision/Src/Legacy/` 41 个文件、约 1.2 万行，明确标注「已弃用/冻结」。
- Legacy 源文件仍参与构建，但类不再导出 `VISION_API`，导出结构中不含 STL 类型（C4251 已恢复门禁）。
- UI 层没有直接调用旧类（`ImageProcessor`/`VideoCapture`）：UI/2D 走现代 C ABI `VisionServiceC.h`；仓库内 grep 命中仅为菜单/操作枚举名称。
- Vision 自身已有 Algo/Calib/Core/Device/Pipeline/Service 新结构，`Legacy/` 属旧接口过渡保留。

## 理由

- 已冻结、不导出、无 UI 直接依赖；删除的主要收益是行数。
- Vision 子模块有独立仓库与维护节奏，删除应在子模块内做引用核查与全量验证，不在本仓库会话中顺带执行。

## 后续

- 若未来要删除：在 Vision 子模块内确认无符号引用（Vision 内部 + 下游），从构建排除并删除，跑 Vision 全量测试。
- 本项在本仓库视为已决策关闭。
