#include "i18n/TextContext.h"

#include <QLatin1Char>

namespace AA
{
    QString textContextForKey(const QString& key)
    {
        // 只按第一个 '.' 切分：command.file.new 归到 command，menu.file 归到 menu，
        // 译者在 Linguist 里按模块浏览；无前缀的直写文本落到 Profile。
        const qsizetype separator = key.indexOf(QLatin1Char('.'));
        if (separator <= 0)
            return QStringLiteral("Profile");

        return key.left(separator);
    }
}  // namespace AA