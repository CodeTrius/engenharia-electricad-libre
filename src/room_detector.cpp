#include "room_detector.h"

#include <QMap>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

QString csvField(QString value)
{
    value.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QStringLiteral("\"%1\"").arg(value);
}

QString folded(QString value)
{
    value = value.normalized(QString::NormalizationForm_D);
    value.remove(QRegularExpression(QStringLiteral("[\\x{0300}-\\x{036f}]")));
    return value.toUpper().simplified();
}

QString pointLabel(const ElectricalPoint &point)
{
    return point.description.trimmed().isEmpty()
        ? ElectricalModel::typeLabel(point.type)
        : point.description.trimmed();
}

bool generatedLayer(const QString &layer)
{
    return layer.trimmed().toUpper().startsWith(QStringLiteral("ELECTRICAD_"));
}

} // namespace

QString RoomDetector::cleanRoomLabel(const QString &text)
{
    QString result = text;
    result.replace(QStringLiteral("\\P"), QStringLiteral(" "), Qt::CaseInsensitive);
    result.remove(QRegularExpression(QStringLiteral("\\\\[A-Za-z][^;{}]*;")));
    result.remove(QLatin1Char('{'));
    result.remove(QLatin1Char('}'));
    result = result.simplified();
    result.remove(QRegularExpression(
        QStringLiteral("\\s+\\d+(?:[\\.,]\\d+)?\\s*m(?:²|2)\\s*$"),
        QRegularExpression::CaseInsensitiveOption));
    return result.trimmed();
}

bool RoomDetector::isLikelyRoomLabel(const QString &text)
{
    const QString clean = cleanRoomLabel(text);
    if (clean.isEmpty() || clean.size() > 48) return false;
    const QString value = folded(clean);
    static const QRegularExpression roomPattern(
        QStringLiteral(
            "^(?:"
            "COZINHA|COZ\\.?|COPA(?: COZINHA)?|SALA(?: DE (?:ESTAR|JANTAR|TV|JOGOS))?|"
            "QUARTO(?: [A-Z0-9]+)?|DORMITORIO(?: [A-Z0-9]+)?|DORM\\.?(?: [A-Z0-9]+)?|"
            "BANHO(?: [A-Z0-9]+)?|BANHEIRO(?: [A-Z0-9]+)?|LAVABO|BWC|WC|"
            "AREA DE SERVICO|SERVICO|LAVANDERIA|AREA GOURMET|ESPACO GOURMET|"
            "VARANDA|SACADA|TERRACO|CORREDOR|CIRCULACAO(?: INTIMA)?|HALL|"
            "GARAGEM|ESCRITORIO|DESPENSA|DEPOSITO|CLOSET|"
            "SUITE(?: [A-Z0-9]+)?|REFEITORIO"
            ")$"));
    return roomPattern.match(value).hasMatch();
}

QList<RoomLabelCandidate> RoomDetector::findCandidates(
    const QList<DrawingTextLabel> &labels,
    const QStringList &additionalRoomNames)
{
    QList<RoomLabelCandidate> result;
    for (const DrawingTextLabel &label : labels) {
        if (generatedLayer(label.layer)) continue;
        bool recognized = isLikelyRoomLabel(label.text);
        if (!recognized) {
            const QString value = folded(cleanRoomLabel(label.text));
            for (const QString &additional : additionalRoomNames) {
                if (value == folded(cleanRoomLabel(additional))) {
                    recognized = true;
                    break;
                }
            }
        }
        if (!recognized) continue;
        RoomLabelCandidate candidate;
        candidate.room = cleanRoomLabel(label.text);
        candidate.sourceText = label.text;
        candidate.layer = label.layer;
        candidate.x = label.x;
        candidate.y = label.y;
        result.append(candidate);
    }
    std::sort(result.begin(), result.end(),
              [](const RoomLabelCandidate &left,
                 const RoomLabelCandidate &right) {
        if (left.room.compare(right.room, Qt::CaseInsensitive) != 0) {
            return left.room.compare(right.room, Qt::CaseInsensitive) < 0;
        }
        if (left.x != right.x) return left.x < right.x;
        return left.y < right.y;
    });
    return result;
}

RoomDetectionResult RoomDetector::analyze(
    const QList<ElectricalPoint> &points,
    const QList<DrawingTextLabel> &labels,
    const RoomDetectionRules &rules)
{
    RoomDetectionResult result;
    result.candidates = findCandidates(labels, rules.additionalRoomNames);

    const double maximum = std::max(0.0, rules.maximumDistance);
    for (const ElectricalPoint &point : points) {
        if (point.deleted) continue;
        if (rules.onlyUnassignedPoints && !point.room.trimmed().isEmpty()) {
            ++result.ignoredAssignedPointCount;
            continue;
        }
        ++result.eligiblePointCount;

        RoomDetectionAssignment assignment;
        assignment.pointId = point.id;
        assignment.pointDescription = pointLabel(point);
        assignment.pointType = point.type;
        assignment.currentRoom = point.room.trimmed();

        int nearestIndex = -1;
        int secondIndex = -1;
        double nearestDistance = std::numeric_limits<double>::max();
        double secondDistance = std::numeric_limits<double>::max();
        for (int index = 0; index < result.candidates.size(); ++index) {
            const RoomLabelCandidate &candidate = result.candidates.at(index);
            const double distance = std::hypot(point.x - candidate.x,
                                               point.y - candidate.y);
            if (distance < nearestDistance) {
                secondDistance = nearestDistance;
                secondIndex = nearestIndex;
                nearestDistance = distance;
                nearestIndex = index;
            } else if (distance < secondDistance) {
                secondDistance = distance;
                secondIndex = index;
            }
        }

        if (nearestIndex < 0 || nearestDistance > maximum) {
            assignment.distance = nearestIndex < 0 ? 0.0 : nearestDistance;
            assignment.status = result.candidates.isEmpty()
                ? QStringLiteral("Nenhum texto de ambiente reconhecido")
                : QStringLiteral("Fora da distância máxima");
            ++result.unmatchedPointCount;
            result.assignments.append(assignment);
            continue;
        }

        RoomLabelCandidate &candidate = result.candidates[nearestIndex];
        assignment.suggestedRoom = candidate.room;
        assignment.sourceLayer = candidate.layer;
        assignment.distance = nearestDistance;
        assignment.hasSuggestion = true;
        const bool differentSecondRoom = secondIndex >= 0 &&
            result.candidates.at(secondIndex).room.compare(
                candidate.room, Qt::CaseInsensitive) != 0;
        const bool ambiguous = differentSecondRoom &&
            secondDistance <= nearestDistance + maximum * 0.10;
        if (ambiguous) {
            assignment.status = QStringLiteral("Revisar: dois ambientes próximos");
            assignment.recommended = false;
            ++result.ambiguousPointCount;
        } else if (nearestDistance <= maximum / 3.0) {
            assignment.status = QStringLiteral("Alta confiança");
            assignment.recommended = true;
            ++result.recommendedPointCount;
            ++candidate.suggestedPointCount;
        } else if (nearestDistance <= maximum * 2.0 / 3.0) {
            assignment.status = QStringLiteral("Confiança média");
            assignment.recommended = true;
            ++result.recommendedPointCount;
            ++candidate.suggestedPointCount;
        } else {
            assignment.status = QStringLiteral("Próximo do limite");
            assignment.recommended = true;
            ++result.recommendedPointCount;
            ++candidate.suggestedPointCount;
        }
        result.assignments.append(assignment);
    }
    return result;
}

QString RoomDetector::buildCsv(const RoomDetectionResult &result,
                               const RoomDetectionRules &rules)
{
    QString output;
    output += QStringLiteral("DETECÇÃO DE AMBIENTES NA PLANTA\r\n");
    output += QStringLiteral("Distância máxima;Somente pontos sem ambiente;Nomes adicionais;Textos reconhecidos;Pontos elegíveis;Recomendados;Ambíguos;Sem correspondência\r\n");
    output += QStringLiteral("%1;%2;%3;%4;%5;%6;%7;%8\r\n\r\n")
                  .arg(rules.maximumDistance, 0, 'f', 3)
                  .arg(rules.onlyUnassignedPoints
                           ? QStringLiteral("Sim") : QStringLiteral("Não"))
                  .arg(csvField(rules.additionalRoomNames.join(QStringLiteral(", "))))
                  .arg(result.candidates.size())
                  .arg(result.eligiblePointCount)
                  .arg(result.recommendedPointCount)
                  .arg(result.ambiguousPointCount)
                  .arg(result.unmatchedPointCount);
    output += QStringLiteral("TEXTOS DE AMBIENTE\r\n");
    output += QStringLiteral("Ambiente;Texto original;Camada;X;Y;Pontos recomendados\r\n");
    for (const RoomLabelCandidate &candidate : result.candidates) {
        output += QStringLiteral("%1;%2;%3;%4;%5;%6\r\n")
                      .arg(csvField(candidate.room),
                           csvField(candidate.sourceText),
                           csvField(candidate.layer))
                      .arg(candidate.x, 0, 'f', 3)
                      .arg(candidate.y, 0, 'f', 3)
                      .arg(candidate.suggestedPointCount);
    }
    output += QStringLiteral("\r\nPONTOS\r\n");
    output += QStringLiteral("Ponto;Tipo;Ambiente atual;Ambiente sugerido;Distância;Camada do texto;Recomendado;Situação;ID\r\n");
    for (const RoomDetectionAssignment &assignment : result.assignments) {
        output += QStringLiteral("%1;%2;%3;%4;%5;%6;%7;%8;%9\r\n")
                      .arg(csvField(assignment.pointDescription),
                           csvField(ElectricalModel::typeLabel(assignment.pointType)),
                           csvField(assignment.currentRoom),
                           csvField(assignment.suggestedRoom))
                      .arg(assignment.distance, 0, 'f', 3)
                      .arg(csvField(assignment.sourceLayer),
                           csvField(assignment.recommended
                                        ? QStringLiteral("Sim") : QStringLiteral("Não")),
                           csvField(assignment.status),
                           csvField(assignment.pointId));
    }
    return output;
}
