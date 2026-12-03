// MainTests 入口：移除旧 LegacyUI 后，不再依赖旧测试先建 QApplication。
// 这里统一建一个 QApplication，再跑 gtest；各用例若自建需用 if(!qApp) 守卫。

#include <gtest/gtest.h>

#include <QApplication>

int main(int argc, char** argv)
{
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", QByteArray("offscreen"));

    QApplication app(argc, argv);

    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
