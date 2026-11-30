#ifndef PROJECT_VALIDATOR_H
#define PROJECT_VALIDATOR_H

#include "electrical_model.h"

#include <QList>
#include <QString>

enum class ProjectIssueSeverity {
    Error,
    Warning,
    Information
};

struct ProjectIssue {
    ProjectIssueSeverity severity {ProjectIssueSeverity::Information};
    QString code;
    QString circuit;
    QString group;
    QString message;
};

struct ProjectValidationResult {
    QList<ProjectIssue> issues;
    int errorCount {0};
    int warningCount {0};
    int informationCount {0};

    bool hasErrors() const { return errorCount > 0; }
};

namespace ProjectValidator {

QList<ProjectIssue> validateCommandGroups(const QList<ElectricalPoint> &points);

ProjectValidationResult validate(const QList<ElectricalPoint> &points,
                                 const QList<CircuitConfig> &circuits,
                                 const QList<ManualRoute> &routes,
                                 const BoardConfig &board,
                                 const DiagramConfig &diagram,
                                 bool hasBoard,
                                 bool hasDiagram,
                                 const QList<BoardConfig> &boards = {});

QString severityLabel(ProjectIssueSeverity severity);

} // namespace ProjectValidator

#endif // PROJECT_VALIDATOR_H
