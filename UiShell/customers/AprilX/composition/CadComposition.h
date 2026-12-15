#pragma once

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include <memory>

#include "ports/DefaultViewportFactory.h"

class ApplicationCompositionRoot;

namespace AprX
{
    class CadCommandPort;
    class CadDocumentViewportFactory;

    // CAD 组合根持有者：ApplicationCompositionRoot（唯一 owner）+ 视口工厂同寿命。
    // 【声明顺序】ownedRoot 在前、viewportFactory 在后：成员逆序析构，
    // 工厂（借用根服务）先销毁、根最后销毁，与 April 的 CompositionRootWiring 同一约定。
    struct CadWiring
    {
        CadWiring();
        ~CadWiring();
        CadWiring(const CadWiring&) = delete;
        CadWiring& operator=(const CadWiring&) = delete;

        std::unique_ptr<ApplicationCompositionRoot> ownedRoot;
        ApplicationCompositionRoot* root = nullptr;   // 始终指向 ownedRoot
        DefaultViewportFactory viewportFactory;
        bool built = false;
    };

    // 构建组合根并把服务注入视口工厂与命令端口（April attachCompositionRoot 的视口链部分）。
    // 失败不抛：built=false，调用方回退到占位视口/Null 端口语义（端口 isConnected 为假）。
    bool buildAndWireCad(CadWiring& wiring, CadCommandPort& port, CadDocumentViewportFactory& documents);
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
