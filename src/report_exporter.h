#ifndef REPORT_EXPORTER_H
#define REPORT_EXPORTER_H

#include "electrical_model.h"
#include "project_validator.h"

#include <QString>

namespace ReportExporter {

QString buildCsv(const QList<ElectricalPoint> &points,
                 const QList<CircuitSummary> &circuits,
                 const QList<ManualRoute> &routes,
                 const QList<BoardConfig> &boards,
                 const ProjectValidationResult &validation);

} // namespace ReportExporter

#endif // REPORT_EXPORTER_H
