#pragma once

#include "UiShell/Contract/FeatureFlag.h"
#include "Model/Assembly/AssemblyInfo.h"
#include "Model/Profile/ProfileModel.h"
#include "Model/Spec/WindowCapabilities.h"

namespace AA
{
    class ICommandCatalog;
    class ITextProvider;

    // caps：平台能力（由平台层 createWindowCapabilities() 产出后注入；model 层不写平台宏）。
    AssemblyInfo planAssembly(const ProfileModel& model,
        const FeatureFlagSet& flags,
        const ICommandCatalog* catalog = nullptr,
        const ITextProvider* text = nullptr,
        const WindowCapabilities& caps = WindowCapabilities{});
}  // namespace AA
