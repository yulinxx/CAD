#pragma once

#include <QString>

#include "OpRegistryTypes.h"

class OperationBus;
class AlgorithmRunner;
class QWidget;
class SceneEditService;

namespace CadUi
{
class IAlgorithmHost;
}

/**
 * @class AlgorithmOperationRegistry
 * @brief 算法操作注册器 — 填充/偏移/阵列/布尔运算等算法操作
 *
 * 从 CoreOperationRegistry 拆分而来（2026-09-08）。
 * 4g：已迁到新算法服务的操作（algorithmHost 非空时）直接经 AA::IAlgorithmService 提交，
 * 其余仍走旧 AlgorithmRunner。
 */
class AlgorithmOperationRegistry
{
public:
    AlgorithmOperationRegistry(OperationBus* bus, AlgorithmRunner* algorithmRunner, SceneEditService* sceneEdit,
        QWidget* parentWidget, CadUi::IAlgorithmHost* algorithmHost = nullptr,
        QString documentId = QString());

    void registerAll();

private:
    OperationBus* m_bus;
    AlgorithmRunner* m_algorithmRunner;
    SceneEditService* m_sceneEdit{ nullptr };
    QWidget* m_parentWidget;
    CadUi::IAlgorithmHost* m_algorithmHost{ nullptr };
    QString m_documentId;
};
