#pragma once

#include <QVariantMap>

namespace AprX
{
    // CAD 引擎命令端口（ISP：只有一个 dispatch，参数为中性 QVariantMap）。
    // 承接 edit.*/tool.*/view.*（缩放）/file.*（打开保存导入）等“引擎侧”命令，
    // 使 AprilX 的菜单/工具栏/QML 只发意图，不感知 OperationBus 或文件服务。
    // Phase 2 由 CadCommandPort 实现（包装 CadApplication 的 OperationBus/ImportService），
    // 本接口与命令 id 映射保持不变——与 April 的 OperationBus 路径同一套命令目录。
    class ICadCommandPort
    {
    public:
        virtual ~ICadCommandPort() = default;

        // 返回 true 表示命令已被引擎接受并执行；false 表示未连接/不认识，上层据此提示用户。
        virtual bool dispatch(const QString& commandId, const QVariantMap& params) = 0;
        virtual bool isConnected() const = 0;
    };
}  // namespace AprX
