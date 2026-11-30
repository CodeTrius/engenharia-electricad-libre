#ifndef ELECTRICAD_PLUGIN_H
#define ELECTRICAD_PLUGIN_H

#include "qc_plugininterface.h"

class ElectricadPlugin final : public QObject, QC_PluginInterface
{
    Q_OBJECT
    Q_INTERFACES(QC_PluginInterface)
    Q_PLUGIN_METADATA(IID LC_DocumentInterface_iid FILE "electricad.json")

public:
    QString name() const Q_DECL_OVERRIDE;
    PluginCapabilities getCapabilities() const Q_DECL_OVERRIDE;
    void execComm(Document_Interface *document,
                  QWidget *parent,
                  QString command) Q_DECL_OVERRIDE;

private:
    void openDashboard(Document_Interface *document, QWidget *parent);
    void checkProject(Document_Interface *document, QWidget *parent);
    void checkRooms(Document_Interface *document, QWidget *parent);
    void planCircuits(Document_Interface *document, QWidget *parent);
    void insertPoint(Document_Interface *document,
                     QWidget *parent,
                     const QString &initialType = QString());
    void copyPoint(Document_Interface *document, QWidget *parent);
    void editPoint(Document_Interface *document, QWidget *parent);
    void assignRoom(Document_Interface *document, QWidget *parent);
    void detectRooms(Document_Interface *document, QWidget *parent);
    void assignRoomsByContour(Document_Interface *document, QWidget *parent);
    void createRoomContour(Document_Interface *document, QWidget *parent);
    void deleteRoomContour(Document_Interface *document, QWidget *parent);
    void measureRooms(Document_Interface *document, QWidget *parent);
    void generateRoomAnnotations(Document_Interface *document, QWidget *parent);
    void movePoint(Document_Interface *document, QWidget *parent);
    void rotatePoint(Document_Interface *document, QWidget *parent);
    void removePoint(Document_Interface *document, QWidget *parent);
    void traceRoute(Document_Interface *document, QWidget *parent);
    void removeRoute(Document_Interface *document, QWidget *parent);
    void configureCircuit(Document_Interface *document, QWidget *parent);
    void assignCircuit(Document_Interface *document, QWidget *parent);
    void configureBoard(Document_Interface *document, QWidget *parent);
    void generateLegend(Document_Interface *document, QWidget *parent);
    void exportReport(Document_Interface *document, QWidget *parent);
    void exportMaterials(Document_Interface *document, QWidget *parent);
    void analyzeVoltageDrop(Document_Interface *document, QWidget *parent);
    void analyzeDemand(Document_Interface *document, QWidget *parent);
    void sizeCircuits(Document_Interface *document, QWidget *parent);
    void sizeConduits(Document_Interface *document, QWidget *parent);
    void sizeFeeder(Document_Interface *document, QWidget *parent);
    void sizeServiceEntrance(Document_Interface *document, QWidget *parent);
    void checkProtectionDevices(Document_Interface *document, QWidget *parent);
    void analyzeShortCircuit(Document_Interface *document, QWidget *parent);
    void insertSheet(Document_Interface *document, QWidget *parent);
    void generateMemorial(Document_Interface *document, QWidget *parent);
    void generatePanel(Document_Interface *document, QWidget *parent);
    void generateDiagram(Document_Interface *document, QWidget *parent);
    void refreshDiagramIfPresent(Document_Interface *document);
};

#endif // ELECTRICAD_PLUGIN_H

