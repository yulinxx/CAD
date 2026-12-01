# UiShell 翻译状态

最后更新：M2（2026-12）

## 规则

- `zh_CN` 必须 100% 完成：`UiShell/ci/check-translations.py` 在 `ci/ui-regression.sh` 中强制校验。
- 其他语言允许未完成，但必须在本文件登记；运行期未完成条目回退英文源文案，不算通过。
- 新增语言或补译后，请同步更新本表与缺失清单。

## 完成度

| 语言 | UiShell shell | UiDialogs | 状态 |
|---|---|---|---|
| en_US | 41/41 | 22/22 | 源语言，完整 |
| zh_CN | 41/41 | 22/22 | **完整（门禁）** |
| de_DE | 14/41 | 22/22 | 未完成（27 条） |
| ja_JP | 14/41 | 22/22 | 未完成（27 条） |
| ko_KR | 14/41 | 22/22 | 未完成（27 条） |
| ru_RU | 14/41 | 22/22 | 未完成（27 条） |
| fr/es/pt/ar/it/hi/tr/vi | 无 `.ts` | 无 `.ts` | 未提供，运行期回退英文 |

> 内置语言表包含 14 种语言，但目前只有上表 6 种有翻译产物。其余 8 种会按
> `TranslationService::install()` 的回退路径使用英文，并在 `lastError()` 中给出原因。

## 未完成条目（de/ja/ko/ru 共用同一批 27 条）

### command

- `command/command.file.new`
- `command/command.file.open`
- `command/command.file.save`
- `command/command.edit.undo`
- `command/command.edit.redo`
- `command/command.help.about`
- `command/command.project.new`
- `command/command.project.open`
- `command/command.machining.start`
- `command/command.machining.pause`
- `command/command.tools.settings`
- `command/command.design.new`
- `command/command.design.sketch`
- `command/command.manufacture.preview`
- `command/command.manufacture.run`
- `command/command.analysis.measure`
- `command/command.window.reset`

### menu

- `menu/menu.file`
- `menu/menu.edit`
- `menu/menu.help`
- `menu/menu.project`
- `menu/menu.machining`
- `menu/menu.tools`
- `menu/menu.design`
- `menu/menu.manufacture`
- `menu/menu.analysis`
- `menu/menu.window`

## 自动化

- `UiShell/ci/check-translations.py`：扫描 `.ts`，zh_CN 有未完成条目时返回非零。
- `UiShell/ci/ui-regression.sh`：真实 GUI 用例之前先跑上述检查。
