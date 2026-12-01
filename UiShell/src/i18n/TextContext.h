#pragma once

#include <QString>

namespace AA
{
    // profile 文本 key → Qt 翻译上下文。
    // 规则：取第一个 '.' 之前的部分（menu.file → menu，command.file.new → command）；
    // 不含 '.' 的文本（如 profile 里直接写 "File"）归到 Profile。
    // shell 内部纯函数（QtTextProvider 使用），不导出。
    QString textContextForKey(const QString& key);
}  // namespace AA
