#pragma once

#include "OpRegistryTypes.h"
#include "UI/Service/ViewCaptureService.h"

namespace CadUi { class IAlgorithmHost; }

class OperationBus;
class SceneEditService;
class IUndoRedoManager;
class AlgorithmRunner;
class ViewportActionHub;
class LayerEditService;
class UnitManager;
class QWidget;

namespace Eg
{
    class EntityClipboard;
}

/**
 * @class CoreOperationRegistry
 * @brief 核心操作注册器（外观类）
 *
 * 将注册职责委托给子注册器：EditOperationRegistry、ViewOperationRegistry、
 * AlgorithmOperationRegistry、HelpOperationRegistry。
 * 从 CoreOperationRegistry.cpp（1620行）拆分而来（2026-09-08）。
 */
class CoreOperationRegistry
{
public:
    CoreOperationRegistry(OperationBus* bus,
        SceneEditService* editService,
        IUndoRedoManager* undoManager,
        Eg::EntityClipboard* clipboard,
        AlgorithmRunner* algorithmRunner,
        ViewportActionHub* viewportActionHub,
        LayerEditService* layerEditService,
        UnitManager* unitManager,
        QWidget* parentWidget,
        Ui::ViewCaptureService* captureService = nullptr,
        CadUi::IAlgorithmHost* algorithmHost = nullptr);

    void registerAll();

private:
    void registerHelpOperations();
    void registerEditOperations();
    void registerAlgorithmOperations();
    void registerViewOperations();

    OperationBus* m_bus;
    SceneEditService* m_editService;
    IUndoRedoManager* m_undoManager;
    Eg::EntityClipboard* m_clipboard;
    AlgorithmRunner* m_algorithmRunner;
    ViewportActionHub* m_viewportActionHub;
    LayerEditService* m_layerEditService;
    UnitManager* m_unitManager;
    QWidget* m_parentWidget{ nullptr };
    Ui::ViewCaptureService* m_captureService = nullptr;
    CadUi::IAlgorithmHost* m_algorithmHost = nullptr;
};
