#pragma once

// 4g 批 1：测试图形生成的算法纵切片。
// compute 产出纯值多边形批次（不碰场景），落库由按文档解析的
// DrawnEntity2DResultApplier 事务完成（一条撤销记录）。

#include <QWidget>

#include "UiShell/Contract/AlgorithmTypes.h"

namespace CadUi
{
class Services;
}

namespace CadUi
{
inline constexpr char kTestGenerateAlgorithmId[] = "2d.test_generate";

// 纯计算（可独立测试）：生成一批多边形纯值（不碰场景）。参数 count 可经
// request.params 覆盖。
AA::AlgorithmResult computeTestGenerate(const AA::AlgorithmRequest& request);

// 注册纯计算。
void attachTestGenerateAlgorithm(CadUi::Services& services);
} // namespace CadUi
