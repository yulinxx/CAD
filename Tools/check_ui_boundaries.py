#!/usr/bin/env python3
"""UI 边界扫描（M7–M10 门禁 A）。

按「路径 + 正则」扫描生产代码里的越界写法，默认只报告**新增**违规；
既有债务登记在 Tools/ui_boundary_allowlist.txt，按阶段收口后删除条目。

用法：
    python3 Tools/check_ui_boundaries.py             # 只报新增违规
    python3 Tools/check_ui_boundaries.py --strict    # 新增违规 + 失效 allowlist 条目
    python3 Tools/check_ui_boundaries.py --report-all  # 忽略 allowlist，列出全部命中

退出码：0 无新增违规；1 有违规；2 参数/配置错误。
"""
from __future__ import annotations

import argparse
import fnmatch
import re
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable


@dataclass(frozen=True)
class Rule:
    name: str
    pattern: re.Pattern[str]
    description: str
    # 路径作用域（fnmatch，相对于仓库根）：paths 非空时只扫匹配的路径；
    # exclude_paths 命中的路径跳过。默认都空 = 全扫描根。
    paths: tuple[str, ...] = ()
    exclude_paths: tuple[str, ...] = ()


RULES: tuple[Rule, ...] = (
    Rule("legacy_ui", re.compile(r"(LegacyUI|WorkbenchWindow|Workbench2D|Workbench3D|UiWorkbench)"),
         "引用已删除的旧 UI 工作台"),
    Rule("active_window", re.compile(r"QApplication::activeWindow"),
         "用 QApplication::activeWindow 猜父窗口"),
    # 对话框实现本身允许直连 QFileDialog（M7-M10 设计 §4.2 例外，编码进门禁）。
    Rule("direct_dialog", re.compile(r"((::|->|\.)\s*showDialog\s*\(|QFileDialog|QMessageBox)"),
         "绕过 shell 对话框端口直接弹窗/选文件",
         exclude_paths=("UiShell/dialogs/**",)),
    # 应用级事件过滤器只禁止客户装兜底；shell 的 DropEventRouter 是唯一合法持有者。
    Rule("drop_event_filter", re.compile(r"installAppEventFilter"),
         "安装应用级事件过滤器兜底",
         paths=("UiShell/customers/**",)),
    Rule("ui_mutates_scene", re.compile(
        r"((->|\.)\s*(deleteEntities|deleteSelected|removeEntity|addEntityFromPointer|setEntitiesVisible)\s*\()"),
        "UI/适配层直接改场景源（应发意图 + IResultApplier 落库）"),
    Rule("old_widget", re.compile(r'#include\s+"UI/Widgets/'),
         "客户/外壳直接 include 旧 UI 控件"),
)

# 生产代码根目录（相对 repo 根）。只扫描新架构的落点：
#   - UiShell：外壳、共享对话框、客户模块；
#   - Main/Src 的 UI / 组合 / 启动接线：已编进客户库，属于生产 UI。
# 旧 UI 工具库（UI/**）是被适配器包装的遗留实现，不在本门禁范围内；
# 测试夹具、样例客户与只读参考也不参与。
SCAN_ROOTS: tuple[str, ...] = (
    "UiShell",
    "UiCad/src/UI",
    "UiCad/src/Composition",
    "UiCad/src/Startup",
    "UiCad/src/Common",
    "UiCad/ports",
    "UiCad/commands",
    "UiCad/src/Services",
    "Main/Src/Runtime",
    "Main/Src/License",
    "Main/Src/Common",
)
SOURCE_SUFFIXES = {".h", ".hpp", ".hh", ".c", ".cc", ".cpp", ".cxx"}

DEFAULT_EXCLUDES = (
    "*/build/*", "*/build-*/*", "*/.git/*", "*/SampleFrame/*",
    "*/tests/*", "*/test/*", "*/Test/*", "*/fixtures/*",
    "*/third_party/*", "*/3rdparty/*", "*/.workbuddy-ai/*",
)


@dataclass(frozen=True)
class AllowEntry:
    path: str
    rule: str
    owner: str
    stage: str
    reason: str
    line_no: int


@dataclass
class Violation:
    path: str
    line_no: int
    rule: str
    text: str
    allowed: bool = False


def repo_root(default: Path) -> Path:
    return default.resolve()


def is_excluded(rel: str) -> bool:
    return any(fnmatch.fnmatch(rel, pat) for pat in DEFAULT_EXCLUDES)


def iter_sources(root: Path) -> Iterable[Path]:
    for scan_root in SCAN_ROOTS:
        base = root / scan_root
        if not base.is_dir():
            continue
        for path in base.rglob("*"):
            if not path.is_file() or path.suffix.lower() not in SOURCE_SUFFIXES:
                continue
            rel = path.relative_to(root).as_posix()
            if is_excluded(rel):
                continue
            yield path


def strip_comments(text: str) -> str:
    """把 // 与 /* */ 注释替换为空格，保留行号与字符串字面量。

    门禁只关心代码，不把注释里的旧名字/示例代码算成违规。
    """
    out: list[str] = []
    i, n = 0, len(text)
    in_block = in_line = False
    quote = ""
    escaped = False
    while i < n:
        ch = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if in_line:
            if ch == "\n":
                in_line = False
                out.append(ch)
            else:
                out.append(" ")
            i += 1
            continue
        if in_block:
            if ch == "*" and nxt == "/":
                in_block = False
                out.append("  ")
                i += 2
                continue
            out.append("\n" if ch == "\n" else " ")
            i += 1
            continue
        if quote:
            out.append(ch)
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == quote:
                quote = ""
            i += 1
            continue
        if ch == "/" and nxt == "/":
            in_line = True
            out.append("  ")
            i += 2
            continue
        if ch == "/" and nxt == "*":
            in_block = True
            out.append("  ")
            i += 2
            continue
        if ch in ('"', "'"):
            quote = ch
        out.append(ch)
        i += 1
    return "".join(out)


def scan(root: Path) -> list[Violation]:
    found: list[Violation] = []
    for path in iter_sources(root):
        rel = path.relative_to(root).as_posix()
        try:
            raw = path.read_text(encoding="utf-8", errors="replace")
        except OSError as exc:  # pragma: no cover - 权限/编码异常
            print(f"warning: cannot read {rel}: {exc}", file=sys.stderr)
            continue
        code_lines = strip_comments(raw).splitlines()
        raw_lines = raw.splitlines()
        for idx, code in enumerate(code_lines):
            for rule in RULES:
                if rule.paths and not any(fnmatch.fnmatch(rel, pat) for pat in rule.paths):
                    continue
                if any(fnmatch.fnmatch(rel, pat) for pat in rule.exclude_paths):
                    continue
                if rule.pattern.search(code):
                    text = raw_lines[idx].strip() if idx < len(raw_lines) else code.strip()
                    found.append(Violation(rel, idx + 1, rule.name, text[:200]))
    return found


def load_allowlist(path: Path) -> list[AllowEntry]:
    entries: list[AllowEntry] = []
    if not path.is_file():
        return entries
    for idx, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), start=1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = [p.strip() for p in line.split("|")]
        if len(parts) != 5:
            raise ValueError(f"{path}:{idx}: expected path|rule|owner|stage|reason, got {raw!r}")
        entries.append(AllowEntry(*parts, line_no=idx))
    return entries


def mark_allowed(violations: list[Violation], entries: list[AllowEntry]) -> tuple[list[Violation], list[AllowEntry]]:
    used: set[int] = set()
    for v in violations:
        for entry in entries:
            if entry.rule != v.rule:
                continue
            if fnmatch.fnmatch(v.path, entry.path):
                v.allowed = True
                used.add(entry.line_no)
                break
    stale = [e for e in entries if e.line_no not in used]
    return violations, stale


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description="UI boundary scan (M7-M10 gate A)")
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1],
                        help="repository root (default: parent of Tools/)")
    parser.add_argument("--allowlist", type=Path, default=None,
                        help="allowlist path (default: <root>/Tools/ui_boundary_allowlist.txt)")
    parser.add_argument("--strict", action="store_true",
                        help="also fail when an allowlist entry no longer matches anything")
    parser.add_argument("--report-all", action="store_true",
                        help="ignore allowlist and list every match (for debt inventory)")
    args = parser.parse_args(argv)

    root = args.root.resolve()
    if not (root / "UiShell").is_dir():
        print(f"error: {root} does not look like the CAD repo root", file=sys.stderr)
        return 2

    allowlist_path = args.allowlist or (root / "Tools" / "ui_boundary_allowlist.txt")
    try:
        entries = load_allowlist(allowlist_path)
    except (OSError, ValueError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    violations = scan(root)
    violations.sort(key=lambda v: (v.path, v.line_no, v.rule))

    if args.report_all:
        for v in violations:
            print(f"{v.path}:{v.line_no}: [{v.rule}] {v.text}")
        print(f"\n{len(violations)} match(es) across {len({v.path for v in violations})} file(s).")
        return 0

    violations, stale = mark_allowed(violations, entries)
    new_violations = [v for v in violations if not v.allowed]
    allowed_count = len(violations) - len(new_violations)

    for v in new_violations:
        print(f"{v.path}:{v.line_no}: [{v.rule}] {v.text}")

    status = 0
    if new_violations:
        sys.stdout.flush()
        print(f"\nFAIL: {len(new_violations)} new boundary violation(s) "
              f"({allowed_count} known debt suppressed by {allowlist_path.name}).", file=sys.stderr)
        status = 1
    else:
        print(f"OK: no new boundary violations ({allowed_count} known debt suppressed).")

    if args.strict and stale:
        sys.stdout.flush()
        for entry in stale:
            print(f"{allowlist_path}:{entry.line_no}: stale allowlist entry "
                  f"({entry.path} | {entry.rule}) — remove it or update the glob.", file=sys.stderr)
        print(f"\nFAIL: {len(stale)} stale allowlist entr{'y' if len(stale) == 1 else 'ies'}.", file=sys.stderr)
        status = 1

    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
