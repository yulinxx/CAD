# UiShell 翻译全量覆盖实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 14 种内置语言在 UiShell 与 UiDialogs 两套 `.ts` 中全部有完整译文，消除运行期英文回退。

**Architecture:** 不改代码与构建：`.ts` 由 `UiTranslations.cmake` glob 自动编译为 `.qm`。以 `en_US` 为骨架派生 8 种缺失语言文件，补齐 de/ja/ko/ru 的 27 条未完成项，最后更新状态文档并全量校验。

**Tech Stack:** Qt Linguist `.ts`（XML，TS 2.1）、CMake/Ninja、Python 校验脚本。

**Spec:** `Docs/superpowers/specs/2026-12-21-ui-shell-translations-full-coverage-design.md`

## Global Constraints

- 只改 `UiShell/translations/UiShell/*.ts`、`UiShell/dialogs/translations/*.ts`、`UiShell/translations/TRANSLATION-STATUS.md`；不碰 `en_US`/`zh_CN` 内容，不碰 `UI`/`Engine` 子模块（`UI/Common/Translations/*.ts` 属子模块，另行处理）。
- 新文件的 context/message/source 必须与 `UiShell_en_US.ts` / `UiDialogs_en_US.ts` 完全一致（丢弃 `type="vanished"` 的 2 条 shell 消息），只改 `<TS language="...">` 属性与 `<translation>` 文本。
- `%1…%N` 占位符逐条原样保留（数量与编号一致）。
- 文件命名 `<模块>_<语言代码>.ts`，语言代码必须取自 `UiShell/src/i18n/TranslationService.cpp` 的 `kLanguages`：`fr_FR/es_ES/pt_PT/ar_AR/it_IT/hi_IN/tr_TR/vi_VN`。
- 机器初译在状态文档标注「待母语审校」，不得标记为已验收；`zh_CN` 仍是唯一有门禁保证的语言。
- `.ts` 为 UTF-8；XML 特殊字符转义（`&`→`&amp;`、`<`→`&lt;`）。
- 构建目录沿用 `build-April` / `build-AprilX`。

## Review Focus

- **占位符丢失/错序**（`Failed to load UI profile: %1 %2`、`sqrt(%1) = %2` 等）：期望运行期提示文本完整；测试：每条 source 的 `%N` 集合必须等于译文集合（Task 10 校验脚本）。
- **`language` 属性与文件名不一致**：期望加载到正确语言；测试：断言 `<TS language>` 等于文件名中的语言代码（Task 10 校验脚本）。
- **新文件 message 集合与 en 骨架不一致**（漏条目）：期望无运行期英文回退；测试：断言新文件 source 集合等于 en 当前（非 vanished）集合（Task 10 校验脚本）。
- **`type="unfinished"` 残留**：期望检查脚本零 WARN；测试：`python3 UiShell/ci/check-translations.py`（每个任务）。
- **多行/含特殊字符的 source 被改坏**：期望 `.qm` 编译成功；测试：`ninja UiTranslations`（每个任务）。

---

### Task 1: 补齐 de/ja/ko/ru 的 27 条未完成项

**Files:**
- Modify: `UiShell/translations/UiShell/UiShell_de_DE.ts`
- Modify: `UiShell/translations/UiShell/UiShell_ja_JP.ts`
- Modify: `UiShell/translations/UiShell/UiShell_ko_KR.ts`
- Modify: `UiShell/translations/UiShell/UiShell_ru_RU.ts`

**Interfaces:**
- Consumes: 27 条键清单（`TRANSLATION-STATUS.md`「未完成条目」段：17 个 `command/*` + 10 个 `menu/*`），以及 `UiShell_en_US.ts` 中每条的英文标签（如 `command.file.new` → `New`、`menu.file` → `File`）。
- Produces: 4 个文件 0 unfinished，供 Task 10 校验。

- [ ] **Step 1: 读取源标签与术语参考**

对照 `UiShell_en_US.ts` 取 27 条的英文标签；术语参考 `UiShell_zh_CN.ts` 与各文件已完成的 14 条（主题名等）。

- [ ] **Step 2: 逐条写入译文并删除 `type="unfinished"`**

只改 `<translation>` 内容，保持 `<location>`/`<source>` 不动。示例（de）：
`<source>command.file.new</source><translation>Neu</translation>`。

- [ ] **Step 3: 验证检查脚本**

Run: `python3 UiShell/ci/check-translations.py`
Expected: 这 4 个文件不再出现 WARN；其余输出不变。

- [ ] **Step 4: Commit**

```bash
git add UiShell/translations/UiShell/UiShell_{de_DE,ja_JP,ko_KR,ru_RU}.ts
git commit -m "i18n: 补齐 de/ja/ko/ru 的 27 条 UiShell 翻译"
```

---

### Task 2: 新增 fr_FR 翻译（骨架派生）

**Files:**
- Create: `UiShell/translations/UiShell/UiShell_fr_FR.ts`
- Create: `UiShell/dialogs/translations/UiDialogs_fr_FR.ts`

**Interfaces:**
- Consumes: `UiShell_en_US.ts`（41 条，其中 2 条 `type="vanished"`）、`UiDialogs_en_US.ts`（22 条）。
- Produces: 两个 fr_FR 文件，`<TS version="2.1" language="fr_FR">`，供 Task 10 校验。

- [ ] **Step 1: 生成骨架（一次性脚本，不入库）**

解析 en_US 的 context/message，复制 `<name>`/`<source>`，丢弃 vanished 消息，`language` 置 `fr_FR`，`<translation>` 先留空。

- [ ] **Step 2: 逐条填入法语译文**

CAD/菜单常用术语；`%N` 占位符原样保留；含换行的 source 保持译文换行结构合理。

- [ ] **Step 3: 编译与检查**

Run: `cd build-AprilX && ninja UiTranslations && python3 ../UiShell/ci/check-translations.py`
Expected: 生成 `build-AprilX/UiShell/translations/UiShell_fr_FR.qm` 与 `UiDialogs_fr_FR.qm`；对该语言零 WARN。

- [ ] **Step 4: Commit**

```bash
git add UiShell/translations/UiShell/UiShell_fr_FR.ts UiShell/dialogs/translations/UiDialogs_fr_FR.ts
git commit -m "i18n: 新增 fr_FR 翻译（机器初译）"
```

---

### Task 3: 新增 es_ES 翻译

**Files:**
- Create: `UiShell/translations/UiShell/UiShell_es_ES.ts`
- Create: `UiShell/dialogs/translations/UiDialogs_es_ES.ts`

**Interfaces:**
- Consumes / Produces: 同 Task 2，语言代码换 `es_ES`，译文为西班牙语。

- [ ] **Steps 1–4 同 Task 2**（骨架派生 → 填译 → `ninja UiTranslations` + 检查脚本 → Commit `i18n: 新增 es_ES 翻译（机器初译）`）。

---

### Task 4: 新增 pt_PT 翻译

**Files:**
- Create: `UiShell/translations/UiShell/UiShell_pt_PT.ts`
- Create: `UiShell/dialogs/translations/UiDialogs_pt_PT.ts`

**Interfaces:**
- Consumes / Produces: 同 Task 2，语言代码换 `pt_PT`，译文为葡萄牙语（葡萄牙用法）。

- [ ] **Steps 1–4 同 Task 2**（Commit `i18n: 新增 pt_PT 翻译（机器初译）`）。

---

### Task 5: 新增 ar_AR 翻译

**Files:**
- Create: `UiShell/translations/UiShell/UiShell_ar_AR.ts`
- Create: `UiShell/dialogs/translations/UiDialogs_ar_AR.ts`

**Interfaces:**
- Consumes / Produces: 同 Task 2，语言代码换 `ar_AR`，译文为阿拉伯语（RTL 布局适配不在本任务范围）。

- [ ] **Steps 1–4 同 Task 2**（Commit `i18n: 新增 ar_AR 翻译（机器初译）`）。

---

### Task 6: 新增 it_IT 翻译

**Files:**
- Create: `UiShell/translations/UiShell/UiShell_it_IT.ts`
- Create: `UiShell/dialogs/translations/UiDialogs_it_IT.ts`

**Interfaces:**
- Consumes / Produces: 同 Task 2，语言代码换 `it_IT`，译文为意大利语。

- [ ] **Steps 1–4 同 Task 2**（Commit `i18n: 新增 it_IT 翻译（机器初译）`）。

---

### Task 7: 新增 hi_IN 翻译

**Files:**
- Create: `UiShell/translations/UiShell/UiShell_hi_IN.ts`
- Create: `UiShell/dialogs/translations/UiDialogs_hi_IN.ts`

**Interfaces:**
- Consumes / Produces: 同 Task 2，语言代码换 `hi_IN`，译文为印地语。

- [ ] **Steps 1–4 同 Task 2**（Commit `i18n: 新增 hi_IN 翻译（机器初译）`）。

---

### Task 8: 新增 tr_TR 翻译

**Files:**
- Create: `UiShell/translations/UiShell/UiShell_tr_TR.ts`
- Create: `UiShell/dialogs/translations/UiDialogs_tr_TR.ts`

**Interfaces:**
- Consumes / Produces: 同 Task 2，语言代码换 `tr_TR`，译文为土耳其语。

- [ ] **Steps 1–4 同 Task 2**（Commit `i18n: 新增 tr_TR 翻译（机器初译）`）。

---

### Task 9: 新增 vi_VN 翻译

**Files:**
- Create: `UiShell/translations/UiShell/UiShell_vi_VN.ts`
- Create: `UiShell/dialogs/translations/UiDialogs_vi_VN.ts`

**Interfaces:**
- Consumes / Produces: 同 Task 2，语言代码换 `vi_VN`，译文为越南语。

- [ ] **Steps 1–4 同 Task 2**（Commit `i18n: 新增 vi_VN 翻译（机器初译）`）。

---

### Task 10: 状态文档更新与全量校验

**Files:**
- Modify: `UiShell/translations/TRANSLATION-STATUS.md`

**Interfaces:**
- Consumes: Task 1–9 产出的全部 `.ts`。
- Produces: 更新后的状态文档 + 全量校验结论。

- [ ] **Step 1: 更新完成度表**

de/ja/ko/ru → 41/41；8 种新语言 → 41/41 与 22/22，状态列写「机器初译，待母语审校」；保留 zh_CN 门禁说明与 en_US 源语言说明；删除「未完成条目」清单（改为「无」）。

- [ ] **Step 2: 全量一致性校验**

Run:

```bash
python3 - <<'PY'
import re, sys, xml.etree.ElementTree as ET
from pathlib import Path

LANG_CODES = ["fr_FR","es_ES","pt_PT","ar_AR","it_IT","hi_IN","tr_TR","vi_VN"]

def messages(root):
    out = {}
    for ctx in root.findall("context"):
        name = ctx.find("name")
        for m in ctx.findall("message"):
            src = m.find("source")
            tr = m.find("translation")
            if src is None or (tr is not None and tr.get("type") == "vanished"):
                continue
            out[(name.text if name is not None else "", src.text or "")] = tr
    return out

pairs = [(Path(f"UiShell/translations/UiShell/UiShell_{c}.ts"),
          Path("UiShell/translations/UiShell/UiShell_en_US.ts"), c) for c in LANG_CODES]
pairs += [(Path(f"UiShell/dialogs/translations/UiDialogs_{c}.ts"),
           Path("UiShell/dialogs/translations/UiDialogs_en_US.ts"), c) for c in LANG_CODES]
pairs += [(Path(f"UiShell/translations/UiShell/UiShell_{c}.ts"),
           Path("UiShell/translations/UiShell/UiShell_en_US.ts"), c)
          for c in ["de_DE","ja_JP","ko_KR","ru_RU"]]

for ts, en, code in pairs:
    root = ET.parse(ts).getroot()
    assert root.get("language") == code, f"{ts}: language={root.get('language')} != {code}"
    en_map, our = messages(ET.parse(en).getroot()), messages(root)
    assert set(en_map) <= set(our), f"{ts}: missing {sorted(set(en_map) - set(our))[:3]}"
    for key, tr in our.items():
        text = (tr.text or "") if tr is not None else ""
        assert tr is not None and tr.get("type") != "unfinished" and text.strip(), f"{ts}: unfinished {key}"
        want, got = re.findall(r"%\d", key[1]), re.findall(r"%\d", text)
        assert sorted(want) == sorted(got), f"{ts}: placeholder mismatch {key}: {want} != {got}"
print(f"OK: {len(pairs)} files")
PY
```

Expected: `OK: 20 files`（8 语言 × 2 模块 + 4 个已有语言）。

- [ ] **Step 3: 检查脚本与单测**

Run: `python3 UiShell/ci/check-translations.py && cd build-AprilX && ctest -R tstTranslation`
Expected: 零 WARN/ERROR；`tstTranslation` 通过。

- [ ] **Step 4: 确认全部 `.qm` 生成**

Run: `ls build-AprilX/UiShell/translations/*.qm | wc -l`
Expected: `28`（14 语言 × UiShell/UiDialogs）。

- [ ] **Step 5: Commit**

```bash
git add UiShell/translations/TRANSLATION-STATUS.md
git commit -m "docs(i18n): 更新翻译状态表，14 语言全量覆盖"
```
