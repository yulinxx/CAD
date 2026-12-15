#pragma once

/**
 * @file ProductStartup.h
 * @brief 产品启动策略：日志、崩溃捕获与初始化器的统一接线。
 *
 * 客户在 createCustomerModule() 的产品生命周期钩子里调用这些函数。
 * 产品名来自 QCoreApplication 身份（入口按 UI_CUSTOMER 设置），
 * 本模块不硬编码任何客户名。
 */

/**
 * @brief QApplication 创建之后、UiShell 窗口创建之前的应用初始化。
 * @return 0 继续启动；非 0 作为退出码返回。
 *
 * 注意：本函数只负责 BundleResources / AppInitializer / CrashHandler 等
 * 基础初始化。许可闸门涉及弹 QDialog，必须在主事件循环已启动
 * （app.exec() 之后）才调用，由客户在 afterBootstrap 里单独触发。
 */
int productPostAppInit(int argc, char** argv);

/// 组合根装配完成后执行配置自检与退出时保存接线。
void productAfterBootstrap();

/// 事件循环结束后关闭日志/崩溃捕获/初始化器。
void productShutdown();
