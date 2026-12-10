#pragma once

namespace AprX
{
    // 激光加工参数（值对象）：只承载数值与边界，不依赖 UI/硬件实现。
    // 界面控件改值 -> LaserJobController 校验后写入 -> ILaserProcessPort 下发，单向数据流。
    struct LaserParams
    {
        int powerPercent = 60;      // 1..100 %
        double speedMmPerSec = 120.0;  // >0 mm/s
        int passes = 1;             // >=1
        double focusMm = 0.0;       // 焦距偏移 mm，允许负值
        bool airAssist = true;

        bool isValid() const
        {
            return powerPercent >= 1 && powerPercent <= 100
                && speedMmPerSec > 0.0 && passes >= 1;
        }
    };
}  // namespace AprX
