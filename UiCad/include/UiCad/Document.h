#pragma once

#include <cstdint>
#include <vector>

// 2D 场景文档：客户持有文档实例，编辑仍经 SceneEditService。
#include "../../src/UI/Documents/SceneDocument2D.h"

class QObject;

namespace CadUi
{
// 场景变更的种类（位掩码）。与引擎的 Eg::SceneChangeKind 保持同一语义，
// 客户只依赖本枚举，不包含 Engine 头。
enum class DocumentChangeKind : std::uint32_t
{
    None = 0,
    Added = 1u << 0,
    Removed = 1u << 1,
    GeometryChanged = 1u << 2,
    StyleChanged = 1u << 3,
    VisibilityChanged = 1u << 4,
    LayerChanged = 1u << 5,
    SelectionChanged = 1u << 6,
    StructureChanged = 1u << 7,
    LockChanged = 1u << 8,
};

// 掩码里是否含某一语义。
inline bool hasDocumentChangeKind(DocumentChangeKind mask, DocumentChangeKind kind)
{
    return (static_cast<std::uint32_t>(mask) & static_cast<std::uint32_t>(kind)) != 0;
}

// 一条图元变更记录：同一图元的多次变更会合并，kinds 是并集。
struct DocumentChange
{
    std::int64_t entityId = 0;
    DocumentChangeKind kinds = DocumentChangeKind::None;
    std::uint64_t revision = 0;
};

// 一次读取到的变更集合；toRevision 应作为下一次读取的 cursor。
struct DocumentChangeSet
{
    std::uint64_t fromRevision = 0;
    std::uint64_t toRevision = 0;
    std::vector<DocumentChange> changes;
};

// 场景变更流（只读）：每个消费者持有自己的 cursor，互不影响。
class IDocumentChangeStream
{
public:
    using Cursor = std::uint64_t;

    virtual ~IDocumentChangeStream() = default;

    // 当前修订号。
    virtual Cursor currentRevision() const = 0;

    // 读取 cursor 之后的变更。返回 false 表示 cursor 太旧或场景被整体重置，
    // 调用方必须退化为全量重建。
    virtual bool readChanges(Cursor from, DocumentChangeSet& output) const = 0;
};

// 文档域窄接口：当前文档标识、变更通知源与场景变更流。
// 多文档的创建/关闭/切换仍由客户层管理，共享层只看到“当前文档”。
class IDocumentService
{
public:
    virtual ~IDocumentService() = default;

    // 当前文档标识；没有文档时为 -1。
    virtual int currentDocumentId() const = 0;

    // 场景/文档变更通知源；未接线时返回 nullptr。
    virtual QObject* changeNotifier() = 0;

    // 场景变更流；未接线时返回 nullptr（调用方应退化为全量刷新）。
    virtual IDocumentChangeStream* changeStream() = 0;
};
} // namespace CadUi
