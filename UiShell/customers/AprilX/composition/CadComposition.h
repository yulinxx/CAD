#pragma once

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "UiCad/Ports/DefaultViewportFactory.h"
#include "../../_compat/CadPortsAliases.h"   // 兼容别名，仅客户层使用

namespace CadUi
{
    class Runtime;
    class Services;
    class CompositionPorts;   // UiCad 内部迁移窄口；只在 .cpp include
}

namespace AprX
{
    class CadCommandPort;
    class CadDocumentViewportFactory;

    // 组合根由 CadUi::Runtime 独占持有；CadWiring 只借用 Runtime 产出的 Services，
    // 不创建、不查找任何组合根。
    // 【声明顺序】viewportFactory 在后：成员逆序析构，工厂（借用 Services 的视口服务）
    // 先销毁，Services 借用者最后销毁。
    struct CadWiring
    {
        CadWiring();
        ~CadWiring();
        CadWiring(const CadWiring&) = delete;
        CadWiring& operator=(const CadWiring&) = delete;

        CadUi::Services* services = nullptr;         // Runtime::services()（未装配时是 NullServices）
        CadUi::CompositionPorts* ports = nullptr;    // 迁移期窄口；NullServices 时为 nullptr
        DefaultViewportFactory viewportFactory;
        bool built = false;
    };

    // 从 Runtime 的 Services 取能力并注入视口工厂与文档场景仓库。
    // 失败不抛：built=false，调用方回退到占位视口/Null 端口语义（端口 isConnected 为假）。
    bool buildAndWireCad(CadWiring& wiring, CadUi::Runtime& runtime,
                         CadCommandPort& port, CadDocumentViewportFactory& documents);
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
