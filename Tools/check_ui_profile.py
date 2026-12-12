#!/usr/bin/env python3
"""ui.json profile 校验（M7–M10 门禁 B）。

与运行时 `ProfileParser` / `ProfileValidator` 对齐的离线校验，供 CI 和现场排障共用：
    python3 Tools/check_ui_profile.py --strict
    python3 Tools/check_ui_profile.py --strict \
        --profile UiShell/customers/April/ui.json \
        --deployed build/bin_Qt6/shell/Release/profile/ui.json

当前运行时只支持 v2（`ProfileSchema.h: kProfileVersion = 2`），本脚本严格跟随该值；
v3 字段在运行时落地后再同步扩展，避免 Python 与 C++ 两套判定漂移。

退出码：0 通过；1 校验失败；2 参数/文件缺失。
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from dataclasses import dataclass
from pathlib import Path


# 与 UiShell/src/Model/Profile/ProfileSchema.h 严格一致；改运行时上限时同步这里。
PROFILE_VERSION = 2
MAX_PROFILE_BYTES = 4 * 1024 * 1024
MAX_REGIONS = 64
MAX_PANE_AREAS_PER_REGION = 64
MAX_PANELS = 512
MAX_TOP_LEVEL_MENUS = 64
MAX_MENU_NODES = 1024
MAX_MENU_DEPTH = 16

REGION_TYPES = {"TitleBar", "MenuBar", "TopBar", "LeftDock", "CenterView", "RightDock", "StatusBar"}
MENU_TYPES = {"command", "submenu", "separator", "builtin"}
BUILTIN_MENU_IDS = {"language", "theme"}
TOP_LEVEL_KEYS = {"version", "profileId", "brand", "titleBar", "window",
                  "regions", "panels", "menus", "contextMenus"}

DEFAULT_PROFILES = (
    "UiShell/customers/April/ui.json",
    "UiShell/customers/AprilX/ui.json",
    "UiShell/tests/fixtures/customers/MantiSoft/ui.json",
    "UiShell/tests/fixtures/customers/GoodLaser/ui.json",
    "UiShell/tests/fixtures/customers/TyvokStudio/ui.json",
)

# SampleFrame 是只读参考，且不进版本库；只在本地存在时通过 --include-samples 纳入校验。
SAMPLE_PROFILES = (
    "SampleFrame/customers/MantiSoft/ui.json",
    "SampleFrame/customers/GoodLaser/ui.json",
    "SampleFrame/customers/TyvokStudio/ui.json",
)


@dataclass(frozen=True)
class Diagnostic:
    path: str
    message: str
    error: bool = True


def strip_jsonc(text: str) -> str:
    """去掉 // 与 /* */ 注释（保留字符串字面量），与 ProfileParser 的 JSONC 语义一致。"""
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


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


class Validator:
    def __init__(self, strict: bool) -> None:
        self.strict = strict
        self.diagnostics: list[Diagnostic] = []

    def add(self, path: str, message: str, error: bool = True) -> None:
        self.diagnostics.append(Diagnostic(path, message, error))

    def warn(self, path: str, message: str) -> None:
        self.add(path, message, error=self.strict)

    def validate(self, root: object) -> None:
        if not isinstance(root, dict):
            self.add("$", "root must be an object")
            return

        for key in root:
            if key not in TOP_LEVEL_KEYS:
                self.warn(f"$.{key}", f"unknown top-level field '{key}' (ignored by runtime)")

        version = root.get("version")
        if not isinstance(version, int) or isinstance(version, bool):
            self.add("$.version", "version must be an integer")
        elif version != PROFILE_VERSION:
            self.add("$.version", f"unsupported version {version} (this build supports {PROFILE_VERSION})")

        profile_id = root.get("profileId")
        if not isinstance(profile_id, str) or not profile_id.strip():
            self.add("$.profileId", "profileId is required")

        brand = root.get("brand")
        if brand is not None and not isinstance(brand, dict):
            self.add("$.brand", "must be an object")

        area_ids = self._validate_regions(root.get("regions"))
        self._validate_panels(root.get("panels"), area_ids)
        node_count = 0
        node_count = self._validate_menu_array(root.get("menus"), "$.menus", 0, node_count, top_level=True)
        self._validate_menu_array(root.get("contextMenus"), "$.contextMenus", 0, node_count, top_level=True)

    def _validate_regions(self, regions: object) -> set[str]:
        area_ids: set[str] = set()
        if regions is None:
            self.add("$.regions", "at least one region is required")
            return area_ids
        if not isinstance(regions, list):
            self.add("$.regions", "must be an array")
            return area_ids
        if len(regions) > MAX_REGIONS:
            self.add("$.regions", f"too many regions ({len(regions)}, limit {MAX_REGIONS})")

        region_ids: set[str] = set()
        has_center = False
        for i, region in enumerate(regions):
            path = f"$.regions[{i}]"
            if not isinstance(region, dict):
                self.add(path, "must be an object")
                continue
            rid = region.get("id")
            if not isinstance(rid, str) or not rid.strip():
                self.add(f"{path}.id", "region id is required")
            elif rid in region_ids:
                self.add(f"{path}.id", f"duplicate region id '{rid}'")
            else:
                region_ids.add(rid)

            rtype = region.get("type")
            if not isinstance(rtype, str) or rtype not in REGION_TYPES:
                self.add(f"{path}.type", f"unknown region type '{rtype}'")
            elif rtype == "CenterView":
                has_center = True

            if "order" in region and not isinstance(region["order"], int):
                self.add(f"{path}.order", "order must be an integer")
            if "visible" in region and not isinstance(region["visible"], bool):
                self.add(f"{path}.visible", "visible must be a boolean")

            areas = region.get("areas", [])
            if not isinstance(areas, list):
                self.add(f"{path}.areas", "must be an array")
                continue
            if len(areas) > MAX_PANE_AREAS_PER_REGION:
                self.add(f"{path}.areas",
                         f"too many areas ({len(areas)}, limit {MAX_PANE_AREAS_PER_REGION})")
            for j, area in enumerate(areas):
                apath = f"{path}.areas[{j}]"
                if not isinstance(area, dict):
                    self.add(apath, "must be an object")
                    continue
                aid = area.get("id")
                if not isinstance(aid, str) or not aid.strip():
                    self.add(f"{apath}.id", "area id is required")
                elif aid in area_ids:
                    self.add(f"{apath}.id", f"duplicate area id '{aid}'")
                else:
                    area_ids.add(aid)

                for key in ("order", "stretch", "preferredWidth", "preferredHeight"):
                    if key in area and not isinstance(area[key], int):
                        self.add(f"{apath}.{key}", f"{key} must be an integer")
                orientation = area.get("orientation")
                if orientation is not None and orientation not in ("horizontal", "vertical"):
                    self.warn(f"{apath}.orientation",
                              f"unknown orientation '{orientation}'; expected 'horizontal' or 'vertical'")

            # 运行时为未声明子区域的区域自动生成 <regionId>.main，校验时必须同样生成，
            # 否则引用自动区域的 panel 会被误判为 unknown area。
            if not areas:
                if isinstance(rid, str) and rid.strip():
                    auto_id = f"{rid}.main"
                    if auto_id in area_ids:
                        self.add(f"{path}.areas", f"auto area '{auto_id}' conflicts with an existing area")
                    else:
                        area_ids.add(auto_id)
                else:
                    self.add(f"{path}.areas", f"region '{rid}' has no areas")

        if not has_center:
            self.warn("$.regions", "no CenterView region declared")
        return area_ids

    def _validate_panels(self, panels: object, area_ids: set[str]) -> None:
        if panels is None:
            return
        if not isinstance(panels, list):
            self.add("$.panels", "must be an array")
            return
        if len(panels) > MAX_PANELS:
            self.add("$.panels", f"too many panels ({len(panels)}, limit {MAX_PANELS})")

        panel_ids: set[str] = set()
        for i, panel in enumerate(panels):
            path = f"$.panels[{i}]"
            if not isinstance(panel, dict):
                self.add(path, "must be an object")
                continue
            pid = panel.get("id")
            if not isinstance(pid, str) or not pid.strip():
                self.add(f"{path}.id", "panel id is required")
            elif pid in panel_ids:
                self.add(f"{path}.id", f"duplicate panel id '{pid}'")
            else:
                panel_ids.add(pid)

            factory = panel.get("factory")
            if not isinstance(factory, str) or not factory.strip():
                self.add(f"{path}.factory", "panel factory is required")

            area = panel.get("area")
            if not isinstance(area, str) or not area.strip():
                self.add(f"{path}.area", "panel area is required")
            elif area not in area_ids:
                self.add(f"{path}.area", f"unknown area '{area}'")

            for key in ("order", "preferredWidth", "preferredHeight"):
                if key in panel and not isinstance(panel[key], int):
                    self.add(f"{path}.{key}", f"{key} must be an integer")
            for key in ("preferredWidth", "preferredHeight"):
                value = panel.get(key, 0)
                if isinstance(value, int) and value < 0:
                    self.add(f"{path}.{key}", "must be >= 0")

            self._validate_workbenches(panel.get("workbenches"), f"{path}.workbenches")
            if "defaultVisible" in panel and not isinstance(panel["defaultVisible"], bool):
                self.add(f"{path}.defaultVisible", "defaultVisible must be a boolean")
            if "props" in panel and not isinstance(panel["props"], dict):
                self.add(f"{path}.props", "props must be an object")
            caps = panel.get("requiredCapabilities")
            if caps is not None:
                if not isinstance(caps, list):
                    self.add(f"{path}.requiredCapabilities", "must be an array")
                else:
                    for k, cap in enumerate(caps):
                        if not isinstance(cap, str) or not cap.strip():
                            self.add(f"{path}.requiredCapabilities[{k}]",
                                     "capability must be a non-empty string")

    def _validate_workbenches(self, value: object, path: str) -> None:
        if value is None:
            return
        if not isinstance(value, list):
            self.add(path, "must be an array")
            return
        for i, wb in enumerate(value):
            if not isinstance(wb, str) or not wb.strip():
                self.add(f"{path}[{i}]", "workbench id must be a non-empty string")

    def _validate_menu_array(self, menus: object, path: str, depth: int, count: int,
                             top_level: bool = False) -> int:
        if menus is None:
            return count
        if not isinstance(menus, list):
            self.add(path, "must be an array")
            return count
        if top_level and len(menus) > MAX_TOP_LEVEL_MENUS:
            self.add(path, f"too many top-level menus ({len(menus)}, limit {MAX_TOP_LEVEL_MENUS})")
        for i, node in enumerate(menus):
            node_path = f"{path}[{i}]"
            count = self._validate_menu_node(node, node_path, depth, count)
            if top_level:
                # 运行时把顶层节点（除 separator）强制为 submenu，并要求 id。
                if isinstance(node, dict) and node.get("type") != "separator":
                    nid = node.get("id")
                    if not isinstance(nid, str) or not nid.strip():
                        self.add(f"{node_path}.id", "menu id is required")
                elif not isinstance(node, dict):
                    self.add(f"{node_path}.id", "top-level menu entry must be an object with an id")
        return count

    def _validate_menu_node(self, node: object, path: str, depth: int, count: int) -> int:
        count += 1
        if count > MAX_MENU_NODES:
            if count == MAX_MENU_NODES + 1:
                self.add(path, f"too many menu nodes (limit {MAX_MENU_NODES})")
            return count

        if isinstance(node, str):
            if not node.strip():
                self.add(path, "command id must be non-empty")
            return count
        if not isinstance(node, dict):
            self.add(path, "must be string or object")
            return count

        ntype = node.get("type")
        if not isinstance(ntype, str) or ntype not in MENU_TYPES:
            self.add(f"{path}.type", "required, must be one of command / submenu / separator / builtin")
            return count

        if ntype == "submenu":
            children = node.get("children", [])
            if isinstance(children, list) and children:
                if depth >= MAX_MENU_DEPTH:
                    self.add(f"{path}.children",
                             f"menu nesting exceeds maximum depth {MAX_MENU_DEPTH}")
                else:
                    count = self._validate_menu_array(children, f"{path}.children", depth + 1, count)
            else:
                count = self._validate_menu_array(children, f"{path}.children", depth + 1, count)
        elif ntype == "command":
            command_id = node.get("commandId")
            if not isinstance(command_id, str) or not command_id.strip():
                self.add(f"{path}.commandId", "command node requires commandId")
            if "checkable" in node and not isinstance(node["checkable"], bool):
                self.add(f"{path}.checkable", "checkable must be a boolean")
        elif ntype == "builtin":
            nid = node.get("id")
            if nid not in BUILTIN_MENU_IDS:
                self.add(f"{path}.id", "builtin menu id must be one of language / theme")

        self._validate_workbenches(node.get("workbenches"), f"{path}.workbenches")
        return count


def validate_file(path: Path, strict: bool) -> list[Diagnostic]:
    try:
        raw = path.read_bytes()
    except OSError as exc:
        return [Diagnostic("$", f"cannot read {path}: {exc}")]
    if len(raw) > MAX_PROFILE_BYTES:
        return [Diagnostic("$", f"profile exceeds maximum size ({len(raw)} bytes, limit {MAX_PROFILE_BYTES})")]
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as exc:
        return [Diagnostic("$", f"profile is not valid UTF-8: {exc}")]
    try:
        root = json.loads(strip_jsonc(text))
    except json.JSONDecodeError as exc:
        return [Diagnostic("$", f"invalid JSON: {exc}")]
    validator = Validator(strict)
    validator.validate(root)
    return validator.diagnostics


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description="ui.json profile validation (M7-M10 gate B)")
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--profile", dest="profiles", action="append", default=[],
                        help="profile to validate (repeatable; default: managed profiles)")
    parser.add_argument("--deployed", type=Path, default=None,
                        help="deployed copy to compare SHA-256 with (single --profile only)")
    parser.add_argument("--strict", action="store_true",
                        help="treat warnings (unknown fields, missing CenterView) as errors")
    parser.add_argument("--include-samples", action="store_true",
                        help="also validate SampleFrame/customers/*/ui.json when present (read-only reference)")
    args = parser.parse_args(argv)

    root = args.root.resolve()
    if not (root / "UiShell").is_dir():
        print(f"error: {root} does not look like the CAD repo root", file=sys.stderr)
        return 2

    if args.profiles:
        profiles = list(args.profiles)
    else:
        profiles = [str(root / p) for p in DEFAULT_PROFILES]
        if args.include_samples:
            profiles += [str(root / p) for p in SAMPLE_PROFILES if (root / p).is_file()]
    if args.deployed is not None and len(profiles) != 1:
        print("error: --deployed requires exactly one --profile", file=sys.stderr)
        return 2

    failures = 0
    for item in profiles:
        path = Path(item)
        if not path.is_absolute():
            path = root / path
        if not path.is_file():
            print(f"error: profile not found: {path}", file=sys.stderr)
            return 2

        diagnostics = validate_file(path, args.strict)
        try:
            rel = path.relative_to(root)
        except ValueError:
            rel = path
        if not diagnostics:
            print(f"OK   {rel}")
            continue

        failures += 1
        print(f"FAIL {rel}")
        for diag in diagnostics:
            print(f"     {diag.path}: {diag.message}")

    if args.deployed is not None:
        source = Path(profiles[0])
        if not source.is_absolute():
            source = root / source
        deployed = args.deployed if args.deployed.is_absolute() else root / args.deployed
        if not deployed.is_file():
            print(f"error: deployed profile not found: {deployed}", file=sys.stderr)
            return 2
        source_hash, deployed_hash = sha256(source), sha256(deployed)
        if source_hash != deployed_hash:
            failures += 1
            print(f"FAIL deployed profile differs from source\n"
                  f"     source   {source_hash}\n"
                  f"     deployed {deployed_hash}")
        else:
            print(f"OK   deployed copy matches source ({source_hash[:12]}…)")

    if failures:
        sys.stdout.flush()
        print(f"\n{failures} profile check(s) failed.", file=sys.stderr)
        return 1
    print(f"\nAll {len(profiles)} profile(s) passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
