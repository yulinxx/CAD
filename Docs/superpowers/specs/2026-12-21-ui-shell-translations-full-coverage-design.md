# UiShell 翻译全量覆盖设计（14 内置语言）

- 日期：2026-12-21
- 状态：待批准
- 范围：`UiShell/translations/UiShell/*.ts`、`UiShell/dialogs/translations/*.ts`、`UiShell/translations/TRANSLATION-STATUS.md`

## 意图与原因

内置语言表（`UiShell/src/i18n/TranslationService.cpp` 的 `kLanguages`）声明 14 种语言，
但只有 6 种有翻译产物：fr/es/pt/ar/it/hi/tr/vi 运行期静默回退英文；de/ja/ko/ru 的 UiShell
各有 27 条未完成。目标是消除「声明了但没交付」的落差，让 14 种语言都有完整 `.ts`。

## 目标

1. de/ja/ko/ru 的 27 条 UiShell 缺口补齐（4 语言 × 27 条）。
2. 为 fr_FR/es_ES/pt_PT/ar_AR/it_IT/hi_IN/tr_TR/vi_VN 新建 UiShell 与 UiDialogs 两套 `.ts`
   （8 语言 × 2 套，共 16 个文件），每条 message 都有译文。
3. `TRANSLATION-STATUS.md` 全表更新，`check-translations.py` 零 WARN，构建确认 `.qm` 全部生成。

## 非目标

- 不引入 `lupdate`/翻译平台工作流（仓库现无此流程，现有 `.ts` 手工维护）。
- 不改 `TranslationService` 的语言表或回退逻辑（表已是 14 种，无需代码改动）。
- 不做 RTL 布局适配（`ar` 的界面方向属渲染层，另行处理）。
- 不改 `zh_CN` 门禁规则。

## 约束

- 新 `.ts` 必须与 `en_US` 骨架的 context/message 集合完全一致（id、source 文本不变），
  只改 `language` 属性与 `<translation>` 内容，避免运行期键不匹配。
- 文件命名 `<库名>_<语言>.ts`（如 `UiShell_fr_FR.ts`），与语言表的 `LanguageDescriptor`
  代码一一对应；`.qm` 由 `UiTranslations.cmake` 的 glob 自动编译，无需改 CMake。
- `zh_CN` 必须保持 100%（门禁强制）。

## 方案

**A（已选）· 以 en_US 为骨架生成**：以 `UiShell_en_US.ts` / `UiDialogs_en_US.ts` 为模板，
生成 8 个新语言文件；de/ja/ko/ru 缺口直接填入现有文件。格式与现有 6 语言一致，diff 可控。

**B · lupdate 重生成**：无既有流程，会重排 id/加 location 行，产生全文件噪音 diff，弃。

**C · 空骨架交译员**：不满足「不再回退英文」，弃。

## 已定的做法

- 用一次性脚本从 en_US 骨架派生新文件（保留 context/source，替换 translation），
  脚本不入库；`.ts` 本身是交付物。
- 术语沿用现有 de/ja/ko/ru/zh 译法与仓库语境（如 menu.file → 文件/Datei/ファイル）。
- 质量口径：新增译文为机器初译，`TRANSLATION-STATUS.md` 如实标注「待母语审校」，
  不标记为已验收；`zh_CN` 仍是唯一有门禁保证的语言。

## 留给实施者

- 8 语言各 63 条（41 shell + 22 dialogs）的具体译法；逐语言保持风格一致。
- 验证方式：`python3 UiShell/ci/check-translations.py` 零 WARN；构建确认 14×2 套 `.qm` 生成；
  现有翻译相关单测（如有）通过。
