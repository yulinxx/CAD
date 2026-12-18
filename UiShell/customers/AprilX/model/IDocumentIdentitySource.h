#pragma once

// S3 过渡：统一到 CadUi 身份/关闭守卫接口。
#include "UiCad/src/MultiDoc/DocumentIdentity.h"

namespace AprX
{
using CadUi::IDocumentIdentitySource;
using CadUi::IDocumentCloseGuard;
}  // namespace AprX
