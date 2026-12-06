#include "Assembly/Runtime/ProfilePipeline.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <utility>

#include "Platform/WindowFrame.h"
#include "Platform/WindowCapabilities.h"
#include "Model/Assembly/AssemblyPlanner.h"
#include "Model/Profile/ProfileParser.h"

namespace AA
{
    namespace
    {
        // 外置 profile 的相对图标按 profile 目录解析；:/ 与绝对路径原样保留。
        QString resolveAssetPath(const QString& path, const QString& profileDir)
        {
            if (path.isEmpty() || profileDir.isEmpty() || path.startsWith(QLatin1Char(':'))
                || QFileInfo(path).isAbsolute())
            {
                return path;
            }
            return QDir(profileDir).absoluteFilePath(path);
        }
    }  // namespace

    bool ProfilePipeline::loadFromJson(const QByteArray& utf8Json, const ShellServices& shellServices)
    {
        m_strProfileDir.clear();
        return loadFromJsonImpl(utf8Json, shellServices, QString());
    }

    bool ProfilePipeline::loadFromJsonImpl(const QByteArray& utf8Json,
                                           const ShellServices& shellServices,
                                           const QString& profileDir)
    {
        m_strLastError.clear();
        m_strProfileDir = profileDir;

        // 缓存
        m_strProfileJson = utf8Json;

        // 站点可能用 --profile 换成外置 ui.json：在规划前让客户目录按这份
        // profile 补充登记菜单命令，否则新命令会被 AssemblyPlanner 过滤掉。
        // 该接口是可选的；core 不认识任何客户类型。
        if (shellServices.cmdProfileRegistrar)
            shellServices.cmdProfileRegistrar->registerFromProfile(utf8Json);

        const ProfileLoadResult result = ProfileParser::loadFromJson(utf8Json);
        m_parseDiagnostics = result.diagnostics;
        m_assemblyDiagnostics.clear();

        if (!result.isOk())
        {
            m_profileModel.reset();
            clearInfo();
            composeDiagnostics();
            return false;
        }

        m_profileModel = *result.profileModel;

        // M5：自绘标题栏在 Windows 上直接用这里的图标路径；先把相对路径
        // 解析成 <profileDir>/assets/... 再规划，外置 profile 才能换图标。
        m_profileModel->titleBar.strIcon = resolveAssetPath(
            m_profileModel->titleBar.strIcon, profileDir);

        return replan(shellServices);
    }

    bool ProfilePipeline::loadFromFile(const QString& filePath, const ShellServices& shellServices)
    {
        const QString profileDir = QFileInfo(filePath).absolutePath();

        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly))
        {
            Diagnostic d;
            d.level = Diagnostic::Level::Error;
            d.strJsonPath = QStringLiteral("$");
            d.strMsg = QStringLiteral("cannot open profile '%1'").arg(filePath);
            m_parseDiagnostics = { d };
            m_assemblyDiagnostics.clear();
            m_profileModel.reset();
            m_strProfileJson.clear();
            m_strProfileDir.clear();
            clearInfo();
            composeDiagnostics();
            return false;
        }
        return loadFromJsonImpl(file.readAll(), shellServices, profileDir);
    }

    bool ProfilePipeline::replan(const ShellServices& shellServices)
    {
        if (!m_profileModel)
            return false;

        // 先取版本再取快照
        const quint64 revision = shellServices.featureFlags ? shellServices.featureFlags->revision() : 0;
        FeatureFlagSet flags;
        if (shellServices.featureFlags)
            flags = shellServices.featureFlags->snapshot();

        m_assemblyInfo = planAssembly(
            *m_profileModel, flags, shellServices.cmdCatalog, shellServices.text,
            createWindowCapabilities());
        m_featureRev = revision;
        composeDiagnostics();
        return true;
    }

    void ProfilePipeline::setAssemblyDiagnostics(QList<Diagnostic> diag)
    {
        m_assemblyDiagnostics = std::move(diag);
        composeDiagnostics();
    }

    void ProfilePipeline::composeDiagnostics()
    {
        m_listDiagnostics = m_parseDiagnostics;

        // 规划器跳过的配置项（如菜单引用了未知命令）以 Warning 形式进入诊断，宿主才看得到。
        for (const QString& warning : m_assemblyInfo.strListWarnings)
        {
            Diagnostic d;
            d.level = Diagnostic::Level::Warning;
            d.strJsonPath = QStringLiteral("$");
            d.strMsg = warning;
            m_listDiagnostics.append(std::move(d));
        }

        m_listDiagnostics.append(m_assemblyDiagnostics);
        setFirstError();
    }

    void ProfilePipeline::setFirstError()
    {
        for (const Diagnostic& diagnostic : m_listDiagnostics)
        {
            if (diagnostic.level == Diagnostic::Level::Error)
            {
                m_strLastError = diagnostic.strJsonPath + QStringLiteral(": ") + diagnostic.strMsg;
                return;
            }
        }

        m_strLastError.clear();
    }

    void ProfilePipeline::clearInfo()
    {
        m_assemblyInfo = AssemblyInfo();
        m_featureRev = 0;
    }
}  // namespace AA