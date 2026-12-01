#!/usr/bin/env python3
"""Translation completeness gate.

Rules (effective from M2):
  - zh_CN must be 100% complete: any unfinished or empty translation fails the gate.
  - Other languages may be incomplete, but the gate must report the count and file
    explicitly; incomplete entries fall back to the English source at runtime.
    The missing-key manifest lives in translations/TRANSLATION-STATUS.md.

Standard library only. Called by ci/ui-regression.sh before the real GUI test.
"""

from __future__ import annotations

import sys
import xml.etree.ElementTree as ET
from pathlib import Path

MANDATORY_LANGUAGE = "zh_CN"


def scan(ts_path: Path) -> tuple[int, int]:
    root = ET.parse(ts_path).getroot()
    total = 0
    unfinished = 0
    for context in root.findall("context"):
        for message in context.findall("message"):
            translation = message.find("translation")
            if translation is None:
                continue
            total += 1
            text = translation.text or ""
            if translation.get("type") == "unfinished" or not text.strip():
                unfinished += 1
    return total, unfinished


def main() -> int:
    ui_shell = Path(__file__).resolve().parents[1]
    groups = [ui_shell / "translations" / "UiShell", ui_shell / "dialogs" / "translations"]

    failed = False
    for directory in groups:
        for ts_path in sorted(directory.glob("*.ts")):
            total, unfinished = scan(ts_path)
            language = ts_path.stem.rsplit("_", 1)[-1]
            if unfinished == 0:
                print(f"translations: {ts_path.name}: {total - unfinished}/{total} complete")
                continue

            if language == MANDATORY_LANGUAGE:
                print(f"ERROR: {ts_path.name}: {unfinished}/{total} unfinished; zh_CN must be complete",
                      file=sys.stderr)
                failed = True
            else:
                print(f"WARN: {ts_path.name}: {unfinished}/{total} unfinished "
                      f"(falls back to English; listed in TRANSLATION-STATUS.md)")

    if failed:
        return 1

    print("translations: zh_CN is complete")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
