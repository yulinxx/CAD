#include "TranslationService.h"

#include <QCoreApplication>
#include <QDir>
#include <QLocale>
#include <QStringList>
#include <QTranslator>

#include <iterator>

namespace AA
{
    namespace
    {
        // 一种内置语言的完整命名信息。
        //   id         —— 归一化后的唯一标识，也是 .qm 文件名里的语言段（zh_CN）。
        //   prefix     —— 系统 locale / --lang 的语言前缀，大小写不敏感匹配
        //                 （zh-Hans、zh_TW 都落到 zh_CN）。
        //   legacyCode —— 历史客户 .qm 使用的短码文件名（April_zh.qm）；
        //                 没有短码历史时为空，表示只装规范化文件名。
        struct LanguageDescriptor
        {
            const char* id;
            const char* prefix;
            const char* legacyCode;
        };

        // 顺序即 builtinLanguages() 的返回顺序；英文在首位作为源语言与最终回退。
        // 归一化、支持判断、短码别名全部从这张表派生 —— 新增语种只改这里。
        constexpr LanguageDescriptor kLanguages[] = {
            { "en_US", "en", nullptr },
            { "zh_CN", "zh", "zh" },
            { "ja_JP", "ja", "ja" },
            { "ko_KR", "ko", "ko" },
            { "fr_FR", "fr", "fr" },
            { "de_DE", "de", "de" },
            { "es_ES", "es", "es" },
            { "pt_PT", "pt", "pt" },
            { "ru_RU", "ru", "ru" },
            { "ar_AR", "ar", "ar" },
            { "it_IT", "it", "it" },
            { "hi_IN", "hi", "hi" },
            { "tr_TR", "tr", "tr" },
            { "vi_VN", "vi", "vi" },
        };

        const QString kEnUs = QStringLiteral("en_US");

        // 框架 shell 库的翻译文件固定叫 UiShell_<language>.qm。
        const QString kShellModule = QStringLiteral("UiShell");

        const LanguageDescriptor* descriptorForId(const QString& id)
        {
            for (const LanguageDescriptor& entry : kLanguages)
            {
                if (id == QLatin1String(entry.id))
                    return &entry;
            }
            return nullptr;
        }

        QString qmFileName(const QString& module, const QString& language)
        {
            return module + QLatin1Char('_') + language + QStringLiteral(".qm");
        }

        QString moduleFromFileName(const QString& fileName, const QString& language)
        {
            const QString suffix = QLatin1Char('_') + language + QStringLiteral(".qm");
            if (!fileName.endsWith(suffix))
                return QString();

            return fileName.left(fileName.size() - suffix.size());
        }
    }  // namespace

    TranslationService::TranslationService()
    {
    }

    TranslationService::~TranslationService()
    {
        uninstall();
    }

    QStringList TranslationService::builtinLanguages() const
    {
        QStringList languages;
        languages.reserve(static_cast<int>(std::size(kLanguages)));
        for (const LanguageDescriptor& entry : kLanguages)
            languages.append(QString::fromLatin1(entry.id));
        return languages;
    }

    QString TranslationService::normalizeLanguageId(const QString& id) const
    {
        const QString trimmed = id.trimmed();
        // 空 id 表示“未指定语言”，由 defaultLanguage() 决定跟随系统。
        if (trimmed.isEmpty())
            return QString();

        // "en-US" 与 "en_US" 是同一种语言，先统一分隔符再比较。
        QString normalized = trimmed;
        normalized.replace(QLatin1Char('-'), QLatin1Char('_'));
        const QString lower = normalized.toLower();

        // 只按语言前缀匹配，地区差异（zh_TW、en_GB、de_AT）统一归到内置翻译。
        for (const LanguageDescriptor& entry : kLanguages)
        {
            if (lower.startsWith(QLatin1String(entry.prefix)))
                return QString::fromLatin1(entry.id);
        }
        return trimmed;
    }

    bool TranslationService::isSupported(const QString& lang) const
    {
        return descriptorForId(lang) != nullptr;
    }

    QString TranslationService::defaultLanguage() const
    {
        // 系统语言受支持时直接使用；不在支持列表里则回退英文。
        const QString system = normalizeLanguageId(QLocale::system().name());
        return isSupported(system) ? system : kEnUs;
    }

    QString TranslationService::defaultDirectory() const
    {
        const QString appDir = QCoreApplication::applicationDirPath();
        QStringList candidates{
            QDir(appDir).filePath(QStringLiteral("translations")),
            QDir(appDir).filePath(QStringLiteral("../Resources/translations")),
            QDir(appDir).filePath(QStringLiteral("../share/april/translations")),
        };
        candidates.removeDuplicates();
        for (const QString& candidate : candidates)
        {
            if (QDir(candidate).exists())
                return QDir::cleanPath(candidate);
        }
        return QDir::cleanPath(candidates.front());
    }

    bool TranslationService::install(const QString& lang, const QString& dir)
    {
        // 先彻底卸下旧 translator，保证运行期切换不会叠加旧语言的条目。
        uninstall();

        // 未指定语言时跟随系统；传入未知语言时保留原样以便在错误里说明。
        m_requested = lang.trimmed().isEmpty() ? defaultLanguage() : normalizeLanguageId(lang);
        m_directory = dir.trimmed().isEmpty() ? defaultDirectory() : QDir::cleanPath(dir);
        m_language.clear();
        m_lastError.clear();

        if (!isSupported(m_requested))
        {
            // 不支持的语言回退英文；尽力装载英文包，保证 profile key 也有可读文案。
            loadLanguage(kEnUs);
            m_language = kEnUs;
            m_lastError = QStringLiteral("Unsupported language '%1'; falling back to en_US.").arg(m_requested);
            return false;
        }

        const int loaded = loadLanguage(m_requested);
        if (loaded > 0)
        {
            m_language = m_requested;
            return true;
        }

        // 目标语言完全缺失时回退英文；英文自身缺失仍可显示代码里的英文原文。
        if (m_requested != kEnUs)
            loadLanguage(kEnUs);

        m_language = kEnUs;

        if (m_requested == kEnUs)
            return true;

        m_lastError = QStringLiteral("Translation file for %1 not found: %2/%3; falling back to en_US.")
            .arg(m_requested, m_directory, qmFileName(kShellModule, m_requested));

        return false;
    }

    int TranslationService::loadLanguage(const QString& lang)
    {
        // 规范化文件名优先；历史短码文件名作为别名补装。
        int loaded = loadLanguageFiles(lang);
        for (const QString& alias : legacyShortCodes(lang))
            loaded += loadLanguageFiles(alias);
        return loaded;
    }

    QStringList TranslationService::legacyShortCodes(const QString& lang) const
    {
        const LanguageDescriptor* entry = descriptorForId(lang);
        if (!entry || !entry->legacyCode)
            return {};
        return { QString::fromLatin1(entry->legacyCode) };
    }

    int TranslationService::loadLanguageFiles(const QString& lang)
    {
        int loaded = 0;

        // shell 自己的 .qm 必须先装上：菜单/标题栏/关于框都靠它。
        if (loadFile(m_directory + QLatin1Char('/') + qmFileName(kShellModule, lang)))
            ++loaded;

        // 其余库的翻译按目录里实际存在的文件装载：
        // 新增客户库只要把 <库名>_<language>.qm 放进同一目录，就自动生效。
        const QStringList filters{ QStringLiteral("*_") + lang + QStringLiteral(".qm") };
        const QStringList files = QDir(m_directory).entryList(filters, QDir::Files, QDir::Name);

        for (const QString& fileName : files)
        {
            const QString module = moduleFromFileName(fileName, lang);
            if (module.isEmpty() || module == kShellModule)
                continue;

            if (loadFile(m_directory + QLatin1Char('/') + fileName))
                ++loaded;
        }

        return loaded;
    }

    bool TranslationService::loadFile(const QString& path)
    {
        // 同一个文件可能同时匹配规范化名与短码别名；只装一次，避免重复 translator。
        if (m_loadedFiles.contains(path))
            return false;

        auto* translator = new QTranslator;
        if (!translator->load(path))
        {
            delete translator;
            return false;
        }
        QCoreApplication::installTranslator(translator);
        m_translators.append(translator);
        m_loadedFiles.append(path);
        return true;
    }

    void TranslationService::uninstall()
    {
        for (QTranslator* translator : m_translators)
        {
            QCoreApplication::removeTranslator(translator);
            delete translator;
        }
        m_translators.clear();
        m_loadedFiles.clear();
        m_language.clear();
    }

    bool TranslationService::isInstalled() const
    {
        return !m_translators.isEmpty();
    }

    QString TranslationService::language() const
    {
        return m_language;
    }

    QString TranslationService::requestedLanguage() const
    {
        return m_requested;
    }

    QString TranslationService::lastError() const
    {
        return m_lastError;
    }

    QString TranslationService::directory() const
    {
        return m_directory;
    }

    ITranslationService* createTranslationService()
    {
        return new TranslationService;
    }
}  // namespace AA
