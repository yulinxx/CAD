#include "TestGenerateAlgorithmSlice.h"

#include <QJsonArray>
#include <QJsonObject>

#include <random>
#include <vector>

#include "UI/Algorithm/RandomShapeGenerator.h"
#include "UiCad/Services.h"
#include "../ports/DrawnEntity2DResultApplier.h"

namespace CadUi
{
namespace
{
// 网格摆放参数（与旧 RandomShapeSceneBuilder 的默认值一致）。
constexpr int kColumns = 10;
constexpr double kSpacing = 25.0;
constexpr double kJitter = 25.0;

} // namespace

AA::AlgorithmResult computeTestGenerate(const AA::AlgorithmRequest& request)
{
    AA::AlgorithmResult result;
    result.taskId = request.taskId;

    UI::RandomShapeConfig config;
    if (request.params.contains(QStringLiteral("count")))
        config.count = request.params.value(QStringLiteral("count")).toInt(config.count);

    // 纯计算：生成器无状态、线程安全，不触碰场景/Qt 控件。
    const std::vector<UI::RandomShape> shapes = UI::RandomShapeGenerator::generate(config);
    if (shapes.empty())
    {
        result.state = AA::AlgorithmState::Failed;
        result.errorCode = QStringLiteral("empty_generation");
        result.errorMessage = QStringLiteral("no shapes generated");
        return result;
    }

    const double cellW = config.maxWidth + kSpacing;
    const double cellH = config.maxHeight + kSpacing;
    std::mt19937_64 rng(std::random_device{}());
    std::uniform_real_distribution<double> jitter(-kJitter, kJitter);

    auto payload = std::make_shared<CadPorts::Entity2DBatchPayload>();
    payload->entities.reserve(shapes.size());
    for (std::size_t i = 0; i < shapes.size(); ++i)
    {
        const UI::RandomShape& shape = shapes[i];
        if (shape.vertices.size() < 3)
            continue;
        const int row = static_cast<int>(i) / kColumns;
        const int col = static_cast<int>(i) % kColumns;
        const double offsetX = col * cellW + jitter(rng);
        const double offsetY = row * cellH + jitter(rng);

        AA::Entity2DValue value;
        value.kind = QStringLiteral("polygon");
        QJsonArray vertices;
        for (Ut::Vec2d point : shape.vertices)
        {
            point = Ut::Vec2d(point.x() + offsetX, point.y() + offsetY);
            vertices.append(QJsonObject{
                { QStringLiteral("x"), point.x() },
                { QStringLiteral("y"), point.y() },
            });
        }
        value.fields.insert(QStringLiteral("vertices"), vertices);
        payload->entities.push_back(value);
    }

    if (payload->entities.empty())
    {
        result.state = AA::AlgorithmState::Failed;
        result.errorCode = QStringLiteral("empty_generation");
        result.errorMessage = QStringLiteral("all generated shapes were degenerate");
        return result;
    }

    result.state = AA::AlgorithmState::Succeeded;
    result.payload = QJsonObject{
        { QStringLiteral("createdCount"), static_cast<int>(payload->entities.size()) } };
    result.outputPayload = payload;
    return result;
}

void attachTestGenerateAlgorithm(CadUi::Services& services)
{
    services.algorithms().registerCompute(kTestGenerateAlgorithmId, &computeTestGenerate);
}
} // namespace CadUi
