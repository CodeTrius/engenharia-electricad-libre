#include "dialogs.h"

#include <QAbstractItemView>
#include <QGridLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QCheckBox>
#include <QCommandLinkButton>
#include <QFrame>
#include <QListWidget>
#include <QProgressBar>
#include <QScrollArea>
#include <QStackedWidget>
#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSpinBox>
#include <QSet>
#include <QVBoxLayout>

#include <algorithm>

namespace {

QSettings settings()
{
    return QSettings(QSettings::IniFormat,
                     QSettings::UserScope,
                     QStringLiteral("LibreCAD"),
                     QStringLiteral("electricad_plugin"));
}

void addHelpText(QVBoxLayout *layout, const QString &text)
{
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    label->setStyleSheet(QStringLiteral(
        "QLabel { color: palette(mid); padding: 6px 2px; }"));
    layout->addWidget(label);
}

QList<CircuitConfig> newestCircuits(const QList<CircuitConfig> &circuits)
{
    QMap<QString, CircuitConfig> newest;
    for (const CircuitConfig &circuit : circuits) {
        const auto current = newest.constFind(circuit.id);
        if (current == newest.constEnd() || current->revision <= circuit.revision) {
            newest.insert(circuit.id, circuit);
        }
    }
    return newest.values();
}

int circuitNumber(const QString &id)
{
    static const QRegularExpression expression(QStringLiteral("^C(\\d+)$"));
    const auto match = expression.match(id.toUpper());
    return match.hasMatch() ? match.captured(1).toInt() : 1000000;
}

QStringList circuitChoices(const QList<CircuitConfig> &circuits,
                           const QStringList &usedIds)
{
    QSet<QString> unique;
    int largestNumber = 0;

    for (const CircuitConfig &circuit : circuits) {
        const QString id = circuit.id.trimmed().toUpper();
        if (id.isEmpty()) continue;
        unique.insert(id);
        const int number = circuitNumber(id);
        if (number < 1000000) largestNumber = std::max(largestNumber, number);
    }
    for (const QString &used : usedIds) {
        const QString id = used.trimmed().toUpper();
        if (id.isEmpty()) continue;
        unique.insert(id);
        const int number = circuitNumber(id);
        if (number < 1000000) largestNumber = std::max(largestNumber, number);
    }

    const int suggestedLast = std::max(1, largestNumber + 1);
    for (int number = 1; number <= suggestedLast; ++number) {
        unique.insert(QStringLiteral("C%1").arg(number));
    }

    QStringList result = unique.values();
    std::sort(result.begin(), result.end(),
              [](const QString &left, const QString &right) {
                  const int leftNumber = circuitNumber(left);
                  const int rightNumber = circuitNumber(right);
                  if (leftNumber != rightNumber) return leftNumber < rightNumber;
                  return left < right;
              });
    return result;
}

// Circuitos que já existem no projeto, configurados ou usados por pontos.
// Com esse nome, um número puro não ganha o C na frente.
QStringList existingCircuitIds(const QList<CircuitConfig> &circuits,
                               const QStringList &usedIds)
{
    QStringList result;
    const auto add = [&result](const QString &value) {
        const QString id = value.trimmed().toUpper();
        if (!id.isEmpty() && !result.contains(id)) result.append(id);
    };
    for (const CircuitConfig &circuit : circuits) add(circuit.id);
    for (const QString &used : usedIds) add(used);
    return result;
}

QString phaseText(int phases)
{
    if (phases == 1) return QStringLiteral("1F");
    if (phases == 2) return QStringLiteral("2F");
    if (phases == 3) return QStringLiteral("3F");
    return QStringLiteral("?F");
}

CircuitSummary summaryFor(const CircuitConfig &config)
{
    CircuitSummary summary;
    summary.id = config.id;
    summary.description = config.description;
    summary.voltage = config.voltage;
    summary.phases = config.phases;
    summary.powerFactor = config.powerFactor;
    summary.efficiency = config.efficiency;
    summary.automaticConductors = config.automaticConductors;
    summary.neutralRequired = config.neutralRequired;
    summary.protectiveEarth = config.protectiveEarth;
    summary.breakerAmps = config.breakerAmps;
    summary.cableSquareMm = config.cableSquareMm;
    summary.conductors = config.conductors;
    summary.configured = true;
    return summary;
}

} // namespace

PointDialog::PointDialog(const QList<CircuitConfig> &circuits,
                         const QStringList &circuitIds,
                         QWidget *parent)
    : QDialog(parent),
      m_circuits(newestCircuits(circuits)),
      m_existingCircuitIds(existingCircuitIds(circuits, circuitIds))
{
    setWindowTitle(QStringLiteral("Inserir ponto elétrico"));
    setMinimumWidth(520);

    QSettings state = settings();
    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto *pointGroup = new QGroupBox(QStringLiteral("Ponto e símbolo"), this);
    auto *pointForm = new QFormLayout(pointGroup);
    pointForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_type = new QComboBox(this);
    m_type->addItem(QStringLiteral("Tomada de uso geral"), QStringLiteral("TUG"));
    m_type->addItem(QStringLiteral("Ponto de iluminação"), QStringLiteral("LUZ"));
    m_type->addItem(QStringLiteral("Interruptor"), QStringLiteral("INT"));
    m_type->addItem(QStringLiteral("Caixa de passagem"), QStringLiteral("CX"));
    m_type->addItem(QStringLiteral("Equipamento / carga específica"), QStringLiteral("EQUIP"));
    const int savedType = m_type->findData(
        state.value(QStringLiteral("point/type"), QStringLiteral("TUG")));
    if (savedType >= 0) m_type->setCurrentIndex(savedType);

    m_variant = new QComboBox(this);
    m_description = new QLineEdit(
        state.value(QStringLiteral("point/description/%1")
                        .arg(m_type->currentData().toString())).toString(),
        this);
    m_room = new QLineEdit(
        state.value(QStringLiteral("point/room")).toString(), this);
    m_room->setPlaceholderText(QStringLiteral("Ex.: Cozinha, Banho 1 ou Banho 2"));

    pointForm->addRow(QStringLiteral("Tipo:"), m_type);
    pointForm->addRow(QStringLiteral("Símbolo:"), m_variant);
    pointForm->addRow(QStringLiteral("Descrição:"), m_description);
    pointForm->addRow(QStringLiteral("Ambiente:"), m_room);
    root->addWidget(pointGroup);

    auto *circuitGroup = new QGroupBox(QStringLiteral("Circuito e comando"), this);
    auto *circuitForm = new QFormLayout(circuitGroup);
    circuitForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_circuit = new QComboBox(this);
    m_circuit->setEditable(true);
    m_circuit->addItems(circuitChoices(m_circuits, circuitIds));
    const QString savedCircuit =
        state.value(QStringLiteral("point/circuit"), QStringLiteral("C1"))
            .toString().trimmed().toUpper();
    if (m_circuit->findText(savedCircuit) < 0) m_circuit->addItem(savedCircuit);
    m_circuit->setCurrentText(savedCircuit);

    m_circuitSummary = new QLabel(this);
    m_circuitSummary->setWordWrap(true);
    m_circuitSummary->setMinimumHeight(42);

    m_controlGroup = new QLineEdit(
        state.value(QStringLiteral("point/controlGroup"), QStringLiteral("S1"))
            .toString(), this);
    m_controlGroup->setPlaceholderText(QStringLiteral("Ex.: S1"));

    circuitForm->addRow(QStringLiteral("Circuito:"), m_circuit);
    circuitForm->addRow(QStringLiteral("Configuração:"), m_circuitSummary);
    circuitForm->addRow(QStringLiteral("Grupo de comando:"), m_controlGroup);
    root->addWidget(circuitGroup);

    auto *loadGroup = new QGroupBox(QStringLiteral("Carga e desenho"), this);
    auto *loadForm = new QFormLayout(loadGroup);

    m_power = new QDoubleSpinBox(this);
    m_power->setRange(0.0, 10000000.0);
    m_power->setDecimals(1);
    m_power->setSuffix(QStringLiteral(" W"));
    m_previousPower =
        state.value(QStringLiteral("point/powerWatts"), 100.0).toDouble();
    m_power->setValue(m_previousPower);

    m_symbolSize = new QDoubleSpinBox(this);
    m_symbolSize->setRange(0.001, 100000.0);
    m_symbolSize->setDecimals(3);
    m_symbolSize->setValue(
        state.value(QStringLiteral("drawing/symbolSize"), 0.20).toDouble());

    loadForm->addRow(QStringLiteral("Potência do ponto:"), m_power);
    loadForm->addRow(QStringLiteral("Escala do símbolo:"), m_symbolSize);
    root->addWidget(loadGroup);

    addHelpText(root, QStringLiteral(
        "Use o mesmo grupo, como S1, no interruptor e nas luminárias comandadas. "
        "Para comando paralelo, use exatamente dois interruptores paralelos; os "
        "intermediários devem ter o mesmo grupo. A caixa de passagem é um nó "
        "técnico sem carga e deve usar o circuito que distribui. O circuito pode "
        "ser escolhido na lista ou digitado para criar o próximo."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Posicionar"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    connect(m_type, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { updateTypeFields(); });
    connect(m_variant, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { updateControlGroupHint(); });
    connect(m_circuit, &QComboBox::currentTextChanged,
            this, [this](const QString &) { updateCircuitSummary(); });

    updateTypeFields();
    updateCircuitSummary();
}

void PointDialog::updateTypeFields()
{
    const QString type = pointType();
    const QString key = QStringLiteral("point/variant/%1").arg(type);
    const QString savedVariant =
        settings().value(key, ElectricalModel::defaultSymbolVariant(type)).toString();

    m_variant->clear();
    if (type == QStringLiteral("TUG")) {
        m_variant->addItem(QStringLiteral("Tomada baixa — 0,30 m"), QStringLiteral("TUG_BAIXA"));
        m_variant->addItem(QStringLiteral("Tomada média — 1,30 m"), QStringLiteral("TUG_MEDIA"));
        m_variant->addItem(QStringLiteral("Tomada alta — 2,00 m"), QStringLiteral("TUG_ALTA"));
        m_variant->addItem(QStringLiteral("Tomada no piso"), QStringLiteral("TUG_PISO"));
        m_description->setPlaceholderText(QStringLiteral("Ex.: Tomada da bancada"));
    } else if (type == QStringLiteral("LUZ")) {
        m_variant->addItem(QStringLiteral("Ponto de luz no teto"), QStringLiteral("LUZ_TETO"));
        m_variant->addItem(QStringLiteral("Arandela / ponto na parede"), QStringLiteral("LUZ_PAREDE"));
        m_variant->addItem(QStringLiteral("Luminária linear"), QStringLiteral("LUZ_LINEAR"));
        m_description->setPlaceholderText(QStringLiteral("Ex.: Luminária da cozinha"));
    } else if (type == QStringLiteral("INT")) {
        m_variant->addItem(QStringLiteral("Interruptor de 1 seção — clássico NBR 5444"), QStringLiteral("INT_SIMPLES"));
        m_variant->addItem(QStringLiteral("Interruptor de 2 seções — clássico NBR 5444"), QStringLiteral("INT_DUPLO"));
        m_variant->addItem(QStringLiteral("Interruptor de 3 seções — clássico NBR 5444"), QStringLiteral("INT_TRIPLO"));
        m_variant->addItem(QStringLiteral("Interruptor paralelo / three-way — clássico NBR 5444"), QStringLiteral("INT_PARALELO"));
        m_variant->addItem(QStringLiteral("Interruptor intermediário / four-way — clássico NBR 5444"), QStringLiteral("INT_INTERMEDIARIO"));
        m_description->setPlaceholderText(QStringLiteral("Ex.: Interruptor da iluminação"));
    } else if (type == QStringLiteral("CX")) {
        m_variant->addItem(QStringLiteral("Caixa de passagem do circuito"),
                           QStringLiteral("CX_PASSAGEM"));
        m_description->setPlaceholderText(QStringLiteral("Ex.: Caixa da cozinha"));
    } else {
        m_variant->addItem(QStringLiteral("Carga específica / TUE"), QStringLiteral("EQUIP_TUE"));
        m_variant->addItem(QStringLiteral("Chuveiro"), QStringLiteral("EQUIP_CHUVEIRO"));
        m_variant->addItem(QStringLiteral("Ar-condicionado"), QStringLiteral("EQUIP_AR"));
        m_variant->addItem(QStringLiteral("Motor"), QStringLiteral("EQUIP_MOTOR"));
        m_description->setPlaceholderText(QStringLiteral("Ex.: Forno elétrico"));
    }

    int variantIndex = m_variant->findData(savedVariant);
    if (variantIndex < 0) variantIndex = 0;
    m_variant->setCurrentIndex(variantIndex);

    const bool hasCommand =
        type == QStringLiteral("LUZ") || type == QStringLiteral("INT");
    m_controlGroup->setEnabled(hasCommand);
    updateControlGroupHint();

    m_power->setSuffix(type == QStringLiteral("TUG")
                           ? QStringLiteral(" VA")
                           : QStringLiteral(" W"));

    const bool hasLoad =
        type != QStringLiteral("INT") && type != QStringLiteral("CX");
    if (!hasLoad) {
        if (m_power->isEnabled()) m_previousPower = m_power->value();
        m_power->setValue(0.0);
        m_power->setEnabled(false);
    } else {
        if (!m_power->isEnabled()) m_power->setValue(m_previousPower);
        m_power->setEnabled(true);
    }
}

void PointDialog::updateControlGroupHint()
{
    if (pointType() != QStringLiteral("INT")) {
        m_controlGroup->setPlaceholderText(QStringLiteral("Ex.: S1"));
        m_controlGroup->setToolTip(QString());
        return;
    }

    const QString variant = symbolVariant();
    if (variant == QStringLiteral("INT_DUPLO")) {
        m_controlGroup->setPlaceholderText(QStringLiteral("Ex.: S1,S2"));
        m_controlGroup->setToolTip(
            QStringLiteral("Informe dois grupos separados por vírgula, um para cada seção."));
    } else if (variant == QStringLiteral("INT_TRIPLO")) {
        m_controlGroup->setPlaceholderText(QStringLiteral("Ex.: S1,S2,S3"));
        m_controlGroup->setToolTip(
            QStringLiteral("Informe três grupos separados por vírgula, um para cada seção."));
    } else {
        m_controlGroup->setPlaceholderText(QStringLiteral("Ex.: S1"));
        m_controlGroup->setToolTip(
            QStringLiteral("Use o mesmo grupo na luminária comandada."));
    }
}
void PointDialog::updateCircuitSummary()
{
    const QString id = circuitId();
    for (const CircuitConfig &config : m_circuits) {
        if (config.id.compare(id, Qt::CaseInsensitive) != 0) continue;
        const CircuitSummary summary = summaryFor(config);
        QString description = config.description.trimmed();
        if (description.isEmpty()) description = QStringLiteral("sem descrição");
        QString details = QStringLiteral(
            "<b>%1</b> · %2 V · %3 · %4")
                              .arg(description)
                              .arg(config.voltage)
                              .arg(phaseText(config.phases))
                              .arg(ElectricalModel::conductorSet(summary));
        if (config.breakerAmps > 0.0) {
            details += QStringLiteral(" · DJ %1 A").arg(config.breakerAmps);
        }
        if (config.cableSquareMm > 0.0) {
            details += QStringLiteral(" · %1 mm²").arg(config.cableSquareMm);
        }
        m_circuitSummary->setText(details);
        m_circuitSummary->setStyleSheet(QStringLiteral(
            "QLabel { background: #e8f5e9; border: 1px solid #a5d6a7; "
            "border-radius: 4px; padding: 7px; }"));
        return;
    }

    m_circuitSummary->setText(
        QStringLiteral("<b>%1 ainda não está configurado.</b><br>"
                       "Use “Elétrica — Configurar circuitos”.").arg(id));
    m_circuitSummary->setStyleSheet(QStringLiteral(
        "QLabel { background: #fff8e1; border: 1px solid #ffe082; "
        "border-radius: 4px; padding: 7px; }"));
}

QString PointDialog::pointType() const
{
    return m_type->currentData().toString();
}

QString PointDialog::symbolVariant() const
{
    return m_variant->currentData().toString();
}

QString PointDialog::circuitId() const
{
    // Basta o número: 7 vira C7, salvo circuito que já se chame 7.
    return ElectricalModel::normalizedCircuitId(m_circuit->currentText(),
                                                m_existingCircuitIds);
}

QString PointDialog::description() const
{
    return m_description->text().trimmed();
}

QString PointDialog::room() const
{
    return m_room->text().trimmed();
}

QString PointDialog::controlGroup() const
{
    if (pointType() != QStringLiteral("LUZ") &&
        pointType() != QStringLiteral("INT")) {
        return QString();
    }
    return m_controlGroup->text().trimmed().toUpper();
}

double PointDialog::powerWatts() const
{
    return m_power->value();
}

QString PointDialog::powerUnit() const
{
    return pointType() == QStringLiteral("TUG")
               ? QStringLiteral("VA")
               : QStringLiteral("W");
}

double PointDialog::symbolSize() const
{
    return m_symbolSize->value();
}

void PointDialog::setPointType(const QString &type)
{
    const int typeIndex = m_type->findData(type);
    if (typeIndex >= 0) m_type->setCurrentIndex(typeIndex);
}

void PointDialog::setPoint(const ElectricalPoint &point)
{
    // O circuito do ponto editado existe, qualquer que seja o nome: salvar
    // sem mexer nele não pode trocá-lo de circuito.
    const QString currentCircuit = point.circuit.trimmed().toUpper();
    if (!currentCircuit.isEmpty() && !m_existingCircuitIds.contains(currentCircuit)) {
        m_existingCircuitIds.append(currentCircuit);
    }

    const int typeIndex = m_type->findData(point.type);
    if (typeIndex >= 0) m_type->setCurrentIndex(typeIndex);
    updateTypeFields();

    const int variantIndex = m_variant->findData(
        point.symbolVariant.isEmpty()
            ? ElectricalModel::defaultSymbolVariant(point.type)
            : point.symbolVariant);
    if (variantIndex >= 0) m_variant->setCurrentIndex(variantIndex);

    if (m_circuit->findText(point.circuit) < 0) {
        m_circuit->addItem(point.circuit);
    }
    m_circuit->setCurrentText(point.circuit);
    m_description->setText(point.description);
    m_room->setText(point.room);
    m_controlGroup->setText(point.controlGroup);
    m_previousPower = point.powerWatts > 0.0 ? point.powerWatts : m_previousPower;
    if (point.type != QStringLiteral("INT") &&
        point.type != QStringLiteral("CX")) {
        m_power->setValue(point.powerWatts);
    }
    m_symbolSize->setValue(point.symbolSize);
    updateCircuitSummary();
}

void PointDialog::saveDefaults() const
{
    QSettings state = settings();
    state.setValue(QStringLiteral("point/type"), pointType());
    state.setValue(QStringLiteral("point/variant/%1").arg(pointType()),
                   symbolVariant());
    state.setValue(QStringLiteral("point/circuit"), circuitId());
    state.setValue(QStringLiteral("point/description/%1").arg(pointType()),
                   description());
    state.setValue(QStringLiteral("point/room"), room());
    state.setValue(QStringLiteral("point/controlGroup"), controlGroup());
    state.setValue(QStringLiteral("point/powerWatts"),
                   pointType() == QStringLiteral("INT")
                       ? m_previousPower
                       : powerWatts());
    state.setValue(QStringLiteral("drawing/symbolSize"), symbolSize());
}

CircuitDialog::CircuitDialog(const QList<CircuitConfig> &circuits,
                             const QStringList &circuitIds,
                             const QString &initialCircuit,
                             QWidget *parent)
    : QDialog(parent),
      m_circuits(newestCircuits(circuits)),
      m_existingCircuitIds(existingCircuitIds(circuits, circuitIds))
{
    setWindowTitle(QStringLiteral("Configurar circuitos"));
    setMinimumWidth(540);

    QSettings state = settings();
    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto *identityGroup = new QGroupBox(QStringLiteral("Circuito"), this);
    auto *identityForm = new QFormLayout(identityGroup);

    m_id = new QComboBox(this);
    m_id->setEditable(true);
    m_id->addItems(circuitChoices(m_circuits, circuitIds));

    m_description = new QLineEdit(this);
    identityForm->addRow(QStringLiteral("Identificação:"), m_id);
    identityForm->addRow(QStringLiteral("Descrição:"), m_description);
    root->addWidget(identityGroup);

    auto *systemGroup = new QGroupBox(QStringLiteral("Sistema elétrico"), this);
    auto *systemForm = new QFormLayout(systemGroup);

    m_voltage = new QComboBox(this);
    m_voltage->setEditable(true);
    m_voltage->addItems({QStringLiteral("127"), QStringLiteral("220"), QStringLiteral("380")});

    m_phases = new QComboBox(this);
    m_phases->addItem(QStringLiteral("Monofásico — F"), 1);
    m_phases->addItem(QStringLiteral("Bifásico — F+F"), 2);
    m_phases->addItem(QStringLiteral("Trifásico — F+F+F"), 3);

    m_powerFactor = new QDoubleSpinBox(this);
    m_powerFactor->setRange(0.01, 1.00);
    m_powerFactor->setDecimals(2);
    m_powerFactor->setSingleStep(0.01);

    m_efficiency = new QDoubleSpinBox(this);
    m_efficiency->setRange(0.01, 1.00);
    m_efficiency->setDecimals(2);
    m_efficiency->setSingleStep(0.01);

    systemForm->addRow(QStringLiteral("Tensão:"), m_voltage);
    systemForm->addRow(QStringLiteral("Alimentação:"), m_phases);
    systemForm->addRow(QStringLiteral("Fator de potência:"), m_powerFactor);
    systemForm->addRow(QStringLiteral("Rendimento:"), m_efficiency);
    root->addWidget(systemGroup);

    auto *conductorGroup = new QGroupBox(
        QStringLiteral("Condutores, proteção e dimensionamento"), this);
    auto *conductorForm = new QFormLayout(conductorGroup);

    m_automaticConductors = new QCheckBox(
        QStringLiteral("Calcular a partir das fases selecionadas"), this);
    m_neutralRequired = new QCheckBox(QStringLiteral("Incluir neutro (N)"), this);
    m_protectiveEarth = new QCheckBox(
        QStringLiteral("Incluir proteção/terra (T)"), this);

    m_conductors = new QLineEdit(this);
    m_conductors->setPlaceholderText(QStringLiteral("Ex.: F+N+T"));

    m_conductorPreview = new QLabel(this);
    m_conductorPreview->setStyleSheet(QStringLiteral(
        "QLabel { background: #e3f2fd; border: 1px solid #90caf9; "
        "border-radius: 4px; padding: 7px; font-weight: 600; }"));

    m_breaker = new QDoubleSpinBox(this);
    m_breaker->setRange(0.0, 10000.0);
    m_breaker->setDecimals(1);
    m_breaker->setSuffix(QStringLiteral(" A"));
    m_breaker->setSpecialValueText(QStringLiteral("Definir depois"));

    m_cable = new QDoubleSpinBox(this);
    m_cable->setRange(0.0, 1000.0);
    m_cable->setDecimals(2);
    m_cable->setSuffix(QStringLiteral(" mm²"));
    m_cable->setSpecialValueText(QStringLiteral("Definir depois"));

    conductorForm->addRow(QStringLiteral("Modo:"), m_automaticConductors);
    conductorForm->addRow(QStringLiteral("Neutro:"), m_neutralRequired);
    conductorForm->addRow(QStringLiteral("Proteção:"), m_protectiveEarth);
    conductorForm->addRow(QStringLiteral("Composição manual:"), m_conductors);
    conductorForm->addRow(QStringLiteral("Resultado:"), m_conductorPreview);
    conductorForm->addRow(QStringLiteral("Disjuntor:"), m_breaker);
    conductorForm->addRow(QStringLiteral("Seção dos cabos:"), m_cable);
    root->addWidget(conductorGroup);

    addHelpText(root, QStringLiteral(
        "Ao escolher C1, C2 ou outro circuito existente, os valores salvos são "
        "carregados. O próximo número disponível aparece automaticamente. "
        "Circuitos bifásicos são configurados sem neutro."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Salvar circuito"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    connect(m_id, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { loadCircuit(m_id->currentText()); });
    connect(m_id->lineEdit(), &QLineEdit::editingFinished,
            this, [this]() { loadCircuit(m_id->currentText()); });
    connect(m_phases, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) {
                if (!m_loading) {
                    updateNeutralAvailability();
                    updateConductorPreview();
                }
            });
    connect(m_automaticConductors, &QCheckBox::toggled,
            this, [this](bool automatic) {
                m_conductors->setEnabled(!automatic);
                updateConductorPreview();
            });
    connect(m_neutralRequired, &QCheckBox::toggled,
            this, [this](bool) { updateConductorPreview(); });
    connect(m_protectiveEarth, &QCheckBox::toggled,
            this, [this](bool) { updateConductorPreview(); });
    connect(m_conductors, &QLineEdit::textChanged,
            this, [this](const QString &) { updateConductorPreview(); });

    QString selected = initialCircuit.trimmed().toUpper();
    if (selected.isEmpty()) {
        selected = state.value(QStringLiteral("circuit/id"), QStringLiteral("C1"))
                       .toString().trimmed().toUpper();
    }
    if (m_id->findText(selected) < 0) m_id->addItem(selected);
    m_id->setCurrentText(selected);
    loadCircuit(selected);
}

void CircuitDialog::loadCircuit(const QString &id)
{
    m_loading = true;
    // Digitar 7 carrega o C7, se ele já estiver configurado.
    const QString normalized =
        ElectricalModel::normalizedCircuitId(id, m_existingCircuitIds);
    const CircuitConfig *existing = nullptr;
    for (const CircuitConfig &candidate : m_circuits) {
        if (candidate.id.compare(normalized, Qt::CaseInsensitive) == 0) {
            existing = &candidate;
            break;
        }
    }

    if (existing) {
        m_description->setText(existing->description);
        m_voltage->setCurrentText(QString::number(existing->voltage));
        const int phaseIndex = m_phases->findData(existing->phases);
        m_phases->setCurrentIndex(phaseIndex >= 0 ? phaseIndex : 0);
        m_powerFactor->setValue(existing->powerFactor);
        m_efficiency->setValue(existing->efficiency);
        m_automaticConductors->setChecked(existing->automaticConductors);
        m_neutralRequired->setChecked(
            existing->phases == 2 ? false : existing->neutralRequired);
        m_protectiveEarth->setChecked(existing->protectiveEarth);
        m_breaker->setValue(existing->breakerAmps);
        m_cable->setValue(existing->cableSquareMm);
        m_conductors->setText(existing->conductors);
    } else {
        m_description->clear();
        m_voltage->setCurrentText(QStringLiteral("127"));
        m_phases->setCurrentIndex(0);
        m_powerFactor->setValue(1.0);
        m_efficiency->setValue(1.0);
        m_automaticConductors->setChecked(true);
        m_neutralRequired->setChecked(true);
        m_protectiveEarth->setChecked(true);
        m_breaker->setValue(0.0);
        m_cable->setValue(0.0);
        m_conductors->setText(QStringLiteral("F+N+T"));
    }

    m_loading = false;
    m_conductors->setEnabled(!m_automaticConductors->isChecked());
    updateNeutralAvailability();
    updateConductorPreview();
}

void CircuitDialog::updateNeutralAvailability()
{
    const int phases = m_phases->currentData().toInt();
    if (phases == 2) {
        m_neutralRequired->setChecked(false);
        m_neutralRequired->setEnabled(false);
        m_neutralRequired->setToolTip(
            QStringLiteral("Circuito bifásico configurado como F+F, sem neutro."));
    } else {
        m_neutralRequired->setEnabled(true);
        m_neutralRequired->setToolTip(QString());
    }
}

void CircuitDialog::updateConductorPreview()
{
    CircuitSummary summary = summaryFor(circuit());
    const QString regular = ElectricalModel::conductorSet(summary);
    const QString returnSet = ElectricalModel::conductorSet(summary, true);
    m_conductorPreview->setText(
        QStringLiteral("Circuito: %1    |    Interruptor simples: %2")
            .arg(regular, returnSet));
}

CircuitConfig CircuitDialog::circuit() const
{
    CircuitConfig result;
    result.id = ElectricalModel::normalizedCircuitId(m_id->currentText(),
                                                     m_existingCircuitIds);
    result.description = m_description->text().trimmed();
    result.voltage = m_voltage->currentText().toInt();
    result.phases = m_phases->currentData().toInt();
    result.powerFactor = m_powerFactor->value();
    result.efficiency = m_efficiency->value();
    result.automaticConductors = m_automaticConductors->isChecked();
    result.neutralRequired =
        result.phases == 2 ? false : m_neutralRequired->isChecked();
    result.protectiveEarth = m_protectiveEarth->isChecked();
    result.breakerAmps = m_breaker->value();
    result.cableSquareMm = m_cable->value();
    result.conductors = m_conductors->text().trimmed().toUpper();
    return result;
}

void CircuitDialog::saveDefaults() const
{
    const CircuitConfig value = circuit();
    QSettings state = settings();
    state.setValue(QStringLiteral("circuit/id"), value.id);
    state.setValue(QStringLiteral("circuit/description"), value.description);
    state.setValue(QStringLiteral("circuit/voltage"), value.voltage);
    state.setValue(QStringLiteral("circuit/phases"), value.phases);
    state.setValue(QStringLiteral("circuit/powerFactor"), value.powerFactor);
    state.setValue(QStringLiteral("circuit/efficiency"), value.efficiency);
    state.setValue(QStringLiteral("circuit/automaticConductors"),
                   value.automaticConductors);
    state.setValue(QStringLiteral("circuit/neutralRequired"),
                   value.neutralRequired);
    state.setValue(QStringLiteral("circuit/protectiveEarth"),
                   value.protectiveEarth);
    state.setValue(QStringLiteral("circuit/breakerAmps"), value.breakerAmps);
    state.setValue(QStringLiteral("circuit/cableSquareMm"), value.cableSquareMm);
    state.setValue(QStringLiteral("circuit/conductors"), value.conductors);
}

namespace {

QString dashboardNumber(double value, int decimals = 1)
{
    QString result = QString::number(value, 'f', decimals);
    while (result.contains(QLatin1Char('.')) && result.endsWith(QLatin1Char('0'))) {
        result.chop(1);
    }
    if (result.endsWith(QLatin1Char('.'))) result.chop(1);
    return result;
}

QString dashboardSymbolName(const QString &variant)
{
    if (variant == QStringLiteral("TUG_BAIXA")) return QStringLiteral("Tomada baixa");
    if (variant == QStringLiteral("TUG_MEDIA")) return QStringLiteral("Tomada média");
    if (variant == QStringLiteral("TUG_ALTA")) return QStringLiteral("Tomada alta");
    if (variant == QStringLiteral("TUG_PISO")) return QStringLiteral("Tomada no piso");
    if (variant == QStringLiteral("LUZ_TETO")) return QStringLiteral("Luz no teto");
    if (variant == QStringLiteral("LUZ_PAREDE")) return QStringLiteral("Arandela");
    if (variant == QStringLiteral("LUZ_LINEAR")) return QStringLiteral("Luminária linear");
    if (variant == QStringLiteral("INT_SIMPLES")) return QStringLiteral("Interruptor de 1 seção");
    if (variant == QStringLiteral("INT_DUPLO")) return QStringLiteral("Interruptor de 2 seções");
    if (variant == QStringLiteral("INT_TRIPLO")) return QStringLiteral("Interruptor de 3 seções");
    if (variant == QStringLiteral("INT_PARALELO")) return QStringLiteral("Interruptor paralelo");
    if (variant == QStringLiteral("INT_INTERMEDIARIO")) return QStringLiteral("Interruptor intermediário");
    if (variant == QStringLiteral("CX_PASSAGEM")) return QStringLiteral("Caixa de passagem");
    if (variant == QStringLiteral("EQUIP_CHUVEIRO")) return QStringLiteral("Chuveiro");
    if (variant == QStringLiteral("EQUIP_AR")) return QStringLiteral("Ar-condicionado");
    if (variant == QStringLiteral("EQUIP_MOTOR")) return QStringLiteral("Motor");
    return QStringLiteral("Carga específica / TUE");
}

QIcon dashboardSymbolIcon(const QString &variant)
{
    QPixmap pixmap(104, 58);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(QColor(35, 43, 50), 2.0));
    painter.setBrush(Qt::NoBrush);

    const QPointF center(52.0, 29.0);
    if (variant.startsWith(QStringLiteral("TUG_"))) {
        const QPolygonF triangle({QPointF(44.0, 12.0),
                                  QPointF(78.0, 29.0),
                                  QPointF(44.0, 46.0)});
        if (variant == QStringLiteral("TUG_ALTA")) {
            painter.setBrush(QColor(35, 43, 50));
            painter.drawPolygon(triangle);
        } else if (variant == QStringLiteral("TUG_MEDIA")) {
            painter.save();
            painter.setClipRect(QRectF(0.0, 29.0, 104.0, 29.0));
            painter.setBrush(QColor(35, 43, 50));
            painter.drawPolygon(triangle);
            painter.restore();
            painter.setBrush(Qt::NoBrush);
            painter.drawPolygon(triangle);
        } else {
            painter.drawPolygon(triangle);
        }
        if (variant == QStringLiteral("TUG_PISO")) {
            painter.drawRect(QRectF(37.0, 7.0, 48.0, 44.0));
        } else {
            painter.drawRect(QRectF(14.0, 25.0, 8.0, 8.0));
            painter.drawLine(QPointF(22.0, 29.0), QPointF(44.0, 29.0));
        }
    } else if (variant.startsWith(QStringLiteral("LUZ_"))) {
        if (variant == QStringLiteral("LUZ_LINEAR")) {
            painter.drawRect(QRectF(20.0, 20.0, 64.0, 18.0));
            painter.drawLine(QPointF(27.0, 29.0), QPointF(77.0, 29.0));
        } else {
            painter.drawEllipse(center, 18.0, 18.0);
            painter.drawLine(QPointF(40.0, 17.0), QPointF(64.0, 41.0));
            painter.drawLine(QPointF(40.0, 41.0), QPointF(64.0, 17.0));
            if (variant == QStringLiteral("LUZ_PAREDE")) {
                painter.drawLine(QPointF(30.0, 49.0), QPointF(74.0, 49.0));
            }
        }
    } else if (variant.startsWith(QStringLiteral("INT_"))) {
        const qreal switchRadius = 10.0;
        if (variant == QStringLiteral("INT_PARALELO") ||
            variant == QStringLiteral("INT_INTERMEDIARIO")) {
            QPainterPath clip;
            clip.addEllipse(center, switchRadius, switchRadius);
            painter.save();
            painter.setClipPath(clip);
            const qreal firstY = variant == QStringLiteral("INT_INTERMEDIARIO")
                ? center.y() : center.y() - switchRadius;
            for (qreal y = firstY; y <= center.y() + switchRadius; y += 2.0) {
                painter.drawLine(QPointF(center.x() - switchRadius, y),
                                 QPointF(center.x() + switchRadius, y));
            }
            painter.restore();
        }

        painter.drawEllipse(center, switchRadius, switchRadius);
        if (variant == QStringLiteral("INT_DUPLO")) {
            painter.drawLine(QPointF(center.x(), center.y() - switchRadius),
                             QPointF(center.x(), center.y() + switchRadius));
        } else if (variant == QStringLiteral("INT_TRIPLO")) {
            painter.drawLine(center, QPointF(center.x(), center.y() - switchRadius));
            painter.drawLine(center, QPointF(center.x() - 8.66, center.y() + 5.0));
            painter.drawLine(center, QPointF(center.x() + 8.66, center.y() + 5.0));
        } else if (variant == QStringLiteral("INT_INTERMEDIARIO")) {
            painter.drawLine(QPointF(center.x() - switchRadius, center.y()),
                             QPointF(center.x() + switchRadius, center.y()));
        }
    } else if (variant == QStringLiteral("CX_PASSAGEM")) {
        painter.drawRect(QRectF(32.0, 9.0, 40.0, 40.0));
        painter.drawLine(QPointF(32.0, 9.0), QPointF(72.0, 49.0));
        painter.drawLine(QPointF(32.0, 49.0), QPointF(72.0, 9.0));
        painter.setBrush(QColor(255, 255, 255));
        painter.drawRect(QRectF(43.0, 20.0, 18.0, 18.0));
        painter.drawText(QRectF(43.0, 20.0, 18.0, 18.0),
                         Qt::AlignCenter, QStringLiteral("CP"));
    } else {
        painter.drawRect(QRectF(32.0, 9.0, 40.0, 40.0));
        QString code = QStringLiteral("E");
        if (variant == QStringLiteral("EQUIP_CHUVEIRO")) code = QStringLiteral("CH");
        else if (variant == QStringLiteral("EQUIP_AR")) code = QStringLiteral("AC");
        else if (variant == QStringLiteral("EQUIP_MOTOR")) code = QStringLiteral("M");
        painter.drawText(QRectF(32.0, 9.0, 40.0, 40.0), Qt::AlignCenter, code);
    }
    return QIcon(pixmap);
}

void prepareDashboardTable(QTableWidget *table)
{
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(true);
}

} // namespace

ProjectCheckDialog::ProjectCheckDialog(
    const ProjectValidationResult &validation,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Verificar projeto elétrico"));
    setMinimumSize(820, 500);
    resize(940, 580);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    const QString statusColor = validation.hasErrors()
        ? QStringLiteral("#ffebee") : QStringLiteral("#e8f5e9");
    const QString statusText = validation.hasErrors()
        ? QStringLiteral("Foram encontrados erros de associação que precisam ser corrigidos.")
        : QStringLiteral("Nenhum erro de associação foi encontrado.");

    auto *status = new QLabel(
        QStringLiteral("<div style='font-size:20px; font-weight:700;'>%1</div>"
                       "<div style='margin-top:5px;'>"
                       "Verificação de consistência cadastral e das ligações do desenho."
                       "</div>").arg(statusText),
        this);
    status->setWordWrap(true);
    status->setStyleSheet(QStringLiteral(
        "QLabel { background:%1; border:1px solid #cfd8dc; "
        "border-radius:7px; padding:13px; }").arg(statusColor));
    root->addWidget(status);

    auto *cards = new QGridLayout;
    const auto addCard = [&](int column,
                             const QString &caption,
                             int value,
                             const QString &color) {
        auto *card = new QLabel(
            QStringLiteral("<div style='font-size:11px;'>%1</div>"
                           "<div style='font-size:24px; font-weight:700;'>%2</div>")
                .arg(caption).arg(value),
            this);
        card->setMinimumHeight(66);
        card->setStyleSheet(QStringLiteral(
            "QLabel { background:%1; border:1px solid #cfd8dc; "
            "border-radius:7px; padding:8px 12px; }").arg(color));
        cards->addWidget(card, 0, column);
    };
    addCard(0, QStringLiteral("ERROS"), validation.errorCount,
            QStringLiteral("#ffebee"));
    addCard(1, QStringLiteral("ATENÇÕES"), validation.warningCount,
            QStringLiteral("#fff8e1"));
    addCard(2, QStringLiteral("INFORMAÇÕES"), validation.informationCount,
            QStringLiteral("#eef7ff"));
    root->addLayout(cards);

    auto *table = new QTableWidget(validation.issues.size(), 3, this);
    table->setHorizontalHeaderLabels({QStringLiteral("Nível"),
                                      QStringLiteral("Circuito / grupo"),
                                      QStringLiteral("Verificação")});
    prepareDashboardTable(table);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    for (int row = 0; row < validation.issues.size(); ++row) {
        const ProjectIssue &entry = validation.issues.at(row);
        auto *severity = new QTableWidgetItem(
            ProjectValidator::severityLabel(entry.severity));
        if (entry.severity == ProjectIssueSeverity::Error) {
            severity->setBackground(QColor(255, 235, 238));
        } else if (entry.severity == ProjectIssueSeverity::Warning) {
            severity->setBackground(QColor(255, 248, 225));
        } else {
            severity->setBackground(QColor(238, 247, 255));
        }
        QString location = entry.circuit;
        if (!entry.group.isEmpty()) {
            location += location.isEmpty()
                ? entry.group : QStringLiteral(" / %1").arg(entry.group);
        }
        if (location.isEmpty()) location = QStringLiteral("Projeto");
        table->setItem(row, 0, severity);
        table->setItem(row, 1, new QTableWidgetItem(location));
        table->setItem(row, 2, new QTableWidgetItem(entry.message));
    }
    root->addWidget(table, 1);

    auto *note = new QLabel(
        QStringLiteral("Esta função confere o cadastro e as associações usadas pelo "
                       "ElectriCAD. O dimensionamento e a conformidade normativa "
                       "continuam sob responsabilidade do profissional técnico."),
        this);
    note->setWordWrap(true);
    note->setStyleSheet(QStringLiteral(
        "QLabel { color:palette(mid); padding:3px 1px; }"));
    root->addWidget(note);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Fechar"));
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

VoltageDropSetupDialog::VoltageDropSetupDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Analisar queda de tensão"));
    setMinimumWidth(620);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *title = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Queda de tensão por circuito</span><br>"
                       "<span style='color:#607d8b;'>Estimativa pelo maior percurso entre o QD e as cargas</span>"),
        this);
    root->addWidget(title);

    const QSettings saved = settings();
    auto *form = new QFormLayout;
    m_drawingUnit = new QComboBox(this);
    m_drawingUnit->addItem(QStringLiteral("Metros (1 unidade = 1 m)"), 1.0);
    m_drawingUnit->setItemData(0, QStringLiteral("m"), Qt::UserRole + 1);
    m_drawingUnit->addItem(QStringLiteral("Centímetros (100 unidades = 1 m)"), 0.01);
    m_drawingUnit->setItemData(1, QStringLiteral("cm"), Qt::UserRole + 1);
    m_drawingUnit->addItem(QStringLiteral("Milímetros (1000 unidades = 1 m)"), 0.001);
    m_drawingUnit->setItemData(2, QStringLiteral("mm"), Qt::UserRole + 1);
    const QString savedUnit = saved.value(
        QStringLiteral("materials/drawingUnit"), QStringLiteral("m")).toString();
    for (int index = 0; index < m_drawingUnit->count(); ++index) {
        if (m_drawingUnit->itemData(index, Qt::UserRole + 1).toString() == savedUnit) {
            m_drawingUnit->setCurrentIndex(index);
            break;
        }
    }
    form->addRow(QStringLiteral("Unidade usada na planta:"), m_drawingUnit);

    m_resistivity = new QDoubleSpinBox(this);
    m_resistivity->setRange(0.001, 0.100);
    m_resistivity->setDecimals(5);
    m_resistivity->setSingleStep(0.00010);
    m_resistivity->setValue(saved.value(
        QStringLiteral("voltageDrop/resistivity"), 0.02370).toDouble());
    m_resistivity->setSuffix(QStringLiteral(" Ω·mm²/m"));
    form->addRow(QStringLiteral("Resistividade de cálculo:"), m_resistivity);

    m_reactance = new QDoubleSpinBox(this);
    m_reactance->setRange(0.0, 0.010);
    m_reactance->setDecimals(5);
    m_reactance->setSingleStep(0.00001);
    m_reactance->setValue(saved.value(
        QStringLiteral("voltageDrop/reactance"), 0.0001).toDouble());
    m_reactance->setSuffix(QStringLiteral(" Ω/m"));
    form->addRow(QStringLiteral("Reatância do condutor:"), m_reactance);

    m_limitPercent = new QDoubleSpinBox(this);
    m_limitPercent->setRange(0.10, 20.0);
    m_limitPercent->setDecimals(2);
    m_limitPercent->setSingleStep(0.25);
    m_limitPercent->setValue(saved.value(
        QStringLiteral("voltageDrop/limitPercent"), 4.0).toDouble());
    m_limitPercent->setSuffix(QStringLiteral(" %"));
    form->addRow(QStringLiteral("Limite para comparação:"), m_limitPercent);
    root->addLayout(form);

    addHelpText(root,
                QStringLiteral("O cálculo usa a corrente aparente do circuito, a seção cadastrada e "
                               "uma aproximação resistiva. Para circuitos de uma ou duas fases é usado "
                               "o percurso de ida e volta; para trifásicos equilibrados, √3. O limite "
                               "é um parâmetro de comparação e deve ser confirmado para cada projeto."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Calcular"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

double VoltageDropSetupDialog::drawingUnitToMeters() const
{
    return m_drawingUnit->currentData().toDouble();
}

QString VoltageDropSetupDialog::drawingUnitLabel() const
{
    return m_drawingUnit->currentData(Qt::UserRole + 1).toString();
}

double VoltageDropSetupDialog::resistivity() const
{
    return m_resistivity->value();
}

double VoltageDropSetupDialog::reactanceOhmPerMeter() const
{
    return m_reactance->value();
}

double VoltageDropSetupDialog::limitPercent() const
{
    return m_limitPercent->value();
}

void VoltageDropSetupDialog::saveDefaults() const
{
    QSettings saved = settings();
    saved.setValue(QStringLiteral("materials/drawingUnit"), drawingUnitLabel());
    saved.setValue(QStringLiteral("voltageDrop/resistivity"), resistivity());
    saved.setValue(QStringLiteral("voltageDrop/reactance"), reactanceOhmPerMeter());
    saved.setValue(QStringLiteral("voltageDrop/limitPercent"), limitPercent());
}

VoltageDropResultsDialog::VoltageDropResultsDialog(
    const QList<VoltageDropResult> &results,
    double limitPercent,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Resultado da queda de tensão"));
    setMinimumSize(1050, 500);
    resize(1180, 580);

    int aboveLimit = 0;
    int pending = 0;
    for (const VoltageDropResult &result : results) {
        if (!result.calculated) ++pending;
        else if (!result.withinLimit) ++aboveLimit;
    }

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *summary = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Queda de tensão</span><br>"
                       "%1 circuito(s) • limite informado: %2% • "
                       "%3 acima do limite • %4 pendente(s)")
            .arg(results.size())
            .arg(dashboardNumber(limitPercent))
            .arg(aboveLimit)
            .arg(pending),
        this);
    root->addWidget(summary);

    auto *table = new QTableWidget(results.size(), 13, this);
    table->setHorizontalHeaderLabels({
        QStringLiteral("Circuito"),
        QStringLiteral("Quadro"),
        QStringLiteral("Descrição"),
        QStringLiteral("Percurso"),
        QStringLiteral("Corrente"),
        QStringLiteral("Seção"),
        QStringLiteral("Queda circuito V"),
        QStringLiteral("Queda circuito %"),
        QStringLiteral("Alimentador %"),
        QStringLiteral("Acumulada %"),
        QStringLiteral("Tensão na carga"),
        QStringLiteral("Seção calculada"),
        QStringLiteral("Situação")});
    prepareDashboardTable(table);
    for (int row = 0; row < results.size(); ++row) {
        const VoltageDropResult &result = results.at(row);
        const QString dash = QStringLiteral("—");
        const QStringList values = {
            result.circuit,
            result.boardId.isEmpty() ? dash : result.boardId,
            result.description,
            result.lengthMeters > 0.0
                ? QStringLiteral("%1 m").arg(dashboardNumber(result.lengthMeters)) : dash,
            result.currentAmps > 0.0
                ? QStringLiteral("%1 A").arg(dashboardNumber(result.currentAmps)) : dash,
            result.cableSquareMm > 0.0
                ? QStringLiteral("%1 mm²").arg(dashboardNumber(result.cableSquareMm)) : dash,
            result.calculated
                ? QStringLiteral("%1 V").arg(dashboardNumber(result.voltageDropVolts)) : dash,
            result.calculated
                ? QStringLiteral("%1%").arg(dashboardNumber(result.voltageDropPercent)) : dash,
            result.calculated
                ? QStringLiteral("%1%").arg(dashboardNumber(result.feederDropPercent)) : dash,
            result.calculated
                ? QStringLiteral("%1%").arg(dashboardNumber(result.totalDropPercent)) : dash,
            result.calculated
                ? QStringLiteral("%1 V").arg(dashboardNumber(result.voltageAtLoad)) : dash,
            result.calculated
                ? QStringLiteral("%1 mm²").arg(dashboardNumber(result.minimumSectionSquareMm)) : dash,
            result.status};
        for (int column = 0; column < values.size(); ++column) {
            auto *item = new QTableWidgetItem(values.at(column));
            if (column == 12) {
                item->setBackground(result.calculated
                    ? (result.withinLimit ? QColor(QStringLiteral("#e8f5e9"))
                                          : QColor(QStringLiteral("#ffebee")))
                    : QColor(QStringLiteral("#fff8e1")));
            }
            table->setItem(row, column, item);
        }
    }
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(12, QHeaderView::Stretch);
    root->addWidget(table, 1);

    addHelpText(root,
                QStringLiteral("A seção calculada é o resultado direto para o limite informado; "
                               "ela não é arredondada para bitolas comerciais e não substitui as "
                               "demais verificações de dimensionamento."));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *exportButton = buttons->addButton(
        QStringLiteral("Exportar CSV"), QDialogButtonBox::ActionRole);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Fechar"));
    connect(exportButton, &QPushButton::clicked, this, [this]() {
        m_exportRequested = true;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

bool VoltageDropResultsDialog::exportRequested() const
{
    return m_exportRequested;
}

DemandSetupDialog::DemandSetupDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Demanda e simultaneidade"));
    setMinimumWidth(650);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(10);
    auto *title = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Demanda do quadro</span><br>"
                       "<span style='color:#607d8b;'>Fatores por categoria, correntes por fase e disjuntor geral</span>"),
        this);
    root->addWidget(title);

    const QSettings saved = settings();
    auto *form = new QFormLayout;
    const auto demandField = [this, &saved](const QString &key) {
        auto *field = new QDoubleSpinBox(this);
        field->setRange(0.0, 100.0);
        field->setDecimals(1);
        field->setSingleStep(5.0);
        field->setSuffix(QStringLiteral(" %"));
        field->setValue(saved.value(key, 100.0).toDouble());
        return field;
    };
    m_lighting = demandField(QStringLiteral("demand/lightingPercent"));
    m_generalOutlets = demandField(QStringLiteral("demand/generalOutletPercent"));
    m_showers = demandField(QStringLiteral("demand/showerPercent"));
    m_airConditioning = demandField(QStringLiteral("demand/airConditioningPercent"));
    m_motors = demandField(QStringLiteral("demand/motorPercent"));
    m_otherEquipment = demandField(QStringLiteral("demand/otherEquipmentPercent"));
    form->addRow(QStringLiteral("Iluminação:"), m_lighting);
    form->addRow(QStringLiteral("Tomadas de uso geral:"), m_generalOutlets);
    form->addRow(QStringLiteral("Chuveiros e aquecimento:"), m_showers);
    form->addRow(QStringLiteral("Ar-condicionado:"), m_airConditioning);
    form->addRow(QStringLiteral("Motores:"), m_motors);
    form->addRow(QStringLiteral("Outros equipamentos/TUE:"), m_otherEquipment);

    m_mainMargin = new QDoubleSpinBox(this);
    m_mainMargin->setRange(0.0, 100.0);
    m_mainMargin->setDecimals(1);
    m_mainMargin->setSingleStep(5.0);
    m_mainMargin->setSuffix(QStringLiteral(" %"));
    m_mainMargin->setValue(saved.value(
        QStringLiteral("demand/mainMarginPercent"), 0.0).toDouble());
    form->addRow(QStringLiteral("Margem no disjuntor geral:"), m_mainMargin);

    m_breakers = new QLineEdit(this);
    m_breakers->setText(saved.value(
        QStringLiteral("circuitSizing/breakers"),
        CircuitSizingAnalyzer::defaultBreakerTable()).toString());
    m_breakers->setPlaceholderText(QStringLiteral("6;10;16;20;25;32;..."));
    form->addRow(QStringLiteral("Disjuntores disponíveis (A):"), m_breakers);
    root->addLayout(form);

    addHelpText(root,
                QStringLiteral("Os fatores começam em 100%, sem redução de carga. "
                               "Informe os percentuais adotados para o projeto e para a "
                               "concessionária local. O cálculo distribui os circuitos entre "
                               "as fases e usa a maior corrente de fase para sugerir o disjuntor geral."));
    addHelpText(root,
                QStringLiteral("A sugestão verifica apenas se o disjuntor geral não é inferior "
                               "à corrente demandada com margem. Use Dimensionar alimentador para "
                               "os condutores da entrada; curto-circuito, "
                               "seletividade e demais proteções ainda devem ser conferidos."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Calcular"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

DemandFactors DemandSetupDialog::factors() const
{
    DemandFactors result;
    result.lightingPercent = m_lighting->value();
    result.generalOutletPercent = m_generalOutlets->value();
    result.showerPercent = m_showers->value();
    result.airConditioningPercent = m_airConditioning->value();
    result.motorPercent = m_motors->value();
    result.otherEquipmentPercent = m_otherEquipment->value();
    return result;
}

double DemandSetupDialog::mainMarginPercent() const
{
    return m_mainMargin->value();
}

QString DemandSetupDialog::breakerTable() const
{
    return m_breakers->text().trimmed();
}

void DemandSetupDialog::saveDefaults() const
{
    const DemandFactors values = factors();
    QSettings saved = settings();
    saved.setValue(QStringLiteral("demand/lightingPercent"), values.lightingPercent);
    saved.setValue(QStringLiteral("demand/generalOutletPercent"), values.generalOutletPercent);
    saved.setValue(QStringLiteral("demand/showerPercent"), values.showerPercent);
    saved.setValue(QStringLiteral("demand/airConditioningPercent"), values.airConditioningPercent);
    saved.setValue(QStringLiteral("demand/motorPercent"), values.motorPercent);
    saved.setValue(QStringLiteral("demand/otherEquipmentPercent"), values.otherEquipmentPercent);
    saved.setValue(QStringLiteral("demand/mainMarginPercent"), mainMarginPercent());
    saved.setValue(QStringLiteral("circuitSizing/breakers"), breakerTable());
}

DemandResultsDialog::DemandResultsDialog(const DemandAnalysisResult &result,
                                         QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Demanda do quadro"));
    setMinimumSize(980, 500);
    resize(1120, 590);

    QStringList phaseCurrents;
    for (auto phase = result.phaseCurrentsAmps.constBegin();
         phase != result.phaseCurrentsAmps.constEnd(); ++phase) {
        phaseCurrents << QStringLiteral("%1: %2 A")
                             .arg(phase.key(), dashboardNumber(phase.value()));
    }

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *summary = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Demanda do quadro</span><br>"
                       "Instalada: %1 VA • demanda: %2 VA (%3%)<br>"
                       "Correntes: %4 • disjuntor atual: %5 A • sugerido: %6")
            .arg(dashboardNumber(result.installedApparentPowerVA))
            .arg(dashboardNumber(result.demandedApparentPowerVA))
            .arg(dashboardNumber(result.overallDemandPercent))
            .arg(phaseCurrents.join(QStringLiteral(" | ")))
            .arg(dashboardNumber(result.configuredMainBreakerAmps))
            .arg(result.suggestionAvailable
                     ? QStringLiteral("%1 A").arg(dashboardNumber(result.suggestedMainBreakerAmps))
                     : QStringLiteral("—")),
        this);
    summary->setWordWrap(true);
    root->addWidget(summary);

    auto *status = new QLabel(result.status, this);
    status->setWordWrap(true);
    status->setStyleSheet(result.configuredMainBreakerOk
        ? QStringLiteral("QLabel { background:#e8f5e9; padding:8px; border-radius:4px; }")
        : QStringLiteral("QLabel { background:#fff8e1; padding:8px; border-radius:4px; }"));
    root->addWidget(status);

    auto *table = new QTableWidget(result.circuits.size(), 9, this);
    table->setHorizontalHeaderLabels({QStringLiteral("Circuito"),
                                      QStringLiteral("Descrição"),
                                      QStringLiteral("Fases"),
                                      QStringLiteral("Fase atribuída"),
                                      QStringLiteral("Instalada"),
                                      QStringLiteral("Demanda"),
                                      QStringLiteral("Fator"),
                                      QStringLiteral("Corrente"),
                                      QStringLiteral("Situação")});
    prepareDashboardTable(table);
    for (int row = 0; row < result.circuits.size(); ++row) {
        const CircuitDemandResult &circuit = result.circuits.at(row);
        const QStringList values = {
            circuit.circuit,
            circuit.description,
            circuit.phases > 0 ? QString::number(circuit.phases) : QStringLiteral("—"),
            circuit.phaseAssignment.isEmpty() ? QStringLiteral("—") : circuit.phaseAssignment,
            QStringLiteral("%1 VA").arg(dashboardNumber(circuit.installedApparentPowerVA)),
            QStringLiteral("%1 VA").arg(dashboardNumber(circuit.demandedApparentPowerVA)),
            QStringLiteral("%1%").arg(dashboardNumber(circuit.effectiveDemandPercent)),
            QStringLiteral("%1 A").arg(dashboardNumber(circuit.demandCurrentAmps)),
            circuit.status};
        for (int column = 0; column < values.size(); ++column) {
            table->setItem(row, column, new QTableWidgetItem(values.at(column)));
        }
    }
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(8, QHeaderView::Stretch);
    root->addWidget(table, 1);

    addHelpText(root,
                QStringLiteral("Aplicar grava apenas o disjuntor geral sugerido. "
                               "Os fatores e a memória de cálculo podem ser guardados pelo CSV."));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *applyButton = buttons->addButton(
        QStringLiteral("Aplicar disjuntor geral"), QDialogButtonBox::AcceptRole);
    auto *exportButton = buttons->addButton(
        QStringLiteral("Exportar CSV"), QDialogButtonBox::ActionRole);
    applyButton->setEnabled(result.suggestionAvailable);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Fechar"));
    connect(applyButton, &QPushButton::clicked, this, [this]() {
        m_applyRequested = true;
        accept();
    });
    connect(exportButton, &QPushButton::clicked, this, [this]() {
        m_exportRequested = true;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

bool DemandResultsDialog::exportRequested() const
{
    return m_exportRequested;
}

bool DemandResultsDialog::applyRequested() const
{
    return m_applyRequested;
}

FeederSizingSetupDialog::FeederSizingSetupDialog(
    double storedLengthMeters,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Dimensionar alimentador do quadro"));
    setMinimumWidth(760);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(10);
    auto *title = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Alimentador do quadro</span><br>"
                       "<span style='color:#607d8b;'>Capacidade de corrente e queda de tensão até o QD</span>"),
        this);
    root->addWidget(title);

    const QSettings saved = settings();
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_length = new QDoubleSpinBox(this);
    m_length->setRange(0.10, 100000.0);
    m_length->setDecimals(2);
    m_length->setSingleStep(1.0);
    m_length->setSuffix(QStringLiteral(" m"));
    m_length->setValue(storedLengthMeters > 0.0
        ? storedLengthMeters
        : saved.value(QStringLiteral("feederSizing/lengthMeters"), 10.0).toDouble());
    form->addRow(QStringLiteral("Comprimento até o QD:"), m_length);

    m_resistivity = new QDoubleSpinBox(this);
    m_resistivity->setRange(0.001, 0.100);
    m_resistivity->setDecimals(5);
    m_resistivity->setSingleStep(0.00010);
    m_resistivity->setSuffix(QStringLiteral(" Ω·mm²/m"));
    m_resistivity->setValue(saved.value(
        QStringLiteral("voltageDrop/resistivity"), 0.02370).toDouble());
    form->addRow(QStringLiteral("Resistividade de cálculo:"), m_resistivity);

    m_voltageDropLimit = new QDoubleSpinBox(this);
    m_voltageDropLimit->setRange(0.10, 20.0);
    m_voltageDropLimit->setDecimals(2);
    m_voltageDropLimit->setSingleStep(0.25);
    m_voltageDropLimit->setSuffix(QStringLiteral(" %"));
    m_voltageDropLimit->setValue(saved.value(
        QStringLiteral("feederSizing/voltageDropLimitPercent"), 2.0).toDouble());
    form->addRow(QStringLiteral("Limite de queda no alimentador:"),
                 m_voltageDropLimit);

    m_capacityCorrection = new QDoubleSpinBox(this);
    m_capacityCorrection->setRange(0.10, 2.00);
    m_capacityCorrection->setDecimals(2);
    m_capacityCorrection->setSingleStep(0.05);
    m_capacityCorrection->setValue(saved.value(
        QStringLiteral("circuitSizing/capacityCorrection"), 1.0).toDouble());
    form->addRow(QStringLiteral("Fator de correção da capacidade:"),
                 m_capacityCorrection);

    m_minimumPhaseSection = new QDoubleSpinBox(this);
    m_minimumPhaseSection->setRange(0.5, 500.0);
    m_minimumPhaseSection->setDecimals(2);
    m_minimumPhaseSection->setSuffix(QStringLiteral(" mm²"));
    m_minimumPhaseSection->setValue(saved.value(
        QStringLiteral("feederSizing/minimumPhaseSection"), 6.0).toDouble());
    form->addRow(QStringLiteral("Seção mínima adotada:"),
                 m_minimumPhaseSection);

    m_ampacities = new QLineEdit(this);
    m_ampacities->setText(saved.value(
        QStringLiteral("circuitSizing/ampacities"),
        CircuitSizingAnalyzer::defaultAmpacityTable()).toString());
    m_ampacities->setPlaceholderText(
        QStringLiteral("seção=capacidade; ..."));
    form->addRow(QStringLiteral("Capacidades — seção=ampères:"),
                 m_ampacities);
    root->addLayout(form);

    addHelpText(root,
                QStringLiteral("A corrente vem da análise de demanda e da margem "
                               "informada na etapa anterior. A sugestão exige "
                               "Ib ≤ In ≤ Iz corrigida e respeita o limite de queda."));
    addHelpText(root,
                QStringLiteral("A seção mínima inicial de 6 mm² é apenas um parâmetro "
                               "editável. Confirme o padrão de entrada, o método de "
                               "instalação e as tabelas aplicáveis ao projeto."));
    addHelpText(root,
                QStringLiteral("A sugestão mantém neutro e PE, quando presentes, "
                               "com a mesma seção das fases. Seções reduzidas exigem "
                               "verificação específica pelo responsável técnico."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Calcular"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

double FeederSizingSetupDialog::lengthMeters() const
{
    return m_length->value();
}

double FeederSizingSetupDialog::resistivity() const
{
    return m_resistivity->value();
}

double FeederSizingSetupDialog::voltageDropLimitPercent() const
{
    return m_voltageDropLimit->value();
}

double FeederSizingSetupDialog::capacityCorrectionFactor() const
{
    return m_capacityCorrection->value();
}

double FeederSizingSetupDialog::minimumPhaseSectionSquareMm() const
{
    return m_minimumPhaseSection->value();
}

QString FeederSizingSetupDialog::ampacityTable() const
{
    return m_ampacities->text().trimmed();
}

void FeederSizingSetupDialog::saveDefaults() const
{
    QSettings saved = settings();
    saved.setValue(QStringLiteral("feederSizing/lengthMeters"),
                   lengthMeters());
    saved.setValue(QStringLiteral("voltageDrop/resistivity"),
                   resistivity());
    saved.setValue(QStringLiteral("feederSizing/voltageDropLimitPercent"),
                   voltageDropLimitPercent());
    saved.setValue(QStringLiteral("circuitSizing/capacityCorrection"),
                   capacityCorrectionFactor());
    saved.setValue(QStringLiteral("feederSizing/minimumPhaseSection"),
                   minimumPhaseSectionSquareMm());
    saved.setValue(QStringLiteral("circuitSizing/ampacities"),
                   ampacityTable());
}

FeederSizingResultsDialog::FeederSizingResultsDialog(
    const FeederSizingResult &result,
    const BoardConfig &board,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Dimensionamento do alimentador"));
    setMinimumSize(820, 520);
    resize(920, 580);

    const QString dash = QStringLiteral("—");
    auto value = [&dash](double number, const QString &unit) {
        return number > 0.0
            ? QStringLiteral("%1 %2").arg(dashboardNumber(number), unit)
            : dash;
    };

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *summary = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Alimentador de %1</span><br>"
                       "Demanda: %2 VA • maior corrente de fase: %3 A • "
                       "corrente com margem: %4 A")
            .arg(board.id)
            .arg(dashboardNumber(result.demandedApparentPowerVA))
            .arg(dashboardNumber(result.maximumPhaseCurrentAmps))
            .arg(dashboardNumber(result.requiredCurrentAmps)),
        this);
    summary->setWordWrap(true);
    root->addWidget(summary);

    auto *status = new QLabel(result.status, this);
    status->setWordWrap(true);
    status->setStyleSheet(result.currentConfigurationOk
        ? QStringLiteral("QLabel { background:#e8f5e9; padding:8px; border-radius:4px; }")
        : (result.suggestionAvailable
            ? QStringLiteral("QLabel { background:#fff8e1; padding:8px; border-radius:4px; }")
            : QStringLiteral("QLabel { background:#ffebee; padding:8px; border-radius:4px; }")));
    root->addWidget(status);

    auto *table = new QTableWidget(7, 3, this);
    table->setHorizontalHeaderLabels(
        {QStringLiteral("Item"), QStringLiteral("Atual"),
         QStringLiteral("Sugerido")});
    prepareDashboardTable(table);
    const QList<QStringList> rows = {
        {QStringLiteral("Disjuntor geral"),
         value(result.configuredBreakerAmps, QStringLiteral("A")),
         result.suggestionAvailable
             ? value(result.suggestedBreakerAmps, QStringLiteral("A")) : dash},
        {QStringLiteral("Seção das fases"),
         value(result.configuredPhaseSectionSquareMm, QStringLiteral("mm²")),
         result.suggestionAvailable
             ? value(result.suggestedPhaseSectionSquareMm,
                     QStringLiteral("mm²")) : dash},
        {QStringLiteral("Seção do neutro"),
         board.neutralRequired
             ? value(result.configuredNeutralSectionSquareMm,
                     QStringLiteral("mm²"))
             : QStringLiteral("Não utilizado"),
         board.neutralRequired && result.suggestionAvailable
             ? value(result.suggestedNeutralSectionSquareMm,
                     QStringLiteral("mm²"))
             : QStringLiteral("Não utilizado")},
        {QStringLiteral("Seção do PE"),
         board.protectiveEarth
             ? value(result.configuredProtectiveEarthSectionSquareMm,
                     QStringLiteral("mm²"))
             : QStringLiteral("Não utilizado"),
         board.protectiveEarth && result.suggestionAvailable
             ? value(result.suggestedProtectiveEarthSectionSquareMm,
                     QStringLiteral("mm²"))
             : QStringLiteral("Não utilizado")},
        {QStringLiteral("Capacidade corrigida"),
         value(result.configuredCorrectedAmpacityAmps,
               QStringLiteral("A")),
         result.suggestionAvailable
             ? value(result.suggestedCorrectedAmpacityAmps,
                     QStringLiteral("A")) : dash},
        {QStringLiteral("Queda de tensão"),
         result.configuredPhaseSectionSquareMm > 0.0
             ? value(result.configuredVoltageDropPercent,
                     QStringLiteral("%")) : dash,
         result.suggestionAvailable
             ? value(result.suggestedVoltageDropPercent,
                     QStringLiteral("%")) : dash},
        {QStringLiteral("Comprimento"),
         board.feederLengthMeters > 0.0
             ? value(board.feederLengthMeters, QStringLiteral("m")) : dash,
         value(result.lengthMeters, QStringLiteral("m"))}
    };
    for (int row = 0; row < rows.size(); ++row) {
        for (int column = 0; column < rows.at(row).size(); ++column) {
            table->setItem(row, column,
                           new QTableWidgetItem(rows.at(row).at(column)));
        }
    }
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    root->addWidget(table, 1);

    addHelpText(root,
                QStringLiteral("Aplicar grava o disjuntor, o comprimento e as "
                               "seções sugeridas no quadro. O unifilar, o relatório "
                               "e a lista de materiais passam a usar esses dados."));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *applyButton = buttons->addButton(
        QStringLiteral("Aplicar ao quadro"), QDialogButtonBox::AcceptRole);
    auto *exportButton = buttons->addButton(
        QStringLiteral("Exportar CSV"), QDialogButtonBox::ActionRole);
    applyButton->setEnabled(result.suggestionAvailable);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Fechar"));
    connect(applyButton, &QPushButton::clicked, this, [this]() {
        m_applyRequested = true;
        accept();
    });
    connect(exportButton, &QPushButton::clicked, this, [this]() {
        m_exportRequested = true;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

bool FeederSizingResultsDialog::exportRequested() const
{
    return m_exportRequested;
}

bool FeederSizingResultsDialog::applyRequested() const
{
    return m_applyRequested;
}

ServiceEntranceSetupDialog::ServiceEntranceSetupDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Dimensionar entrada de serviço"));
    setMinimumSize(760, 560);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(10);
    auto *title = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Entrada de serviço</span><br>"
                       "<span style='color:#607d8b;'>Categoria de atendimento e padrão "
                       "de entrada da concessionária</span>"),
        this);
    root->addWidget(title);

    const QSettings saved = settings();
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    // O mesmo campo do memorial: a concessionária é uma só no projeto.
    m_utility = new QLineEdit(
        saved.value(QStringLiteral("memorial/utility")).toString(), this);
    m_utility->setPlaceholderText(QStringLiteral("Nome da concessionária local"));
    form->addRow(QStringLiteral("Concessionária:"), m_utility);
    root->addLayout(form);

    root->addWidget(new QLabel(
        QStringLiteral("Categorias da norma de fornecimento, uma por linha:"), this));
    m_categories = new QPlainTextEdit(this);
    m_categories->setPlainText(saved.value(
        QStringLiteral("entrance/categories"),
        ServiceEntrance::defaultCategoryTable()).toString());
    m_categories->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_categories->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_categories->setMinimumHeight(190);
    root->addWidget(m_categories, 1);

    m_exampleWarning = new QLabel(
        QStringLiteral("A tabela ainda é o exemplo do plugin, sem valor normativo. "
                       "Troque pelas categorias da norma da concessionária e apague "
                       "a linha # EXEMPLO."),
        this);
    m_exampleWarning->setWordWrap(true);
    m_exampleWarning->setStyleSheet(QStringLiteral(
        "QLabel { background:#fff8e1; padding:8px; border-radius:4px; }"));
    root->addWidget(m_exampleWarning);
    connect(m_categories, &QPlainTextEdit::textChanged, this,
            [this]() { updateExampleWarning(); });
    updateExampleWarning();

    addHelpText(root,
                QStringLiteral("Campos: categoria; fases; limite; disjuntor (A); cabo do "
                               "ramal (mm²); eletroduto (DN). Limite em kVA compara com a "
                               "demanda, em kW com a carga instalada; sem unidade, vale "
                               "kVA. Cabo e eletroduto podem ficar vazios, e linhas "
                               "começando por # são comentários."));
    addHelpText(root,
                QStringLiteral("Vale a primeira categoria, de cima para baixo, com as fases "
                               "do quadro de origem e limite que comporta a carga. A "
                               "demanda usa os fatores da etapa anterior; se a "
                               "concessionária tem método próprio, ajuste os fatores "
                               "para reproduzi-lo."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    auto *restore = buttons->addButton(
        QStringLiteral("Restaurar exemplo"), QDialogButtonBox::ResetRole);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Calcular"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(restore, &QPushButton::clicked, this, [this]() {
        const bool replacesTable =
            !ServiceEntrance::isExampleTable(m_categories->toPlainText()) &&
            !m_categories->toPlainText().trimmed().isEmpty();
        if (replacesTable &&
            QMessageBox::question(
                this, windowTitle(),
                QStringLiteral("Substituir a tabela atual pelo exemplo do plugin?")) !=
                QMessageBox::Yes) {
            return;
        }
        m_categories->setPlainText(ServiceEntrance::defaultCategoryTable());
    });
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

QString ServiceEntranceSetupDialog::utility() const
{
    return m_utility->text().trimmed();
}

QString ServiceEntranceSetupDialog::categoryTable() const
{
    return m_categories->toPlainText().trimmed();
}

void ServiceEntranceSetupDialog::saveDefaults() const
{
    QSettings saved = settings();
    saved.setValue(QStringLiteral("memorial/utility"), utility());
    saved.setValue(QStringLiteral("entrance/categories"), categoryTable());
}

void ServiceEntranceSetupDialog::accept()
{
    bool ok = false;
    QString invalidLine;
    ServiceEntrance::parseCategories(categoryTable(), &ok, &invalidLine);
    if (!ok) {
        QMessageBox::warning(
            this, windowTitle(),
            (invalidLine.isEmpty()
                 ? QStringLiteral("A tabela não tem nenhuma categoria.")
                 : QStringLiteral("Revise esta linha da tabela:\n%1").arg(invalidLine)) +
                QStringLiteral("\n\nCada categoria leva nome; fases (1, 2 ou 3); limite "
                               "em kVA ou kW; disjuntor em A; e, se houver, cabo em mm² "
                               "e eletroduto DN, separados por ponto e vírgula.\n\n"
                               "Exemplo: T1; 3; 23 kVA; 63; 16; 32"));
        return;
    }
    QDialog::accept();
}

void ServiceEntranceSetupDialog::updateExampleWarning()
{
    m_exampleWarning->setVisible(
        ServiceEntrance::isExampleTable(m_categories->toPlainText()));
}

ServiceEntranceResultsDialog::ServiceEntranceResultsDialog(
    const ServiceEntranceAnalysis &analysis,
    const QString &utility,
    bool exampleTable,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Entrada de serviço"));
    setMinimumSize(820, 560);
    resize(940, 660);

    const QString dash = QStringLiteral("—");
    auto value = [&dash](double number, const QString &unit) {
        return number > 0.0
            ? QStringLiteral("%1 %2").arg(dashboardNumber(number, 2), unit)
            : dash;
    };
    auto phasesName = [](int phases) {
        switch (phases) {
        case 1: return QStringLiteral("monofásica");
        case 2: return QStringLiteral("bifásica");
        case 3: return QStringLiteral("trifásica");
        default: return QStringLiteral("—");
        }
    };

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    // Um único arg(): o nome da concessionária é texto livre.
    auto *summary = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Entrada de serviço%1</span><br>"
                       "Carga instalada: %2 kW • demanda: %3 kVA • corrente de "
                       "demanda: %4 A em %5 V, %6F")
            .arg(utility.trimmed().isEmpty()
                     ? QString()
                     : QStringLiteral(" — %1").arg(utility.trimmed().toHtmlEscaped()),
                 dashboardNumber(analysis.installedPowerKw, 2),
                 dashboardNumber(analysis.demandKva, 2),
                 dashboardNumber(analysis.demandCurrentAmps, 1),
                 QString::number(analysis.voltage),
                 QString::number(analysis.supplyPhases)),
        this);
    summary->setWordWrap(true);
    root->addWidget(summary);

    QString statusText = analysis.status;
    if (analysis.issues.size() > 1) {
        statusText = QStringLiteral("Pendências:\n• ") +
                     analysis.issues.join(QStringLiteral("\n• "));
    }
    auto *status = new QLabel(statusText, this);
    status->setWordWrap(true);
    status->setStyleSheet(analysis.ok
        ? QStringLiteral("QLabel { background:#e8f5e9; padding:8px; border-radius:4px; }")
        : (analysis.categoryFound
            ? QStringLiteral("QLabel { background:#fff8e1; padding:8px; border-radius:4px; }")
            : QStringLiteral("QLabel { background:#ffebee; padding:8px; border-radius:4px; }")));
    root->addWidget(status);

    if (exampleTable) {
        auto *example = new QLabel(
            QStringLiteral("Categoria enquadrada pela tabela de exemplo do plugin, "
                           "sem valor normativo. Troque pela tabela da concessionária "
                           "antes de usar o resultado."),
            this);
        example->setWordWrap(true);
        example->setStyleSheet(QStringLiteral(
            "QLabel { background:#fff8e1; padding:8px; border-radius:4px; }"));
        root->addWidget(example);
    }

    const ServiceCategory &category = analysis.category;
    QList<QStringList> rows;
    rows << QStringList{QStringLiteral("Categoria"),
                        analysis.categoryFound
                            ? QStringLiteral("%1, %2").arg(category.name,
                                                           phasesName(category.phases))
                            : QStringLiteral("Nenhuma categoria da tabela comporta a carga")};
    if (analysis.categoryFound) {
        rows << QStringList{QStringLiteral("Limite da categoria"),
                            QStringLiteral("%1 de %2").arg(
                                ServiceEntrance::limitText(category),
                                category.installedLoadLimit
                                    ? QStringLiteral("carga instalada")
                                    : QStringLiteral("demanda"))};
        rows << QStringList{QStringLiteral("Disjuntor da entrada"),
                            value(category.breakerAmps, QStringLiteral("A"))};
        rows << QStringList{QStringLiteral("Cabo do ramal de entrada"),
                            category.cableSquareMm > 0.0
                                ? value(category.cableSquareMm, QStringLiteral("mm²"))
                                : QStringLiteral("Não informado na tabela")};
        rows << QStringList{QStringLiteral("Eletroduto da entrada"),
                            category.conduitNominalMm > 0.0
                                ? QStringLiteral("DN %1").arg(
                                      dashboardNumber(category.conduitNominalMm, 0))
                                : QStringLiteral("Não informado na tabela")};
    }
    if (analysis.alternativeFound) {
        rows << QStringList{QStringLiteral("Primeira com mais fases que comporta a carga"),
                            QStringLiteral("%1, %2, até %3").arg(
                                analysis.alternative.name,
                                phasesName(analysis.alternative.phases),
                                ServiceEntrance::limitText(analysis.alternative))};
    }
    auto *table = new QTableWidget(rows.size(), 2, this);
    table->setHorizontalHeaderLabels({QStringLiteral("Padrão de entrada"),
                                      QStringLiteral("Valor")});
    prepareDashboardTable(table);
    for (int row = 0; row < rows.size(); ++row) {
        for (int column = 0; column < 2; ++column) {
            table->setItem(row, column, new QTableWidgetItem(rows.at(row).at(column)));
        }
    }
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    root->addWidget(table, 1);

    if (!analysis.boards.isEmpty()) {
        auto *boards = new QTableWidget(analysis.boards.size(), 6, this);
        boards->setHorizontalHeaderLabels(
            {QStringLiteral("Quadro"), QStringLiteral("Disjuntor geral"),
             QStringLiteral("Alimentador"), QStringLiteral("Capacidade corrigida"),
             QStringLiteral("Seção mínima protegida"), QStringLiteral("Situação")});
        prepareDashboardTable(boards);
        for (int row = 0; row < analysis.boards.size(); ++row) {
            const EntranceBoardCheck &check = analysis.boards.at(row);
            const QStringList values = {
                check.boardId,
                value(check.mainBreakerAmps, QStringLiteral("A")),
                value(check.feederSectionSquareMm, QStringLiteral("mm²")),
                check.feederChecked ? value(check.feederAmpacityAmps, QStringLiteral("A"))
                                    : dash,
                value(check.minimumFeederSectionSquareMm, QStringLiteral("mm²")),
                check.status};
            for (int column = 0; column < values.size(); ++column) {
                boards->setItem(row, column, new QTableWidgetItem(values.at(column)));
            }
        }
        boards->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Stretch);
        boards->setMaximumHeight(150);
        root->addWidget(boards);
    }

    addHelpText(root,
                QStringLiteral("O disjuntor do padrão protege o alimentador do quadro de "
                               "origem: a capacidade desse cabo não pode ficar abaixo dele, "
                               "e o disjuntor geral do quadro não deve passar dele. A "
                               "capacidade usa a tabela e o fator de correção gravados em "
                               "Dimensionar alimentador."));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *exportButton = buttons->addButton(
        QStringLiteral("Exportar CSV"), QDialogButtonBox::ActionRole);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Fechar"));
    connect(exportButton, &QPushButton::clicked, this, [this]() {
        m_exportRequested = true;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

bool ServiceEntranceResultsDialog::exportRequested() const
{
    return m_exportRequested;
}




SheetDialog::SheetDialog(const SheetConfig &sheet, QWidget *parent)
    : QDialog(parent), m_original(sheet)
{
    setWindowTitle(QStringLiteral("Prancha e carimbo"));
    setMinimumWidth(600);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    auto *header = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Prancha e carimbo</span><br>"
                       "Formatos e margens da série A da ABNT NBR 10068."),
        this);
    header->setWordWrap(true);
    root->addWidget(header);

    auto *sheetGroup = new QGroupBox(QStringLiteral("Folha"), this);
    auto *sheetForm = new QFormLayout(sheetGroup);
    m_format = new QComboBox(sheetGroup);
    for (const SheetFormat &format : SheetLayout::formats()) {
        m_format->addItem(QStringLiteral("%1 — %2 x %3 mm")
                              .arg(format.name)
                              .arg(format.widthMm, 0, 'f', 0)
                              .arg(format.heightMm, 0, 'f', 0),
                          format.name);
    }
    const int formatIndex = m_format->findData(sheet.formatName);
    m_format->setCurrentIndex(formatIndex >= 0 ? formatIndex : 3);
    sheetForm->addRow(QStringLiteral("Formato:"), m_format);

    m_orientation = new QComboBox(sheetGroup);
    m_orientation->addItem(QStringLiteral("Paisagem"), true);
    m_orientation->addItem(QStringLiteral("Retrato"), false);
    m_orientation->setCurrentIndex(sheet.landscape ? 0 : 1);
    sheetForm->addRow(QStringLiteral("Orientação:"), m_orientation);

    m_scale = new QComboBox(sheetGroup);
    m_scale->setEditable(true);
    m_scale->addItems({QStringLiteral("20"), QStringLiteral("25"),
                       QStringLiteral("50"), QStringLiteral("75"),
                       QStringLiteral("100")});
    m_scale->setCurrentText(QString::number(sheet.scaleDenominator, 'f', 0));
    sheetForm->addRow(QStringLiteral("Escala 1:"), m_scale);

    m_drawingUnit = new QComboBox(sheetGroup);
    m_drawingUnit->addItem(QStringLiteral("metros"), 1.0);
    m_drawingUnit->addItem(QStringLiteral("centímetros"), 0.01);
    m_drawingUnit->addItem(QStringLiteral("milímetros"), 0.001);
    const int unitIndex = m_drawingUnit->findData(sheet.drawingUnitToMeters);
    m_drawingUnit->setCurrentIndex(unitIndex >= 0 ? unitIndex : 0);
    sheetForm->addRow(QStringLiteral("Unidade da planta:"), m_drawingUnit);
    root->addWidget(sheetGroup);

    auto *blockGroup = new QGroupBox(QStringLiteral("Carimbo"), this);
    auto *blockForm = new QFormLayout(blockGroup);
    m_project = new QLineEdit(sheet.titleBlock.project, blockGroup);
    m_client = new QLineEdit(sheet.titleBlock.client, blockGroup);
    m_title = new QLineEdit(sheet.titleBlock.drawingTitle, blockGroup);
    m_author = new QLineEdit(sheet.titleBlock.author, blockGroup);
    m_responsible = new QLineEdit(sheet.titleBlock.responsible, blockGroup);
    m_registration = new QLineEdit(sheet.titleBlock.registration, blockGroup);
    m_number = new QLineEdit(sheet.titleBlock.sheetNumber, blockGroup);
    m_revision = new QLineEdit(sheet.titleBlock.revision, blockGroup);
    m_date = new QLineEdit(sheet.titleBlock.date.isEmpty()
                               ? QDate::currentDate().toString(QStringLiteral("dd/MM/yyyy"))
                               : sheet.titleBlock.date,
                           blockGroup);
    m_notes = new QLineEdit(sheet.titleBlock.notes, blockGroup);
    blockForm->addRow(QStringLiteral("Obra:"), m_project);
    blockForm->addRow(QStringLiteral("Cliente:"), m_client);
    blockForm->addRow(QStringLiteral("Título do desenho:"), m_title);
    blockForm->addRow(QStringLiteral("Desenho:"), m_author);
    blockForm->addRow(QStringLiteral("Responsável técnico:"), m_responsible);
    blockForm->addRow(QStringLiteral("CREA/CAU:"), m_registration);
    blockForm->addRow(QStringLiteral("Prancha nº:"), m_number);
    blockForm->addRow(QStringLiteral("Revisão:"), m_revision);
    blockForm->addRow(QStringLiteral("Data:"), m_date);
    blockForm->addRow(QStringLiteral("Observações:"), m_notes);
    root->addWidget(blockGroup);

    addHelpText(root,
                QStringLiteral("O carimbo é preenchido com o que você informar. "
                               "O plugin não confere registro profissional nem "
                               "assina o desenho."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Inserir"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

SheetConfig SheetDialog::sheet() const
{
    SheetConfig result = m_original;
    result.formatName = m_format->currentData().toString();
    result.landscape = m_orientation->currentData().toBool();
    result.scaleDenominator = m_scale->currentText().toDouble();
    if (result.scaleDenominator <= 0.0) result.scaleDenominator = 50.0;
    result.drawingUnitToMeters = m_drawingUnit->currentData().toDouble();
    result.titleBlock.project = m_project->text().trimmed();
    result.titleBlock.client = m_client->text().trimmed();
    result.titleBlock.drawingTitle = m_title->text().trimmed();
    result.titleBlock.author = m_author->text().trimmed();
    result.titleBlock.responsible = m_responsible->text().trimmed();
    result.titleBlock.registration = m_registration->text().trimmed();
    result.titleBlock.sheetNumber = m_number->text().trimmed();
    result.titleBlock.revision = m_revision->text().trimmed();
    result.titleBlock.date = m_date->text().trimmed();
    result.titleBlock.notes = m_notes->text().trimmed();
    return result;
}

MemorialDialog::MemorialDialog(const SheetTitleBlock &titleBlock, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Memorial descritivo"));
    setMinimumWidth(620);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    auto *header = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Memorial descritivo</span><br>"
                       "<span style='color:#607d8b;'>Critérios, cargas, circuitos, "
                       "dimensionamento e verificações do projeto</span>"),
        this);
    header->setWordWrap(true);
    root->addWidget(header);

    const QSettings saved = settings();
    // O carimbo pertence ao desenho e vale mais que a última vez em que o
    // memorial foi gerado, que pode ter sido para outra obra.
    const auto initial = [&saved](const QString &fromDrawing, const QString &name) {
        return fromDrawing.trimmed().isEmpty()
            ? saved.value(QStringLiteral("memorial/%1").arg(name)).toString()
            : fromDrawing.trimmed();
    };

    auto *work = new QGroupBox(QStringLiteral("Obra"), this);
    auto *workForm = new QFormLayout(work);
    m_project = new QLineEdit(initial(titleBlock.project, QStringLiteral("project")), work);
    m_client = new QLineEdit(initial(titleBlock.client, QStringLiteral("client")), work);
    m_address = new QLineEdit(
        saved.value(QStringLiteral("memorial/address")).toString(), work);
    m_responsible = new QLineEdit(
        initial(titleBlock.responsible, QStringLiteral("responsible")), work);
    m_registration = new QLineEdit(
        initial(titleBlock.registration, QStringLiteral("registration")), work);
    m_date = new QLineEdit(titleBlock.date.trimmed().isEmpty()
                               ? QDate::currentDate().toString(QStringLiteral("dd/MM/yyyy"))
                               : titleBlock.date.trimmed(),
                           work);
    workForm->addRow(QStringLiteral("Obra:"), m_project);
    workForm->addRow(QStringLiteral("Proprietário:"), m_client);
    workForm->addRow(QStringLiteral("Endereço:"), m_address);
    workForm->addRow(QStringLiteral("Responsável técnico:"), m_responsible);
    workForm->addRow(QStringLiteral("CREA/CAU:"), m_registration);
    workForm->addRow(QStringLiteral("Data:"), m_date);
    root->addWidget(work);

    auto *specs = new QGroupBox(QStringLiteral("Especificações"), this);
    auto *specsForm = new QFormLayout(specs);
    m_utility = new QLineEdit(
        saved.value(QStringLiteral("memorial/utility")).toString(), specs);
    m_utility->setPlaceholderText(QStringLiteral("Nome da concessionária local"));
    m_earthing = new QComboBox(specs);
    m_earthing->setEditable(true);
    m_earthing->addItems({QStringLiteral("TN-S"), QStringLiteral("TN-C-S"),
                          QStringLiteral("TT")});
    m_earthing->setCurrentText(saved.value(QStringLiteral("memorial/earthing"),
                                           QStringLiteral("TN-S")).toString());
    m_conductors = new QLineEdit(
        saved.value(QStringLiteral("memorial/conductors"),
                    QStringLiteral("cobre, classe 5 (flexível), isolação de PVC "
                                   "70 °C, 450/750 V, antichama")).toString(),
        specs);
    m_conduits = new QLineEdit(
        saved.value(QStringLiteral("memorial/conduits"),
                    QStringLiteral("PVC flexível corrugado, embutidos em paredes "
                                   "e lajes")).toString(),
        specs);
    m_notes = new QPlainTextEdit(
        saved.value(QStringLiteral("memorial/notes")).toString(), specs);
    m_notes->setMaximumHeight(90);
    specsForm->addRow(QStringLiteral("Concessionária:"), m_utility);
    specsForm->addRow(QStringLiteral("Esquema de aterramento:"), m_earthing);
    specsForm->addRow(QStringLiteral("Condutores:"), m_conductors);
    specsForm->addRow(QStringLiteral("Eletrodutos:"), m_conduits);
    specsForm->addRow(QStringLiteral("Observações:"), m_notes);
    root->addWidget(specs);

    addHelpText(root,
                QStringLiteral("Os cálculos usam os últimos parâmetros informados em "
                               "cada análise: dimensionamento, queda de tensão, "
                               "demanda, alimentador, curto-circuito, DR e DPS e "
                               "eletrodutos. Para mudar um critério, rode a análise "
                               "correspondente antes de gerar o memorial."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Gerar memorial"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

MemorialInfo MemorialDialog::info() const
{
    MemorialInfo result;
    result.project = m_project->text().trimmed();
    result.client = m_client->text().trimmed();
    result.address = m_address->text().trimmed();
    result.responsible = m_responsible->text().trimmed();
    result.registration = m_registration->text().trimmed();
    result.date = m_date->text().trimmed();
    result.utility = m_utility->text().trimmed();
    result.earthingScheme = m_earthing->currentText().trimmed();
    result.conductorSpecification = m_conductors->text().trimmed();
    result.conduitSpecification = m_conduits->text().trimmed();
    result.notes = m_notes->toPlainText().trimmed();
    return result;
}

void MemorialDialog::saveDefaults() const
{
    const MemorialInfo values = info();
    QSettings saved = settings();
    saved.setValue(QStringLiteral("memorial/project"), values.project);
    saved.setValue(QStringLiteral("memorial/client"), values.client);
    saved.setValue(QStringLiteral("memorial/address"), values.address);
    saved.setValue(QStringLiteral("memorial/responsible"), values.responsible);
    saved.setValue(QStringLiteral("memorial/registration"), values.registration);
    saved.setValue(QStringLiteral("memorial/utility"), values.utility);
    saved.setValue(QStringLiteral("memorial/earthing"), values.earthingScheme);
    saved.setValue(QStringLiteral("memorial/conductors"), values.conductorSpecification);
    saved.setValue(QStringLiteral("memorial/conduits"), values.conduitSpecification);
    saved.setValue(QStringLiteral("memorial/notes"), values.notes);
}

ShortCircuitSetupDialog::ShortCircuitSetupDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Analisar curto-circuito"));
    setMinimumWidth(600);

    QSettings saved = settings();
    const ShortCircuitRules defaults;
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    auto *header = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Curto-circuito</span><br>"
                       "Método simplificado das impedâncias. Todos os dados "
                       "de entrada são do projeto: o plugin não os deduz."),
        this);
    header->setWordWrap(true);
    root->addWidget(header);

    auto *form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight);

    m_drawingUnit = new QComboBox(this);
    m_drawingUnit->addItem(QStringLiteral("metros"), 1.0);
    m_drawingUnit->addItem(QStringLiteral("centímetros"), 0.01);
    m_drawingUnit->addItem(QStringLiteral("milímetros"), 0.001);
    const QString savedUnit = saved.value(
        QStringLiteral("materials/drawingUnit"),
        QStringLiteral("metros")).toString();
    const int unitIndex = m_drawingUnit->findText(savedUnit);
    if (unitIndex >= 0) m_drawingUnit->setCurrentIndex(unitIndex);
    form->addRow(QStringLiteral("Unidade usada na planta:"), m_drawingUnit);

    m_presumed = new QDoubleSpinBox(this);
    m_presumed->setRange(0.10, 100.0);
    m_presumed->setDecimals(2);
    m_presumed->setSingleStep(0.5);
    m_presumed->setSuffix(QStringLiteral(" kA"));
    m_presumed->setValue(saved.value(
        QStringLiteral("shortCircuit/presumedOrigin"),
        defaults.presumedOriginKiloamps).toDouble());
    form->addRow(QStringLiteral("Icc presumido na origem:"), m_presumed);

    m_breakingCapacity = new QDoubleSpinBox(this);
    m_breakingCapacity->setRange(0.10, 100.0);
    m_breakingCapacity->setDecimals(2);
    m_breakingCapacity->setSingleStep(0.5);
    m_breakingCapacity->setSuffix(QStringLiteral(" kA"));
    m_breakingCapacity->setValue(saved.value(
        QStringLiteral("shortCircuit/breakingCapacity"),
        defaults.breakingCapacityKiloamps).toDouble());
    form->addRow(QStringLiteral("Capacidade de interrupção:"),
                 m_breakingCapacity);

    m_magneticMultiple = new QDoubleSpinBox(this);
    m_magneticMultiple->setRange(2.0, 30.0);
    m_magneticMultiple->setDecimals(1);
    m_magneticMultiple->setSingleStep(1.0);
    m_magneticMultiple->setValue(saved.value(
        QStringLiteral("shortCircuit/magneticMultiple"),
        defaults.magneticTripMultiple).toDouble());
    form->addRow(QStringLiteral("Múltiplo de atuação magnética (5 B, 10 C, 20 D):"),
                 m_magneticMultiple);

    m_mainMultiple = new QDoubleSpinBox(this);
    m_mainMultiple->setRange(2.0, 30.0);
    m_mainMultiple->setDecimals(1);
    m_mainMultiple->setSingleStep(1.0);
    m_mainMultiple->setValue(saved.value(
        QStringLiteral("shortCircuit/mainMultiple"),
        defaults.mainMagneticTripMultiple).toDouble());
    form->addRow(QStringLiteral("Múltiplo do disjuntor geral:"), m_mainMultiple);

    m_minimumRatio = new QDoubleSpinBox(this);
    m_minimumRatio->setRange(1.0, 5.0);
    m_minimumRatio->setDecimals(2);
    m_minimumRatio->setSingleStep(0.1);
    m_minimumRatio->setValue(saved.value(
        QStringLiteral("shortCircuit/minimumRatio"),
        defaults.minimumBreakerRatio).toDouble());
    form->addRow(QStringLiteral("Relação mínima geral/ramal:"), m_minimumRatio);

    m_clearingTime = new QDoubleSpinBox(this);
    m_clearingTime->setRange(0.001, 5.0);
    m_clearingTime->setDecimals(3);
    m_clearingTime->setSingleStep(0.01);
    m_clearingTime->setSuffix(QStringLiteral(" s"));
    m_clearingTime->setValue(saved.value(
        QStringLiteral("shortCircuit/clearingTime"),
        defaults.clearingTimeSeconds).toDouble());
    form->addRow(QStringLiteral("Tempo de eliminação da falta:"), m_clearingTime);

    m_thermalK = new QDoubleSpinBox(this);
    m_thermalK->setRange(50.0, 200.0);
    m_thermalK->setDecimals(0);
    m_thermalK->setSingleStep(1.0);
    m_thermalK->setValue(saved.value(
        QStringLiteral("shortCircuit/thermalK"),
        defaults.thermalConstantK).toDouble());
    form->addRow(QStringLiteral("Constante k (115 PVC, 143 EPR/XLPE):"), m_thermalK);

    m_maximumFactor = new QDoubleSpinBox(this);
    m_maximumFactor->setRange(0.80, 1.20);
    m_maximumFactor->setDecimals(2);
    m_maximumFactor->setSingleStep(0.01);
    m_maximumFactor->setValue(saved.value(
        QStringLiteral("shortCircuit/maximumFactor"),
        defaults.maximumVoltageFactor).toDouble());
    form->addRow(QStringLiteral("Fator de tensão máximo:"), m_maximumFactor);

    m_minimumFactor = new QDoubleSpinBox(this);
    m_minimumFactor->setRange(0.70, 1.10);
    m_minimumFactor->setDecimals(2);
    m_minimumFactor->setSingleStep(0.01);
    m_minimumFactor->setValue(saved.value(
        QStringLiteral("shortCircuit/minimumFactor"),
        defaults.minimumVoltageFactor).toDouble());
    form->addRow(QStringLiteral("Fator de tensão mínimo:"), m_minimumFactor);

    m_hotFactor = new QDoubleSpinBox(this);
    m_hotFactor->setRange(1.0, 3.0);
    m_hotFactor->setDecimals(2);
    m_hotFactor->setSingleStep(0.05);
    m_hotFactor->setValue(saved.value(
        QStringLiteral("shortCircuit/hotFactor"),
        defaults.hotResistivityFactor).toDouble());
    form->addRow(QStringLiteral("Resistividade a quente (multiplicador):"),
                 m_hotFactor);

    m_resistivity = new QDoubleSpinBox(this);
    m_resistivity->setRange(0.001, 0.100);
    m_resistivity->setDecimals(5);
    m_resistivity->setSingleStep(0.0001);
    m_resistivity->setSuffix(QStringLiteral(" Ω·mm²/m"));
    m_resistivity->setValue(saved.value(
        QStringLiteral("voltageDrop/resistivity"),
        defaults.resistivityOhmSquareMmPerMeter).toDouble());
    form->addRow(QStringLiteral("Resistividade:"), m_resistivity);

    m_reactance = new QDoubleSpinBox(this);
    m_reactance->setRange(0.0, 0.010);
    m_reactance->setDecimals(5);
    m_reactance->setSingleStep(0.00001);
    m_reactance->setSuffix(QStringLiteral(" Ω/m"));
    m_reactance->setValue(saved.value(
        QStringLiteral("voltageDrop/reactance"),
        defaults.reactanceOhmPerMeter).toDouble());
    form->addRow(QStringLiteral("Reatância:"), m_reactance);

    root->addLayout(form);

    addHelpText(root,
                QStringLiteral("O Icc presumido na origem é o dado que a "
                               "concessionária publica para o ponto de entrega. "
                               "Sem ele a análise não tem ponto de partida."));
    addHelpText(root,
                QStringLiteral("O máximo dimensiona a capacidade de interrupção; "
                               "o mínimo, calculado com o condutor quente na carga "
                               "mais distante, verifica se o disjuntor chega a atuar."));
    addHelpText(root,
                QStringLiteral("O método não inclui contribuição de motores, "
                               "assimetria inicial, impedância de arco nem a "
                               "verificação térmica do condutor."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Calcular"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

double ShortCircuitSetupDialog::drawingUnitToMeters() const
{
    return m_drawingUnit->currentData().toDouble();
}

QString ShortCircuitSetupDialog::drawingUnitLabel() const
{
    return m_drawingUnit->currentText();
}

ShortCircuitRules ShortCircuitSetupDialog::rules() const
{
    ShortCircuitRules result;
    result.presumedOriginKiloamps = m_presumed->value();
    result.breakingCapacityKiloamps = m_breakingCapacity->value();
    result.magneticTripMultiple = m_magneticMultiple->value();
    result.mainMagneticTripMultiple = m_mainMultiple->value();
    result.minimumBreakerRatio = m_minimumRatio->value();
    result.clearingTimeSeconds = m_clearingTime->value();
    result.thermalConstantK = m_thermalK->value();
    result.maximumVoltageFactor = m_maximumFactor->value();
    result.minimumVoltageFactor = m_minimumFactor->value();
    result.hotResistivityFactor = m_hotFactor->value();
    result.resistivityOhmSquareMmPerMeter = m_resistivity->value();
    result.reactanceOhmPerMeter = m_reactance->value();
    return result;
}

void ShortCircuitSetupDialog::saveDefaults() const
{
    QSettings saved = settings();
    saved.setValue(QStringLiteral("materials/drawingUnit"), drawingUnitLabel());
    saved.setValue(QStringLiteral("shortCircuit/presumedOrigin"),
                   m_presumed->value());
    saved.setValue(QStringLiteral("shortCircuit/breakingCapacity"),
                   m_breakingCapacity->value());
    saved.setValue(QStringLiteral("shortCircuit/magneticMultiple"),
                   m_magneticMultiple->value());
    saved.setValue(QStringLiteral("shortCircuit/mainMultiple"),
                   m_mainMultiple->value());
    saved.setValue(QStringLiteral("shortCircuit/minimumRatio"),
                   m_minimumRatio->value());
    saved.setValue(QStringLiteral("shortCircuit/clearingTime"),
                   m_clearingTime->value());
    saved.setValue(QStringLiteral("shortCircuit/thermalK"), m_thermalK->value());
    saved.setValue(QStringLiteral("shortCircuit/maximumFactor"),
                   m_maximumFactor->value());
    saved.setValue(QStringLiteral("shortCircuit/minimumFactor"),
                   m_minimumFactor->value());
    saved.setValue(QStringLiteral("shortCircuit/hotFactor"), m_hotFactor->value());
    saved.setValue(QStringLiteral("voltageDrop/resistivity"),
                   m_resistivity->value());
    saved.setValue(QStringLiteral("voltageDrop/reactance"), m_reactance->value());
}

ShortCircuitResultsDialog::ShortCircuitResultsDialog(
    const ShortCircuitAnalysis &analysis, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Curto-circuito"));
    setMinimumSize(1060, 540);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    auto *summary = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Curto-circuito</span><br>"
                       "Icc no quadro: %1 • %2 circuito(s) acima da capacidade "
                       "de interrupção • %3 sem atuação garantida • %4 sem seletividade • "
                       "%5 com seção térmica insuficiente")
            .arg(analysis.boardCalculated
                     ? QStringLiteral("%1 kA").arg(
                           dashboardNumber(analysis.boardKiloamps))
                     : QStringLiteral("—"))
            .arg(analysis.circuitsOverCapacity)
            .arg(analysis.circuitsNotTripping)
            .arg(analysis.circuitsNotSelective)
            .arg(analysis.circuitsThermallyUndersized),
        this);
    summary->setWordWrap(true);
    root->addWidget(summary);

    auto *table = new QTableWidget(analysis.circuits.size(), 10, this);
    table->setHorizontalHeaderLabels({QStringLiteral("Circuito"),
                                      QStringLiteral("Seção"),
                                      QStringLiteral("Disjuntor"),
                                      QStringLiteral("Percurso"),
                                      QStringLiteral("Icc máximo"),
                                      QStringLiteral("Icc mínimo"),
                                      QStringLiteral("Atuação"),
                                      QStringLiteral("Seletividade"),
                                      QStringLiteral("Térmica"),
                                      QStringLiteral("Situação")});
    prepareDashboardTable(table);
    for (int row = 0; row < analysis.circuits.size(); ++row) {
        const CircuitShortCircuitResult &result = analysis.circuits.at(row);
        const QString dash = QStringLiteral("—");
        const QStringList values = {
            result.circuit,
            result.cableSquareMm > 0.0
                ? QStringLiteral("%1 mm²").arg(dashboardNumber(result.cableSquareMm)) : dash,
            result.breakerAmps > 0.0
                ? QStringLiteral("%1 A").arg(dashboardNumber(result.breakerAmps)) : dash,
            result.pathLengthMeters > 0.0
                ? QStringLiteral("%1 m").arg(dashboardNumber(result.pathLengthMeters)) : dash,
            result.calculated
                ? QStringLiteral("%1 kA").arg(dashboardNumber(result.maximumKiloamps)) : dash,
            result.calculated && result.minimumKiloamps > 0.0
                ? QStringLiteral("%1 kA").arg(dashboardNumber(result.minimumKiloamps)) : dash,
            result.requiredTripKiloamps > 0.0
                ? QStringLiteral("%1 kA").arg(dashboardNumber(result.requiredTripKiloamps)) : dash,
            result.selectivityStatus.isEmpty() ? dash : result.selectivityStatus,
            result.thermalStatus.isEmpty() ? dash : result.thermalStatus,
            result.status};
        for (int column = 0; column < values.size(); ++column) {
            auto *item = new QTableWidgetItem(values.at(column));
            if (column == 9 && result.calculated) {
                const bool ok = result.breakingCapacityOk && result.tripsOnFault &&
                    (result.upstreamBreakerAmps <= 0.0 || result.selective) &&
                    result.thermalOk;
                item->setBackground(ok ? QColor(QStringLiteral("#e8f5e9"))
                                       : QColor(QStringLiteral("#ffebee")));
            }
            table->setItem(row, column, item);
        }
    }
    root->addWidget(table, 1);

    for (const QString &finding : analysis.findings) {
        addHelpText(root, finding);
    }

    auto *buttons = new QDialogButtonBox(this);
    auto *exportButton = buttons->addButton(
        QStringLiteral("Exportar CSV"), QDialogButtonBox::ActionRole);
    buttons->addButton(QDialogButtonBox::Close);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Fechar"));
    connect(exportButton, &QPushButton::clicked, this, [this]() {
        m_exportRequested = true;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

bool ShortCircuitResultsDialog::exportRequested() const
{
    return m_exportRequested;
}
ProtectionDevicesSetupDialog::ProtectionDevicesSetupDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Verificar DR e DPS"));
    setMinimumWidth(560);

    QSettings saved = settings();
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    auto *header = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Proteção diferencial e contra surtos</span><br>"
                       "A verificação confronta o quadro configurado com as "
                       "regras informadas. Ela não dimensiona os dispositivos."),
        this);
    header->setWordWrap(true);
    root->addWidget(header);

    auto *form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight);

    const ProtectionRules defaults;
    m_categories = new QLineEdit(this);
    m_categories->setText(saved.value(
        QStringLiteral("protection/rcdCategories"),
        defaults.rcdRoomCategories.join(QStringLiteral(";"))).toString());
    form->addRow(QStringLiteral("Categorias que exigem DR:"), m_categories);

    m_variants = new QLineEdit(this);
    m_variants->setText(saved.value(
        QStringLiteral("protection/rcdVariants"),
        defaults.rcdSymbolVariants.join(QStringLiteral(";"))).toString());
    form->addRow(QStringLiteral("Equipamentos que exigem DR:"), m_variants);

    m_sensitivity = new QDoubleSpinBox(this);
    m_sensitivity->setRange(1.0, 1000.0);
    m_sensitivity->setDecimals(0);
    m_sensitivity->setSingleStep(10.0);
    m_sensitivity->setSuffix(QStringLiteral(" mA"));
    m_sensitivity->setValue(saved.value(
        QStringLiteral("protection/maximumSensitivity"),
        defaults.maximumSensitivityMa).toDouble());
    form->addRow(QStringLiteral("Sensibilidade máxima:"), m_sensitivity);

    m_overhead = new QCheckBox(
        QStringLiteral("Alimentação por linha aérea"), this);
    m_overhead->setChecked(saved.value(
        QStringLiteral("protection/overheadSupply"),
        defaults.overheadSupply).toBool());
    form->addRow(QString(), m_overhead);

    m_lightningProtection = new QCheckBox(
        QStringLiteral("Edificação com proteção externa contra descargas"), this);
    m_lightningProtection->setChecked(saved.value(
        QStringLiteral("protection/lightningProtection"),
        defaults.externalLightningProtection).toBool());
    form->addRow(QString(), m_lightningProtection);

    root->addLayout(form);

    addHelpText(root,
                QStringLiteral("As categorias vêm da classificação dos ambientes. "
                               "Se um cômodo ainda não foi classificado, o plugin "
                               "tenta deduzir a categoria pelo nome."));
    addHelpText(root,
                QStringLiteral("A classe do DPS, a corrente de descarga, o nível de "
                               "proteção e o tipo do DR dependem de dados que o "
                               "plugin não conhece e continuam sendo do projeto."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Verificar"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

ProtectionRules ProtectionDevicesSetupDialog::rules() const
{
    ProtectionRules result;
    result.rcdRoomCategories = m_categories->text().split(
        QLatin1Char(';'), Qt::SkipEmptyParts);
    result.rcdSymbolVariants = m_variants->text().split(
        QLatin1Char(';'), Qt::SkipEmptyParts);
    result.maximumSensitivityMa = m_sensitivity->value();
    result.overheadSupply = m_overhead->isChecked();
    result.externalLightningProtection = m_lightningProtection->isChecked();
    return result;
}

void ProtectionDevicesSetupDialog::saveDefaults() const
{
    QSettings saved = settings();
    saved.setValue(QStringLiteral("protection/rcdCategories"),
                   m_categories->text());
    saved.setValue(QStringLiteral("protection/rcdVariants"), m_variants->text());
    saved.setValue(QStringLiteral("protection/maximumSensitivity"),
                   m_sensitivity->value());
    saved.setValue(QStringLiteral("protection/overheadSupply"),
                   m_overhead->isChecked());
    saved.setValue(QStringLiteral("protection/lightningProtection"),
                   m_lightningProtection->isChecked());
}

ProtectionDevicesResultsDialog::ProtectionDevicesResultsDialog(
    const ProtectionAnalysis &analysis, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Verificação de DR e DPS"));
    setMinimumSize(940, 520);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    auto *summary = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Proteção diferencial e contra surtos</span><br>"
                       "%1 circuito(s) exigem DR • %2 sem cobertura • "
                       "DR no quadro: %3 • DPS: %4")
            .arg(analysis.circuitsRequiringRcd)
            .arg(analysis.circuitsUncovered)
            .arg(analysis.hasRcd ? QStringLiteral("sim") : QStringLiteral("não"))
            .arg(analysis.spdPresent
                     ? (analysis.spdRequired ? QStringLiteral("presente e exigido")
                                             : QStringLiteral("presente"))
                     : (analysis.spdRequired ? QStringLiteral("EXIGIDO E AUSENTE")
                                             : QStringLiteral("ausente"))),
        this);
    summary->setWordWrap(true);
    root->addWidget(summary);

    auto *table = new QTableWidget(analysis.circuits.size(), 6, this);
    table->setHorizontalHeaderLabels({QStringLiteral("Circuito"),
                                      QStringLiteral("Descrição"),
                                      QStringLiteral("Quadro"),
                                      QStringLiteral("Corrente"),
                                      QStringLiteral("Motivos"),
                                      QStringLiteral("Situação")});
    prepareDashboardTable(table);
    for (int row = 0; row < analysis.circuits.size(); ++row) {
        const CircuitProtectionResult &result = analysis.circuits.at(row);
        const QStringList values = {
            result.circuit,
            result.description,
            result.boardId,
            result.designCurrentAmps > 0.0
                ? QStringLiteral("%1 A").arg(dashboardNumber(result.designCurrentAmps))
                : QStringLiteral("—"),
            result.reasons.isEmpty() ? QStringLiteral("—")
                                     : result.reasons.join(QStringLiteral(", ")),
            result.status};
        for (int column = 0; column < values.size(); ++column) {
            auto *item = new QTableWidgetItem(values.at(column));
            if (column == 5 && result.requiresRcd) {
                item->setBackground(result.covered
                    ? QColor(QStringLiteral("#e8f5e9"))
                    : QColor(QStringLiteral("#ffebee")));
            }
            table->setItem(row, column, item);
        }
    }
    root->addWidget(table, 1);

    for (const QString &finding : analysis.findings) {
        addHelpText(root, finding);
    }

    auto *buttons = new QDialogButtonBox(this);
    auto *exportButton = buttons->addButton(
        QStringLiteral("Exportar CSV"), QDialogButtonBox::ActionRole);
    buttons->addButton(QDialogButtonBox::Close);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Fechar"));
    connect(exportButton, &QPushButton::clicked, this, [this]() {
        m_exportRequested = true;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

bool ProtectionDevicesResultsDialog::exportRequested() const
{
    return m_exportRequested;
}
CircuitSizingSetupDialog::CircuitSizingSetupDialog(bool hasWiringPlan,
                                                           QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Dimensionar circuitos"));
    setMinimumWidth(780);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(10);
    auto *title = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Cabos e disjuntores</span><br>"
                       "<span style='color:#607d8b;'>Sugestão pela corrente corrigida e pela queda de tensão</span>"),
        this);
    root->addWidget(title);

    const QSettings saved = settings();
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_drawingUnit = new QComboBox(this);
    m_drawingUnit->addItem(QStringLiteral("Metros (1 unidade = 1 m)"), 1.0);
    m_drawingUnit->setItemData(0, QStringLiteral("m"), Qt::UserRole + 1);
    m_drawingUnit->addItem(QStringLiteral("Centímetros (100 unidades = 1 m)"), 0.01);
    m_drawingUnit->setItemData(1, QStringLiteral("cm"), Qt::UserRole + 1);
    m_drawingUnit->addItem(QStringLiteral("Milímetros (1000 unidades = 1 m)"), 0.001);
    m_drawingUnit->setItemData(2, QStringLiteral("mm"), Qt::UserRole + 1);
    const QString savedUnit = saved.value(
        QStringLiteral("materials/drawingUnit"), QStringLiteral("m")).toString();
    for (int index = 0; index < m_drawingUnit->count(); ++index) {
        if (m_drawingUnit->itemData(index, Qt::UserRole + 1).toString() == savedUnit) {
            m_drawingUnit->setCurrentIndex(index);
            break;
        }
    }
    form->addRow(QStringLiteral("Unidade usada na planta:"), m_drawingUnit);

    m_resistivity = new QDoubleSpinBox(this);
    m_resistivity->setRange(0.001, 0.100);
    m_resistivity->setDecimals(5);
    m_resistivity->setSingleStep(0.00010);
    m_resistivity->setValue(saved.value(
        QStringLiteral("voltageDrop/resistivity"), 0.02370).toDouble());
    m_resistivity->setSuffix(QStringLiteral(" Ω·mm²/m"));
    form->addRow(QStringLiteral("Resistividade de cálculo:"), m_resistivity);

    m_voltageDropLimit = new QDoubleSpinBox(this);
    m_voltageDropLimit->setRange(0.10, 20.0);
    m_voltageDropLimit->setDecimals(2);
    m_voltageDropLimit->setSingleStep(0.25);
    m_voltageDropLimit->setValue(saved.value(
        QStringLiteral("voltageDrop/limitPercent"), 4.0).toDouble());
    m_voltageDropLimit->setSuffix(QStringLiteral(" %"));
    form->addRow(QStringLiteral("Limite de queda de tensão:"), m_voltageDropLimit);

    m_capacityCorrection = new QDoubleSpinBox(this);
    m_capacityCorrection->setRange(0.10, 2.00);
    m_capacityCorrection->setDecimals(2);
    m_capacityCorrection->setSingleStep(0.05);
    m_capacityCorrection->setValue(saved.value(
        QStringLiteral("circuitSizing/capacityCorrection"), 1.0).toDouble());
    form->addRow(QStringLiteral("Fator de correção da capacidade:"), m_capacityCorrection);

    m_ambient = new QDoubleSpinBox(this);
    m_ambient->setRange(-10.0, 90.0);
    m_ambient->setDecimals(0);
    m_ambient->setSingleStep(5.0);
    m_ambient->setSuffix(QStringLiteral(" °C"));
    m_ambient->setValue(saved.value(
        QStringLiteral("circuitSizing/ambientCelsius"), 30.0).toDouble());
    form->addRow(QStringLiteral("Temperatura ambiente:"), m_ambient);

    m_temperatureFactors = new QLineEdit(this);
    m_temperatureFactors->setText(saved.value(
        QStringLiteral("circuitSizing/temperatureFactors"),
        CorrectionFactors::defaultTemperatureTable()).toString());
    form->addRow(QStringLiteral("Fatores por temperatura (°C=fator):"),
                 m_temperatureFactors);

    m_groupingFactors = new QLineEdit(this);
    m_groupingFactors->setText(saved.value(
        QStringLiteral("circuitSizing/groupingFactors"),
        CorrectionFactors::defaultGroupingTable()).toString());
    form->addRow(QStringLiteral("Fatores por agrupamento (n=fator):"),
                 m_groupingFactors);

    m_deriveGrouping = new QCheckBox(
        QStringLiteral("Contar o agrupamento pelos eletrodutos da planta"), this);
    m_deriveGrouping->setChecked(saved.value(
        QStringLiteral("circuitSizing/deriveGrouping"), true).toBool());
    m_deriveGrouping->setEnabled(hasWiringPlan);
    if (!hasWiringPlan) {
        m_deriveGrouping->setChecked(false);
        m_deriveGrouping->setToolTip(
            QStringLiteral("Gere a fiação para contar o agrupamento pela planta."));
    }
    form->addRow(QString(), m_deriveGrouping);

    m_designMargin = new QDoubleSpinBox(this);
    m_designMargin->setRange(0.0, 100.0);
    m_designMargin->setDecimals(1);
    m_designMargin->setSingleStep(5.0);
    m_designMargin->setValue(saved.value(
        QStringLiteral("circuitSizing/designMarginPercent"), 0.0).toDouble());
    m_designMargin->setSuffix(QStringLiteral(" %"));
    form->addRow(QStringLiteral("Margem sobre a corrente:"), m_designMargin);

    m_minimumLighting = new QDoubleSpinBox(this);
    m_minimumLighting->setRange(0.5, 50.0);
    m_minimumLighting->setDecimals(2);
    m_minimumLighting->setValue(saved.value(
        QStringLiteral("circuitSizing/minimumLighting"), 1.5).toDouble());
    m_minimumLighting->setSuffix(QStringLiteral(" mm²"));
    form->addRow(QStringLiteral("Seção mínima — somente iluminação:"), m_minimumLighting);

    m_minimumOther = new QDoubleSpinBox(this);
    m_minimumOther->setRange(0.5, 50.0);
    m_minimumOther->setDecimals(2);
    m_minimumOther->setValue(saved.value(
        QStringLiteral("circuitSizing/minimumOther"), 2.5).toDouble());
    m_minimumOther->setSuffix(QStringLiteral(" mm²"));
    form->addRow(QStringLiteral("Seção mínima — demais circuitos:"), m_minimumOther);

    m_ampacities = new QLineEdit(this);
    m_ampacities->setText(saved.value(
        QStringLiteral("circuitSizing/ampacities"),
        CircuitSizingAnalyzer::defaultAmpacityTable()).toString());
    m_ampacities->setPlaceholderText(QStringLiteral("seção=capacidade; ..."));
    form->addRow(QStringLiteral("Capacidades — seção=ampères:"), m_ampacities);

    m_breakers = new QLineEdit(this);
    m_breakers->setText(saved.value(
        QStringLiteral("circuitSizing/breakers"),
        CircuitSizingAnalyzer::defaultBreakerTable()).toString());
    m_breakers->setPlaceholderText(QStringLiteral("6;10;16;20;25;..."));
    form->addRow(QStringLiteral("Disjuntores disponíveis (A):"), m_breakers);
    root->addLayout(form);

    addHelpText(root,
                QStringLiteral("A tabela inicial representa o método B1 para cobre com isolação "
                               "de 70 °C, ambiente de 30 °C e dois condutores carregados. "
                               "Informe no fator de correção o produto dos fatores de temperatura, "
                               "agrupamento e demais condições do projeto. As tabelas são editáveis."));
    addHelpText(root,
                hasWiringPlan
                    ? QStringLiteral("A seção sugerida também considera o maior percurso calculado "
                                     "até uma carga e o limite de queda informado.")
                    : QStringLiteral("A fiação ainda não foi gerada. A sugestão usará capacidade "
                                     "de corrente e seção mínima; a queda ficará pendente."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Calcular"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

double CircuitSizingSetupDialog::drawingUnitToMeters() const
{
    return m_drawingUnit->currentData().toDouble();
}

QString CircuitSizingSetupDialog::drawingUnitLabel() const
{
    return m_drawingUnit->currentData(Qt::UserRole + 1).toString();
}

double CircuitSizingSetupDialog::resistivity() const
{
    return m_resistivity->value();
}

double CircuitSizingSetupDialog::voltageDropLimitPercent() const
{
    return m_voltageDropLimit->value();
}

double CircuitSizingSetupDialog::capacityCorrectionFactor() const
{
    return m_capacityCorrection->value();
}

double CircuitSizingSetupDialog::ambientCelsius() const
{
    return m_ambient->value();
}

QString CircuitSizingSetupDialog::temperatureTable() const
{
    return m_temperatureFactors->text();
}

QString CircuitSizingSetupDialog::groupingTable() const
{
    return m_groupingFactors->text();
}

bool CircuitSizingSetupDialog::deriveGroupingFromDrawing() const
{
    return m_deriveGrouping->isChecked();
}

double CircuitSizingSetupDialog::designMarginPercent() const
{
    return m_designMargin->value();
}

double CircuitSizingSetupDialog::minimumLightingSectionSquareMm() const
{
    return m_minimumLighting->value();
}

double CircuitSizingSetupDialog::minimumOtherSectionSquareMm() const
{
    return m_minimumOther->value();
}

QString CircuitSizingSetupDialog::ampacityTable() const
{
    return m_ampacities->text().trimmed();
}

QString CircuitSizingSetupDialog::breakerTable() const
{
    return m_breakers->text().trimmed();
}

void CircuitSizingSetupDialog::saveDefaults() const
{
    QSettings saved = settings();
    saved.setValue(QStringLiteral("materials/drawingUnit"), drawingUnitLabel());
    saved.setValue(QStringLiteral("voltageDrop/resistivity"), resistivity());
    saved.setValue(QStringLiteral("voltageDrop/limitPercent"),
                   voltageDropLimitPercent());
    saved.setValue(QStringLiteral("circuitSizing/ambientCelsius"), ambientCelsius());
    saved.setValue(QStringLiteral("circuitSizing/temperatureFactors"), temperatureTable());
    saved.setValue(QStringLiteral("circuitSizing/groupingFactors"), groupingTable());
    saved.setValue(QStringLiteral("circuitSizing/deriveGrouping"), deriveGroupingFromDrawing());
    saved.setValue(QStringLiteral("circuitSizing/capacityCorrection"),
                   capacityCorrectionFactor());
    saved.setValue(QStringLiteral("circuitSizing/designMarginPercent"),
                   designMarginPercent());
    saved.setValue(QStringLiteral("circuitSizing/minimumLighting"),
                   minimumLightingSectionSquareMm());
    saved.setValue(QStringLiteral("circuitSizing/minimumOther"),
                   minimumOtherSectionSquareMm());
    saved.setValue(QStringLiteral("circuitSizing/ampacities"), ampacityTable());
    saved.setValue(QStringLiteral("circuitSizing/breakers"), breakerTable());
}

CircuitSizingResultsDialog::CircuitSizingResultsDialog(
    const QList<CircuitSizingResult> &results,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Dimensionamento assistido dos circuitos"));
    setMinimumSize(1180, 540);
    resize(1420, 650);

    int currentOk = 0;
    int suggestions = 0;
    int pending = 0;
    for (const CircuitSizingResult &result : results) {
        if (result.currentConfigurationOk) ++currentOk;
        if (result.suggestionAvailable) ++suggestions;
        if (!result.calculated || !result.suggestionAvailable) ++pending;
    }

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *summary = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Cabos e disjuntores</span><br>"
                       "%1 circuito(s) • %2 sugestão(ões) • "
                       "%3 cadastro(s) atendem • %4 pendente(s)")
            .arg(results.size()).arg(suggestions).arg(currentOk).arg(pending),
        this);
    root->addWidget(summary);

    auto *table = new QTableWidget(results.size(), 15, this);
    table->setHorizontalHeaderLabels({QStringLiteral("Circuito"),
                                      QStringLiteral("Descrição"),
                                      QStringLiteral("Carga"),
                                      QStringLiteral("Ib"),
                                      QStringLiteral("Ib + margem"),
                                      QStringLiteral("Percurso"),
                                      QStringLiteral("Cabo atual"),
                                      QStringLiteral("Disj. atual"),
                                      QStringLiteral("Iz atual"),
                                      QStringLiteral("Mín. uso"),
                                      QStringLiteral("Mín. queda"),
                                      QStringLiteral("Cabo sugerido"),
                                      QStringLiteral("Disj. sugerido"),
                                      QStringLiteral("Queda sugerida"),
                                      QStringLiteral("Situação")});
    prepareDashboardTable(table);
    for (int row = 0; row < results.size(); ++row) {
        const CircuitSizingResult &result = results.at(row);
        const QString dash = QStringLiteral("—");
        const QStringList values = {
            result.circuit,
            result.description,
            result.apparentPowerVA > 0.0
                ? QStringLiteral("%1 VA").arg(dashboardNumber(result.apparentPowerVA)) : dash,
            result.designCurrentAmps > 0.0
                ? QStringLiteral("%1 A").arg(dashboardNumber(result.designCurrentAmps)) : dash,
            result.requiredCurrentAmps > 0.0
                ? QStringLiteral("%1 A").arg(dashboardNumber(result.requiredCurrentAmps)) : dash,
            result.pathLengthMeters > 0.0
                ? QStringLiteral("%1 m").arg(dashboardNumber(result.pathLengthMeters)) : dash,
            result.configuredCableSquareMm > 0.0
                ? QStringLiteral("%1 mm²").arg(dashboardNumber(result.configuredCableSquareMm)) : dash,
            result.configuredBreakerAmps > 0.0
                ? QStringLiteral("%1 A").arg(dashboardNumber(result.configuredBreakerAmps)) : dash,
            result.configuredCorrectedAmpacityAmps > 0.0
                ? QStringLiteral("%1 A").arg(dashboardNumber(result.configuredCorrectedAmpacityAmps)) : dash,
            result.minimumUseSectionSquareMm > 0.0
                ? QStringLiteral("%1 mm²").arg(dashboardNumber(result.minimumUseSectionSquareMm)) : dash,
            result.voltageDropCalculated
                ? QStringLiteral("%1 mm²").arg(dashboardNumber(result.minimumVoltageDropSectionSquareMm)) : dash,
            result.suggestionAvailable
                ? QStringLiteral("%1 mm²").arg(dashboardNumber(result.suggestedCableSquareMm)) : dash,
            result.suggestionAvailable
                ? QStringLiteral("%1 A").arg(dashboardNumber(result.suggestedBreakerAmps)) : dash,
            result.suggestionAvailable && result.voltageDropCalculated
                ? QStringLiteral("%1%").arg(dashboardNumber(result.suggestedVoltageDropPercent)) : dash,
            result.status};
        for (int column = 0; column < values.size(); ++column) {
            auto *item = new QTableWidgetItem(values.at(column));
            if (column == 14) {
                item->setBackground(result.currentConfigurationOk
                    ? QColor(QStringLiteral("#e8f5e9"))
                    : (result.suggestionAvailable
                        ? QColor(QStringLiteral("#fff8e1"))
                        : QColor(QStringLiteral("#ffebee"))));
            }
            table->setItem(row, column, item);
        }
    }
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(14, QHeaderView::Stretch);
    root->addWidget(table, 1);

    addHelpText(root,
                QStringLiteral("Aplicar sugestões grava a seção e o disjuntor recomendados nos "
                               "circuitos calculáveis. Revise o método, os fatores e as proteções "
                               "antes de usar os valores na execução da instalação."));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *applyButton = buttons->addButton(
        QStringLiteral("Aplicar sugestões"), QDialogButtonBox::AcceptRole);
    auto *exportButton = buttons->addButton(
        QStringLiteral("Exportar CSV"), QDialogButtonBox::ActionRole);
    applyButton->setEnabled(suggestions > 0);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Fechar"));
    connect(applyButton, &QPushButton::clicked, this, [this]() {
        m_applyRequested = true;
        accept();
    });
    connect(exportButton, &QPushButton::clicked, this, [this]() {
        m_exportRequested = true;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

bool CircuitSizingResultsDialog::exportRequested() const
{
    return m_exportRequested;
}

bool CircuitSizingResultsDialog::applyRequested() const
{
    return m_applyRequested;
}

ConduitSizingSetupDialog::ConduitSizingSetupDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Dimensionar eletrodutos"));
    setMinimumWidth(760);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *title = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Ocupação dos eletrodutos</span><br>"
                       "<span style='color:#607d8b;'>Sugestão de DN para cada trecho calculado da fiação</span>"),
        this);
    root->addWidget(title);

    const QSettings saved = settings();
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_drawingUnit = new QComboBox(this);
    m_drawingUnit->addItem(QStringLiteral("Metros (1 unidade = 1 m)"), 1.0);
    m_drawingUnit->setItemData(0, QStringLiteral("m"), Qt::UserRole + 1);
    m_drawingUnit->addItem(QStringLiteral("Centímetros (100 unidades = 1 m)"), 0.01);
    m_drawingUnit->setItemData(1, QStringLiteral("cm"), Qt::UserRole + 1);
    m_drawingUnit->addItem(QStringLiteral("Milímetros (1000 unidades = 1 m)"), 0.001);
    m_drawingUnit->setItemData(2, QStringLiteral("mm"), Qt::UserRole + 1);
    const QString savedUnit = saved.value(
        QStringLiteral("materials/drawingUnit"), QStringLiteral("m")).toString();
    for (int index = 0; index < m_drawingUnit->count(); ++index) {
        if (m_drawingUnit->itemData(index, Qt::UserRole + 1).toString() == savedUnit) {
            m_drawingUnit->setCurrentIndex(index);
            break;
        }
    }
    form->addRow(QStringLiteral("Unidade usada na planta:"), m_drawingUnit);

    m_fillLimit = new QDoubleSpinBox(this);
    m_fillLimit->setRange(5.0, 80.0);
    m_fillLimit->setDecimals(1);
    m_fillLimit->setSingleStep(1.0);
    m_fillLimit->setValue(saved.value(
        QStringLiteral("conduitSizing/fillLimitPercent"), 40.0).toDouble());
    m_fillLimit->setSuffix(QStringLiteral(" %"));
    form->addRow(QStringLiteral("Limite de ocupação:"), m_fillLimit);

    m_cableAdjustment = new QDoubleSpinBox(this);
    m_cableAdjustment->setRange(0.0, 50.0);
    m_cableAdjustment->setDecimals(1);
    m_cableAdjustment->setSingleStep(1.0);
    m_cableAdjustment->setValue(saved.value(
        QStringLiteral("conduitSizing/cableAdjustmentPercent"), 0.0).toDouble());
    m_cableAdjustment->setSuffix(QStringLiteral(" %"));
    form->addRow(QStringLiteral("Acréscimo no diâmetro do cabo:"), m_cableAdjustment);

    m_sharedTolerance = new QDoubleSpinBox(this);
    m_sharedTolerance->setRange(0.0, 2.0);
    m_sharedTolerance->setDecimals(2);
    m_sharedTolerance->setSingleStep(0.05);
    m_sharedTolerance->setValue(saved.value(
        QStringLiteral("conduitSizing/sharedToleranceMeters"), 0.10).toDouble());
    m_sharedTolerance->setSuffix(QStringLiteral(" m"));
    form->addRow(QStringLiteral("Tolerância de percurso compartilhado:"),
                 m_sharedTolerance);

    m_cableDiameters = new QLineEdit(this);
    m_cableDiameters->setText(saved.value(
        QStringLiteral("conduitSizing/cableDiameters"),
        ConduitSizingAnalyzer::defaultCableDiameterTable()).toString());
    m_cableDiameters->setPlaceholderText(QStringLiteral("seção=diâmetro externo; ..."));
    form->addRow(QStringLiteral("Cabos — seção=Ø externo (mm):"), m_cableDiameters);

    m_conduitDiameters = new QLineEdit(this);
    m_conduitDiameters->setText(saved.value(
        QStringLiteral("conduitSizing/conduitDiameters"),
        ConduitSizingAnalyzer::defaultConduitDiameterTable()).toString());
    m_conduitDiameters->setPlaceholderText(QStringLiteral("DN=diâmetro interno; ..."));
    form->addRow(QStringLiteral("Eletrodutos — DN=Ø interno (mm):"), m_conduitDiameters);
    root->addLayout(form);

    addHelpText(root,
                QStringLiteral("Separe os pares por ponto e vírgula e use vírgula ou ponto decimal. "
                               "Os diâmetros iniciais dos cabos são uma referência para condutor "
                               "unipolar LSHF/A 450/750 V; os eletrodutos usam como referência "
                               "DN20/25/32 com diâmetros internos 15,8/19,4/25,6 mm. "
                               "Substitua os valores pelos dados do fabricante escolhido."));
    addHelpText(root,
                QStringLiteral("Cada ligação calculada é tratada como um eletroduto próprio. "
                               "Retornos e viajantes entram na quantidade do trecho. O limite "
                               "é configurável e deve ser confirmado para o projeto."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Calcular"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

double ConduitSizingSetupDialog::drawingUnitToMeters() const
{
    return m_drawingUnit->currentData().toDouble();
}

QString ConduitSizingSetupDialog::drawingUnitLabel() const
{
    return m_drawingUnit->currentData(Qt::UserRole + 1).toString();
}

double ConduitSizingSetupDialog::fillLimitPercent() const
{
    return m_fillLimit->value();
}

double ConduitSizingSetupDialog::cableDiameterAdjustmentPercent() const
{
    return m_cableAdjustment->value();
}

double ConduitSizingSetupDialog::sharedPathToleranceMeters() const
{
    return m_sharedTolerance->value();
}

QString ConduitSizingSetupDialog::cableDiameterTable() const
{
    return m_cableDiameters->text().trimmed();
}

QString ConduitSizingSetupDialog::conduitDiameterTable() const
{
    return m_conduitDiameters->text().trimmed();
}

void ConduitSizingSetupDialog::saveDefaults() const
{
    QSettings saved = settings();
    saved.setValue(QStringLiteral("materials/drawingUnit"), drawingUnitLabel());
    saved.setValue(QStringLiteral("conduitSizing/fillLimitPercent"),
                   fillLimitPercent());
    saved.setValue(QStringLiteral("conduitSizing/cableAdjustmentPercent"),
                   cableDiameterAdjustmentPercent());
    saved.setValue(QStringLiteral("conduitSizing/sharedToleranceMeters"),
                   sharedPathToleranceMeters());
    saved.setValue(QStringLiteral("conduitSizing/cableDiameters"),
                   cableDiameterTable());
    saved.setValue(QStringLiteral("conduitSizing/conduitDiameters"),
                   conduitDiameterTable());
}

ConduitSizingResultsDialog::ConduitSizingResultsDialog(
    const QList<ConduitSizingResult> &results,
    double fillLimitPercent,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Dimensionamento dos eletrodutos"));
    setMinimumSize(1120, 520);
    resize(1320, 620);

    int overLimit = 0;
    int pending = 0;
    for (const ConduitSizingResult &result : results) {
        if (!result.calculated) ++pending;
        else if (!result.withinLimit) ++overLimit;
    }

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *summary = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Ocupação dos eletrodutos</span><br>"
                       "%1 trecho(s) • limite informado: %2% • "
                       "%3 acima dos DN cadastrados • %4 pendente(s)")
            .arg(results.size())
            .arg(dashboardNumber(fillLimitPercent))
            .arg(overLimit)
            .arg(pending),
        this);
    root->addWidget(summary);

    auto *table = new QTableWidget(results.size(), 15, this);
    table->setHorizontalHeaderLabels({QStringLiteral("Circuito"),
                                      QStringLiteral("Trecho"),
                                      QStringLiteral("Condutores"),
                                      QStringLiteral("Qtd."),
                                      QStringLiteral("Seção"),
                                      QStringLiteral("Ø cabo"),
                                      QStringLiteral("Área ocupada"),
                                      QStringLiteral("Compartilha com"),
                                      QStringLiteral("Área do feixe"),
                                      QStringLiteral("Qtd. no feixe"),
                                      QStringLiteral("DI mínimo"),
                                      QStringLiteral("DN sugerido"),
                                      QStringLiteral("Ocupação"),
                                      QStringLiteral("Comprimento"),
                                      QStringLiteral("Situação")});
    prepareDashboardTable(table);
    for (int row = 0; row < results.size(); ++row) {
        const ConduitSizingResult &result = results.at(row);
        const QString dash = QStringLiteral("—");
        QString nominal = dash;
        if (result.calculated && result.nominalConduitDiameterMm > 0.0) {
            nominal = result.withinLimit
                ? QStringLiteral("DN%1").arg(dashboardNumber(result.nominalConduitDiameterMm))
                : QStringLiteral("> DN%1").arg(dashboardNumber(result.nominalConduitDiameterMm));
        }
        const QStringList values = {
            result.circuit,
            QStringLiteral("%1 → %2").arg(result.fromLabel, result.toLabel),
            result.conductors.isEmpty() ? dash : result.conductors,
            result.conductorCount > 0 ? QString::number(result.conductorCount) : dash,
            result.cableSectionSquareMm > 0.0
                ? QStringLiteral("%1 mm²").arg(dashboardNumber(result.cableSectionSquareMm)) : dash,
            result.cableOuterDiameterMm > 0.0
                ? QStringLiteral("%1 mm").arg(dashboardNumber(result.cableOuterDiameterMm)) : dash,
            result.calculated
                ? QStringLiteral("%1 mm²").arg(dashboardNumber(result.occupiedAreaSquareMm)) : dash,
            result.sharedCircuits.isEmpty() ? dash : result.sharedCircuits.join(QStringLiteral(", ")),
            result.calculated
                ? QStringLiteral("%1 mm²").arg(dashboardNumber(result.bundleOccupiedAreaSquareMm)) : dash,
            result.calculated
                ? QString::number(result.bundleConductorCount) : dash,
            result.calculated
                ? QStringLiteral("%1 mm").arg(dashboardNumber(result.requiredInnerDiameterMm)) : dash,
            nominal,
            result.calculated
                ? QStringLiteral("%1%").arg(dashboardNumber(result.fillPercent)) : dash,
            result.lengthMeters > 0.0
                ? QStringLiteral("%1 m").arg(dashboardNumber(result.lengthMeters)) : dash,
            result.status};
        for (int column = 0; column < values.size(); ++column) {
            auto *item = new QTableWidgetItem(values.at(column));
            if (column == 14) {
                item->setBackground(result.calculated
                    ? (result.withinLimit ? QColor(QStringLiteral("#e8f5e9"))
                                          : QColor(QStringLiteral("#ffebee")))
                    : QColor(QStringLiteral("#fff8e1")));
            }
            table->setItem(row, column, item);
        }
    }
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(11, QHeaderView::Stretch);
    root->addWidget(table, 1);

    addHelpText(root,
                QStringLiteral("O DN é escolhido pela área interna disponível e pelo limite informado. "
                               "Linhas com ‘> DN’ precisam de outro diâmetro cadastrado ou de revisão "
                               "dos condutores. Confirme os dados dimensionais do produto utilizado."));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *exportButton = buttons->addButton(
        QStringLiteral("Exportar CSV"), QDialogButtonBox::ActionRole);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Fechar"));
    connect(exportButton, &QPushButton::clicked, this, [this]() {
        m_exportRequested = true;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

bool ConduitSizingResultsDialog::exportRequested() const
{
    return m_exportRequested;
}

RoomRequirementsSetupDialog::RoomRequirementsSetupDialog(
    const QList<ElectricalPoint> &points,
    const QList<RoomConfig> &rooms,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Verificar ambientes"));
    setMinimumSize(860, 560);
    resize(980, 650);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *title = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Requisitos por ambiente</span><br>"
                       "<span style='color:#607d8b;'>Informe as dimensões e confira os pontos lançados na planta</span>"),
        this);
    root->addWidget(title);

    QMap<QString, RoomConfig> savedRoomByKey;
    for (const RoomConfig &room : rooms) {
        if (!room.name.trimmed().isEmpty()) {
            savedRoomByKey.insert(room.name.trimmed().toUpper(), room);
        }
    }
    QMap<QString, RoomConfig> roomByKey;
    for (const ElectricalPoint &point : points) {
        const QString name = point.room.trimmed();
        if (name.isEmpty()) continue;
        const QString key = name.toUpper();
        if (roomByKey.contains(key)) continue;
        RoomConfig room = savedRoomByKey.value(key);
        if (room.name.isEmpty()) {
            room.name = name;
            room.category = RoomRequirementsAnalyzer::inferCategory(name);
        }
        roomByKey.insert(key, room);
    }

    m_rooms = new QTableWidget(roomByKey.size(), 4, this);
    m_rooms->setHorizontalHeaderLabels({QStringLiteral("Ambiente"),
                                        QStringLiteral("Categoria"),
                                        QStringLiteral("Área (m²)"),
                                        QStringLiteral("Perímetro (m)")});
    m_rooms->verticalHeader()->setVisible(false);
    m_rooms->setAlternatingRowColors(true);
    m_rooms->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_rooms->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_rooms->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_rooms->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_rooms->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_rooms->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);

    int row = 0;
    for (const RoomConfig &room : roomByKey) {
        m_rooms->setItem(row, 0, new QTableWidgetItem(room.name));
        auto *category = new QComboBox(m_rooms);
        category->addItem(QStringLiteral("Ambiente geral"), QStringLiteral("GENERAL"));
        category->addItem(QStringLiteral("Cozinha, copa ou serviço"), QStringLiteral("SERVICE"));
        category->addItem(QStringLiteral("Banheiro ou lavabo"), QStringLiteral("BATHROOM"));
        category->addItem(QStringLiteral("Varanda ou sacada"), QStringLiteral("BALCONY"));
        const int categoryIndex = category->findData(room.category.trimmed().toUpper());
        category->setCurrentIndex(categoryIndex >= 0 ? categoryIndex : 0);
        m_rooms->setCellWidget(row, 1, category);

        auto *area = new QDoubleSpinBox(m_rooms);
        area->setRange(0.0, 100000.0);
        area->setDecimals(2);
        area->setSingleStep(0.5);
        area->setSuffix(QStringLiteral(" m²"));
        area->setSpecialValueText(QStringLiteral("Informar"));
        area->setValue(room.areaSquareMeters);
        m_rooms->setCellWidget(row, 2, area);

        auto *perimeter = new QDoubleSpinBox(m_rooms);
        perimeter->setRange(0.0, 100000.0);
        perimeter->setDecimals(2);
        perimeter->setSingleStep(0.5);
        perimeter->setSuffix(QStringLiteral(" m"));
        perimeter->setSpecialValueText(QStringLiteral("Informar"));
        perimeter->setValue(room.perimeterMeters);
        m_rooms->setCellWidget(row, 3, perimeter);
        ++row;
    }
    root->addWidget(m_rooms, 1);

    const QSettings saved = settings();
    auto *rulesGroup = new QGroupBox(QStringLiteral("Parâmetros de verificação"), this);
    auto *rulesForm = new QFormLayout(rulesGroup);
    rulesForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    const auto createRule = [this](double minimum, double maximum,
                                   double value, double step,
                                   const QString &suffix) {
        auto *spin = new QDoubleSpinBox(this);
        spin->setRange(minimum, maximum);
        spin->setDecimals(2);
        spin->setSingleStep(step);
        spin->setValue(value);
        spin->setSuffix(suffix);
        return spin;
    };
    m_smallRoomArea = createRule(
        0.1, 100.0,
        saved.value(QStringLiteral("rooms/smallRoomArea"), 6.0).toDouble(),
        0.5, QStringLiteral(" m²"));
    m_generalOutletSpacing = createRule(
        0.1, 50.0,
        saved.value(QStringLiteral("rooms/generalOutletSpacing"), 5.0).toDouble(),
        0.5, QStringLiteral(" m"));
    m_serviceOutletSpacing = createRule(
        0.1, 50.0,
        saved.value(QStringLiteral("rooms/serviceOutletSpacing"), 3.5).toDouble(),
        0.5, QStringLiteral(" m"));
    m_lightingBaseArea = createRule(
        0.1, 100.0,
        saved.value(QStringLiteral("rooms/lightingBaseArea"), 6.0).toDouble(),
        0.5, QStringLiteral(" m²"));
    m_lightingAdditionalArea = createRule(
        0.1, 100.0,
        saved.value(QStringLiteral("rooms/lightingAdditionalArea"), 4.0).toDouble(),
        0.5, QStringLiteral(" m²"));
    rulesForm->addRow(QStringLiteral("Limite de ambiente pequeno:"), m_smallRoomArea);
    rulesForm->addRow(QStringLiteral("Uma TUG a cada, em ambiente geral:"), m_generalOutletSpacing);
    rulesForm->addRow(QStringLiteral("Uma TUG a cada, em cozinha/serviço:"), m_serviceOutletSpacing);
    rulesForm->addRow(QStringLiteral("Área-base da carga de iluminação:"), m_lightingBaseArea);
    rulesForm->addRow(QStringLiteral("Incremento completo de área:"), m_lightingAdditionalArea);
    root->addWidget(rulesGroup);

    addHelpText(root,
                QStringLiteral("Os ambientes vêm do campo Ambiente dos pontos. Área e perímetro "
                               "ficam gravados neste DXF. Os parâmetros iniciais servem para "
                               "verificação assistida e podem ser alterados conforme o critério adotado."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Salvar e verificar"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

QList<RoomConfig> RoomRequirementsSetupDialog::roomConfigs() const
{
    QList<RoomConfig> result;
    for (int row = 0; row < m_rooms->rowCount(); ++row) {
        const QTableWidgetItem *nameItem = m_rooms->item(row, 0);
        auto *category = qobject_cast<QComboBox *>(m_rooms->cellWidget(row, 1));
        auto *area = qobject_cast<QDoubleSpinBox *>(m_rooms->cellWidget(row, 2));
        auto *perimeter = qobject_cast<QDoubleSpinBox *>(m_rooms->cellWidget(row, 3));
        if (!nameItem || !category || !area || !perimeter) continue;
        RoomConfig room;
        room.name = nameItem->text().trimmed();
        room.category = category->currentData().toString();
        room.areaSquareMeters = area->value();
        room.perimeterMeters = perimeter->value();
        result.append(room);
    }
    return result;
}

RoomRequirementRules RoomRequirementsSetupDialog::rules() const
{
    RoomRequirementRules result;
    result.smallRoomAreaSquareMeters = m_smallRoomArea->value();
    result.generalOutletSpacingMeters = m_generalOutletSpacing->value();
    result.serviceOutletSpacingMeters = m_serviceOutletSpacing->value();
    result.lightingBaseAreaSquareMeters = m_lightingBaseArea->value();
    result.lightingAdditionalAreaSquareMeters = m_lightingAdditionalArea->value();
    return result;
}

void RoomRequirementsSetupDialog::saveDefaults() const
{
    const RoomRequirementRules current = rules();
    QSettings saved = settings();
    saved.setValue(QStringLiteral("rooms/smallRoomArea"),
                   current.smallRoomAreaSquareMeters);
    saved.setValue(QStringLiteral("rooms/generalOutletSpacing"),
                   current.generalOutletSpacingMeters);
    saved.setValue(QStringLiteral("rooms/serviceOutletSpacing"),
                   current.serviceOutletSpacingMeters);
    saved.setValue(QStringLiteral("rooms/lightingBaseArea"),
                   current.lightingBaseAreaSquareMeters);
    saved.setValue(QStringLiteral("rooms/lightingAdditionalArea"),
                   current.lightingAdditionalAreaSquareMeters);
}

RoomRequirementsResultsDialog::RoomRequirementsResultsDialog(
    const RoomRequirementsAnalysis &analysis,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Verificação dos ambientes"));
    setMinimumSize(1120, 520);
    resize(1320, 620);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *summary = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Verificação dos ambientes</span><br>"
                       "%1 ambiente(s) • %2 atendem • %3 pendente(s) de dimensões • "
                       "faltam %4 iluminação e %5 tomada(s)")
            .arg(analysis.results.size())
            .arg(analysis.compliantRoomCount)
            .arg(analysis.pendingRoomCount)
            .arg(analysis.missingLightingPoints)
            .arg(analysis.missingOutletPoints),
        this);
    root->addWidget(summary);

    auto *table = new QTableWidget(analysis.results.size(), 11, this);
    table->setHorizontalHeaderLabels({QStringLiteral("Ambiente"),
                                      QStringLiteral("Categoria"),
                                      QStringLiteral("Área"),
                                      QStringLiteral("Perímetro"),
                                      QStringLiteral("Ilum. lançada"),
                                      QStringLiteral("Ilum. mínima"),
                                      QStringLiteral("TUG lançada"),
                                      QStringLiteral("TUG mínima"),
                                      QStringLiteral("Carga ilum."),
                                      QStringLiteral("Carga TUG"),
                                      QStringLiteral("Situação")});
    prepareDashboardTable(table);
    for (int row = 0; row < analysis.results.size(); ++row) {
        const RoomRequirementResult &result = analysis.results.at(row);
        const QString dash = QStringLiteral("—");
        const QStringList values = {
            result.room,
            RoomRequirementsAnalyzer::categoryLabel(result.category),
            result.areaSquareMeters > 0.0
                ? QStringLiteral("%1 m²").arg(dashboardNumber(result.areaSquareMeters, 2)) : dash,
            result.perimeterMeters > 0.0
                ? QStringLiteral("%1 m").arg(dashboardNumber(result.perimeterMeters, 2)) : dash,
            QString::number(result.installedLightingPoints),
            result.configured ? QString::number(result.requiredLightingPoints) : dash,
            QString::number(result.installedOutletPoints),
            result.configured ? QString::number(result.requiredOutletPoints) : dash,
            result.configured
                ? QStringLiteral("%1 VA").arg(dashboardNumber(result.referenceLightingLoadVA)) : dash,
            result.configured
                ? QStringLiteral("%1 VA").arg(dashboardNumber(result.referenceOutletLoadVA)) : dash,
            result.status};
        for (int column = 0; column < values.size(); ++column) {
            auto *item = new QTableWidgetItem(values.at(column));
            if (column == 10) {
                item->setBackground(!result.configured
                    ? QColor(QStringLiteral("#fff8e1"))
                    : (result.meetsRequirements
                           ? QColor(QStringLiteral("#e8f5e9"))
                           : QColor(QStringLiteral("#ffebee"))));
            }
            table->setItem(row, column, item);
        }
    }
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(10, QHeaderView::Stretch);
    root->addWidget(table, 1);

    addHelpText(root,
                QStringLiteral("A carga de iluminação de referência começa em 100 VA na área-base "
                               "e acrescenta 60 VA para cada incremento completo configurado. "
                               "Em cozinha/serviço, as três primeiras TUG usam 600 VA e as demais 100 VA; "
                               "banheiro usa 600 VA e os demais ambientes 100 VA por TUG mínima."));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *exportButton = buttons->addButton(
        QStringLiteral("Exportar CSV"), QDialogButtonBox::ActionRole);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Fechar"));
    connect(exportButton, &QPushButton::clicked, this, [this]() {
        m_exportRequested = true;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

bool RoomRequirementsResultsDialog::exportRequested() const
{
    return m_exportRequested;
}
RoomAnnotationSetupDialog::RoomAnnotationSetupDialog(
    double drawingUnitToMeters,
    QWidget *parent)
    : QDialog(parent),
      m_drawingUnitToMeters(std::max(1.0e-9, drawingUnitToMeters))
{
    setWindowTitle(QStringLiteral("Gerar etiquetas de ambientes"));
    setMinimumWidth(590);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *title = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Etiquetas de área dos ambientes</span><br>"
                       "<span style='color:#607d8b;'>Atualizar as medidas exibidas diretamente na planta</span>"),
        this);
    root->addWidget(title);

    const QSettings saved = settings();
    auto *form = new QFormLayout;
    m_textHeight = new QDoubleSpinBox(this);
    m_textHeight->setRange(0.001, 1000000.0);
    m_textHeight->setDecimals(3);
    m_textHeight->setSingleStep(0.05 / m_drawingUnitToMeters);
    m_textHeight->setSuffix(QStringLiteral(" unidades"));
    const double savedHeightMeters = saved.value(
        QStringLiteral("roomAnnotations/textHeightMeters"), 0.15).toDouble();
    m_textHeight->setValue(savedHeightMeters / m_drawingUnitToMeters);
    form->addRow(QStringLiteral("Altura do texto:"), m_textHeight);
    root->addLayout(form);

    m_includePerimeter = new QCheckBox(
        QStringLiteral("Incluir o perímetro ao lado da área"), this);
    m_includePerimeter->setChecked(saved.value(
        QStringLiteral("roomAnnotations/includePerimeter"), false).toBool());
    root->addWidget(m_includePerimeter);

    addHelpText(root,
                QStringLiteral("A etiqueta será posicionada abaixo do TEXT ou MTEXT do ambiente. "
                               "Ao gerar novamente, a camada de etiquetas anterior é substituída "
                               "para não duplicar valores."));
    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Preparar etiquetas"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

double RoomAnnotationSetupDialog::textHeight() const
{
    return m_textHeight->value();
}

bool RoomAnnotationSetupDialog::includePerimeter() const
{
    return m_includePerimeter->isChecked();
}

void RoomAnnotationSetupDialog::saveDefaults() const
{
    QSettings saved = settings();
    saved.setValue(QStringLiteral("roomAnnotations/textHeightMeters"),
                   textHeight() * m_drawingUnitToMeters);
    saved.setValue(QStringLiteral("roomAnnotations/includePerimeter"),
                   includePerimeter());
}
RoomMeasurementSetupDialog::RoomMeasurementSetupDialog(
    const QList<DrawingPolyline> &polylines,
    const QStringList &wallLayers,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Medir ambientes na planta"));
    setMinimumWidth(640);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *title = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Medir ambientes</span><br>"
                       "<span style='color:#607d8b;'>Reconhecer limites e calcular área e perímetro</span>"),
        this);
    root->addWidget(title);

    const QSettings saved = settings();
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_boundaryMode = new QComboBox(this);
    m_boundaryMode->addItems({QStringLiteral("Automático pelas linhas das paredes"),
                              QStringLiteral("Usar contornos fechados existentes")});
    m_boundaryMode->setCurrentIndex(saved.value(QStringLiteral("roomMeasurement/automaticBoundaries"), true).toBool() ? 0 : 1);
    form->addRow(QStringLiteral("Como medir:"), m_boundaryMode);
    m_closeOpenings = new QCheckBox(QStringLiteral("Sugerir fechamento de vãos alinhados"), this);
    m_closeOpenings->setChecked(saved.value(QStringLiteral("roomMeasurement/closeAlignedOpenings"), true).toBool());
    m_closeOpenings->setToolTip(QStringLiteral("Sugere ligações de até 1,20 m entre trechos alinhados. Confira os tracejados na prévia."));
    form->addRow(m_closeOpenings);

    m_drawingUnit = new QComboBox(this);
    m_drawingUnit->addItem(QStringLiteral("metros (1 unidade = 1 m)"), 1.0);
    m_drawingUnit->addItem(QStringLiteral("centímetros (100 unidades = 1 m)"), 0.01);
    m_drawingUnit->addItem(QStringLiteral("milímetros (1000 unidades = 1 m)"), 0.001);
    const double savedFactor = saved.value(
        QStringLiteral("roomMeasurement/unitToMeters"), 1.0).toDouble();
    for (int index = 0; index < m_drawingUnit->count(); ++index) {
        if (std::abs(m_drawingUnit->itemData(index).toDouble() - savedFactor) < 1.0e-10) {
            m_drawingUnit->setCurrentIndex(index);
            break;
        }
    }
    form->addRow(QStringLiteral("Unidade usada na planta:"), m_drawingUnit);

    m_layerFilter = new QComboBox(this);
    m_layerFilter->addItem(QStringLiteral("Todas as camadas"), QString());
    QSet<QString> uniqueLayers;
    for (const QString &layer : wallLayers) uniqueLayers.insert(layer);
    for (const DrawingPolyline &polyline : polylines) {
        const QString layer = polyline.layer.trimmed();
        if (!layer.isEmpty() &&
            (!layer.toUpper().startsWith(QStringLiteral("ELECTRICAD_")) ||
             layer.compare(ElectricalModel::roomContoursLayer(),
                           Qt::CaseInsensitive) == 0)) {
            uniqueLayers.insert(layer);
        }
    }
    QStringList layers = uniqueLayers.values();
    layers.sort(Qt::CaseInsensitive);
    for (const QString &layer : layers) m_layerFilter->addItem(layer, layer);
    const QString savedLayer = saved.value(
        QStringLiteral("roomMeasurement/layerFilter")).toString();
    const int layerIndex = m_layerFilter->findData(savedLayer);
    if (layerIndex >= 0) m_layerFilter->setCurrentIndex(layerIndex);
    auto *layerLabel = new QLabel(this);
    form->addRow(layerLabel, m_layerFilter);
    const auto updateMode = [this, layerLabel]() {
        const bool automatic = m_boundaryMode->currentIndex() == 0;
        layerLabel->setText(automatic ? QStringLiteral("Camada das paredes:") : QStringLiteral("Camada dos contornos:"));
        m_closeOpenings->setEnabled(automatic);
    };
    connect(m_boundaryMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [updateMode](int) { updateMode(); });
    updateMode();

    m_minimumArea = new QDoubleSpinBox(this);
    m_minimumArea->setRange(0.01, 1000000.0);
    m_minimumArea->setDecimals(2);
    m_minimumArea->setSuffix(QStringLiteral(" m²"));
    m_minimumArea->setValue(saved.value(
        QStringLiteral("roomMeasurement/minimumArea"), 0.5).toDouble());
    form->addRow(QStringLiteral("Área mínima aceita:"), m_minimumArea);

    m_maximumArea = new QDoubleSpinBox(this);
    m_maximumArea->setRange(0.01, 1000000.0);
    m_maximumArea->setDecimals(2);
    m_maximumArea->setSuffix(QStringLiteral(" m²"));
    m_maximumArea->setValue(saved.value(
        QStringLiteral("roomMeasurement/maximumArea"), 10000.0).toDouble());
    form->addRow(QStringLiteral("Área máxima aceita:"), m_maximumArea);

    m_additionalRoomNames = new QLineEdit(this);
    m_additionalRoomNames->setPlaceholderText(
        QStringLiteral("Ex.: Área gourmet, Ateliê, Sala de jogos"));
    m_additionalRoomNames->setText(saved.value(
        QStringLiteral("roomDetection/additionalNames")).toString());
    form->addRow(QStringLiteral("Outros nomes separados por vírgula:"),
                 m_additionalRoomNames);
    root->addLayout(form);

    m_onlyWithoutDimensions = new QCheckBox(
        QStringLiteral("Medir somente ambientes ainda sem área e perímetro"), this);
    m_onlyWithoutDimensions->setChecked(saved.value(
        QStringLiteral("roomMeasurement/onlyWithoutDimensions"), true).toBool());
    root->addWidget(m_onlyWithoutDimensions);

    addHelpText(root,
                QStringLiteral("No modo automático, escolha a camada das faces internas das paredes: "
                               "linhas soltas e segmentos retos de polilinhas podem formar os limites. "
                               "Não é preciso fechar cada cômodo manualmente. O nome em TEXT/MTEXT deve ficar dentro dele. "
                               "Vãos alinhados de até 1,20 m podem receber fechamento virtual, destacado para revisão. "
                               "Arcos e paredes dentro de blocos não são reconstruídos. "
                               "Os valores só são gravados depois da revisão na próxima janela."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Calcular medidas"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
        if (m_boundaryMode->currentIndex() == 0 &&
            (m_layerFilter->currentData().toString().isEmpty() ||
             m_layerFilter->currentData().toString().startsWith(QStringLiteral("ELECTRICAD_"), Qt::CaseInsensitive))) {
            QMessageBox::information(this, windowTitle(), QStringLiteral("Escolha uma camada da arquitetura que contenha as paredes."));
            return;
        }
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

RoomMeasurementRules RoomMeasurementSetupDialog::rules() const
{
    RoomMeasurementRules result;
    result.automaticBoundaries = m_boundaryMode->currentIndex() == 0;
    result.closeAlignedOpenings = m_closeOpenings->isChecked();
    result.drawingUnitToMeters = m_drawingUnit->currentData().toDouble();
    result.drawingUnitLabel = m_drawingUnit->currentText();
    result.layerFilter = m_layerFilter->currentData().toString();
    result.onlyRoomsWithoutDimensions = m_onlyWithoutDimensions->isChecked();
    result.minimumAreaSquareMeters = m_minimumArea->value();
    result.maximumAreaSquareMeters = std::max(
        result.minimumAreaSquareMeters, m_maximumArea->value());
    result.additionalRoomNames = m_additionalRoomNames->text().split(
        QRegularExpression(QStringLiteral("[,;]+")), Qt::SkipEmptyParts);
    for (QString &name : result.additionalRoomNames) name = name.trimmed();
    return result;
}

void RoomMeasurementSetupDialog::saveDefaults() const
{
    const RoomMeasurementRules current = rules();
    QSettings saved = settings();
    saved.setValue(QStringLiteral("roomMeasurement/automaticBoundaries"), current.automaticBoundaries);
    saved.setValue(QStringLiteral("roomMeasurement/closeAlignedOpenings"), current.closeAlignedOpenings);
    saved.setValue(QStringLiteral("roomMeasurement/unitToMeters"),
                   current.drawingUnitToMeters);
    saved.setValue(QStringLiteral("roomMeasurement/layerFilter"),
                   current.layerFilter);
    saved.setValue(QStringLiteral("roomMeasurement/onlyWithoutDimensions"),
                   current.onlyRoomsWithoutDimensions);
    saved.setValue(QStringLiteral("roomMeasurement/minimumArea"),
                   current.minimumAreaSquareMeters);
    saved.setValue(QStringLiteral("roomMeasurement/maximumArea"),
                   current.maximumAreaSquareMeters);
    saved.setValue(QStringLiteral("roomDetection/additionalNames"),
                   current.additionalRoomNames.join(QStringLiteral(", ")));
}

// A prévia usa a mesma geometria da medição. Ela não desenha entidades no DXF.
class RoomBoundaryPreview final : public QWidget
{
public:
    explicit RoomBoundaryPreview(const RoomMeasurementResult &result, QWidget *parent)
        : QWidget(parent), m_result(result) { setMinimumHeight(205); }
    void selectRow(int row) { m_row = row; update(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), QColor(QStringLiteral("#101e2a")));
        const auto *selected = m_row >= 0 && m_row < m_result.measurements.size()
            ? &m_result.measurements.at(m_row) : nullptr;
        QList<QPointF> extent;
        if (selected && selected->hasContour)
            extent = m_result.detectedContours.at(selected->contourIndex).vertices;
        else for (const auto &s : m_result.boundarySegments) extent << s.start << s.end;
        if (extent.isEmpty()) {
            painter.setPen(Qt::white);
            painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("Nenhuma linha encontrada na camada escolhida"));
            return;
        }
        double left = extent.first().x(), right = left, bottom = extent.first().y(), top = bottom;
        for (const auto &p : extent) {
            left = std::min(left, p.x()); right = std::max(right, p.x());
            bottom = std::min(bottom, p.y()); top = std::max(top, p.y());
        }
        const double span = std::max({right - left, top - bottom, 1e-6});
        left -= span * 0.06; right += span * 0.06; bottom -= span * 0.06; top += span * 0.06;
        const QRectF canvas(12, 28, width() - 24, height() - 52);
        const double scale = std::min(canvas.width() / (right - left), canvas.height() / (top - bottom));
        const auto map = [=](QPointF p) {
            return canvas.center() + QPointF((p.x() - (left + right) * 0.5) * scale,
                                             ((bottom + top) * 0.5 - p.y()) * scale);
        };
        painter.save(); painter.setClipRect(canvas);
        painter.setPen(QPen(QColor(QStringLiteral("#80909d")), 1));
        for (const auto &s : m_result.boundarySegments) painter.drawLine(map(s.start), map(s.end));
        for (int i = 0; i < m_result.measurements.size(); ++i) {
            const auto &measurement = m_result.measurements.at(i);
            if (!measurement.hasContour || (selected && selected->hasContour && i != m_row)) continue;
            QPolygonF polygon;
            for (const auto &p : m_result.detectedContours.at(measurement.contourIndex).vertices) polygon << map(p);
            QColor color(measurement.recommended ? QStringLiteral("#4ed3a3") : QStringLiteral("#ffc268"));
            painter.setPen(QPen(color, 2)); color.setAlpha(40); painter.setBrush(color);
            painter.drawPolygon(polygon); painter.setBrush(Qt::NoBrush);
        }
        painter.setPen(QPen(QColor(QStringLiteral("#ffae42")), 3, Qt::DashLine));
        for (const auto &gap : m_result.inferredSegments) painter.drawLine(map(gap.start), map(gap.end));
        painter.setPen(Qt::white);
        for (const auto &label : m_result.candidates) painter.drawText(map(QPointF(label.x, label.y)), label.room);
        painter.restore(); painter.setPen(Qt::white);
        painter.drawText(QRect(12, 4, width() - 24, 20), Qt::AlignLeft | Qt::AlignVCenter,
            selected ? selected->room : QStringLiteral("Selecione uma linha da tabela para aproximar o cômodo"));
        painter.setPen(QColor(QStringLiteral("#ffc268")));
        painter.drawText(QRect(12, height() - 22, width() - 24, 20), Qt::AlignLeft | Qt::AlignVCenter,
            QStringLiteral("Tracejado laranja: fechamento sugerido de vão — confira antes de aplicar"));
    }

private:
    RoomMeasurementResult m_result;
    int m_row {-1};
};

RoomMeasurementResultsDialog::RoomMeasurementResultsDialog(
    const RoomMeasurementResult &result,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Medidas dos ambientes"));
    setMinimumSize(1050, 570);
    resize(1240, 680);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *summary = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Prévia das medidas</span><br>"
                       "%1 contorno(s) válido(s) • %2 recomendação(ões) • "
                       "%3 ambígua(s) • %4 sem contorno • %5 já medida(s) ignorada(s)")
            .arg(result.closedContourCount)
            .arg(result.recommendedRoomCount)
            .arg(result.ambiguousRoomCount)
            .arg(result.unmatchedRoomCount)
            .arg(result.ignoredMeasuredRoomCount),
        this);
    root->addWidget(summary);

    m_measurements = new QTableWidget(result.measurements.size(), 9, this);
    m_measurements->setHorizontalHeaderLabels({
        QStringLiteral("Aplicar"), QStringLiteral("Ambiente"),
        QStringLiteral("Camada"), QStringLiteral("Vértices"),
        QStringLiteral("Área medida"), QStringLiteral("Perímetro medido"),
        QStringLiteral("Área atual"), QStringLiteral("Perímetro atual"),
        QStringLiteral("Situação")});
    prepareDashboardTable(m_measurements);
    for (int row = 0; row < result.measurements.size(); ++row) {
        const RoomContourMeasurement &measurement = result.measurements.at(row);
        auto *applyItem = new QTableWidgetItem;
        applyItem->setData(Qt::UserRole, row);
        if (measurement.hasContour) {
            applyItem->setFlags(applyItem->flags() | Qt::ItemIsUserCheckable);
            applyItem->setCheckState(measurement.recommended
                                         ? Qt::Checked : Qt::Unchecked);
        } else {
            applyItem->setFlags(applyItem->flags() & ~Qt::ItemIsEnabled);
            applyItem->setText(QStringLiteral("—"));
        }
        m_measurements->setItem(row, 0, applyItem);
        const QString dash = QStringLiteral("—");
        const QStringList values = {
            measurement.room,
            measurement.contourLayer.isEmpty() ? dash : measurement.contourLayer,
            measurement.hasContour ? QString::number(measurement.vertexCount) : dash,
            measurement.hasContour
                ? QStringLiteral("%1 m²").arg(dashboardNumber(
                      measurement.areaSquareMeters, 3)) : dash,
            measurement.hasContour
                ? QStringLiteral("%1 m").arg(dashboardNumber(
                      measurement.perimeterMeters, 3)) : dash,
            measurement.currentAreaSquareMeters > 0.0
                ? QStringLiteral("%1 m²").arg(dashboardNumber(
                      measurement.currentAreaSquareMeters, 3)) : dash,
            measurement.currentPerimeterMeters > 0.0
                ? QStringLiteral("%1 m").arg(dashboardNumber(
                      measurement.currentPerimeterMeters, 3)) : dash,
            measurement.status};
        for (int column = 0; column < values.size(); ++column) {
            auto *item = new QTableWidgetItem(values.at(column));
            if (column == 7) {
                item->setBackground(!measurement.hasContour
                    ? QColor(QStringLiteral("#ffebee"))
                    : (measurement.recommended
                           ? QColor(QStringLiteral("#e8f5e9"))
                           : QColor(QStringLiteral("#fff8e1"))));
            }
            m_measurements->setItem(row, column + 1, item);
        }
    }
    m_measurements->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_measurements->horizontalHeader()->setSectionResizeMode(8, QHeaderView::Stretch);
    if (result.automaticBoundaries) {
        auto *preview = new RoomBoundaryPreview(result, this);
        root->addWidget(preview, 1);
        connect(m_measurements, &QTableWidget::currentCellChanged, this,
                [preview](int row, int, int, int) { preview->selectRow(row); });
    }
    root->addWidget(m_measurements, 1);

    addHelpText(root,
                QStringLiteral("Linhas verdes estão prontas para aplicar. Linhas amarelas precisam de revisão "
                               "por fechamento sugerido, contornos internos ou mais de um nome; ficam desmarcadas. "
                               "Confira principalmente a unidade e a camada antes de gravar."));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *exportButton = buttons->addButton(
        QStringLiteral("Exportar CSV"), QDialogButtonBox::ActionRole);
    auto *applyButton = buttons->addButton(
        QStringLiteral("Aplicar selecionados"), QDialogButtonBox::AcceptRole);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Fechar sem aplicar"));
    connect(exportButton, &QPushButton::clicked, this, [this]() {
        m_exportRequested = true;
        accept();
    });
    connect(applyButton, &QPushButton::clicked, this, [this]() {
        m_applyRequested = true;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

QSet<int> RoomMeasurementResultsDialog::selectedMeasurementRows() const
{
    QSet<int> result;
    for (int row = 0; row < m_measurements->rowCount(); ++row) {
        const QTableWidgetItem *item = m_measurements->item(row, 0);
        if (item && item->checkState() == Qt::Checked) {
            result.insert(item->data(Qt::UserRole).toInt());
        }
    }
    return result;
}

bool RoomMeasurementResultsDialog::applyRequested() const
{
    return m_applyRequested;
}

bool RoomMeasurementResultsDialog::exportRequested() const
{
    return m_exportRequested;
}
RoomDetectionSetupDialog::RoomDetectionSetupDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Detectar ambientes na planta"));
    setMinimumWidth(590);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *title = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Detectar textos de ambientes</span><br>"
                       "<span style='color:#607d8b;'>Associar os pontos aos nomes escritos na planta</span>"),
        this);
    root->addWidget(title);

    const QSettings saved = settings();
    auto *form = new QFormLayout;
    m_maximumDistance = new QDoubleSpinBox(this);
    m_maximumDistance->setRange(0.01, 1000000.0);
    m_maximumDistance->setDecimals(3);
    m_maximumDistance->setSingleStep(1.0);
    m_maximumDistance->setSuffix(QStringLiteral(" unidades"));
    m_maximumDistance->setValue(
        saved.value(QStringLiteral("roomDetection/maximumDistance"), 15.0).toDouble());
    form->addRow(QStringLiteral("Distância máxima até o texto:"), m_maximumDistance);
    m_additionalRoomNames = new QLineEdit(this);
    m_additionalRoomNames->setPlaceholderText(
        QStringLiteral("Ex.: Área gourmet, Ateliê, Sala de jogos"));
    m_additionalRoomNames->setText(
        saved.value(QStringLiteral("roomDetection/additionalNames")).toString());
    form->addRow(QStringLiteral("Outros nomes separados por vírgula:"),
                 m_additionalRoomNames);
    root->addLayout(form);

    m_onlyUnassigned = new QCheckBox(
        QStringLiteral("Analisar somente pontos que ainda não têm ambiente"), this);
    m_onlyUnassigned->setChecked(
        saved.value(QStringLiteral("roomDetection/onlyUnassigned"), true).toBool());
    root->addWidget(m_onlyUnassigned);

    addHelpText(root,
                QStringLiteral("A distância usa a unidade do próprio desenho. O plugin reconhece "
                               "nomes usuais como cozinha, sala, quarto, banho, lavanderia, corredor "
                               "e garagem em entidades TEXT ou MTEXT. A próxima janela permite "
                               "desmarcar qualquer associação antes de aplicar."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Ler textos da planta"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

RoomDetectionRules RoomDetectionSetupDialog::rules() const
{
    RoomDetectionRules result;
    result.maximumDistance = m_maximumDistance->value();
    result.onlyUnassignedPoints = m_onlyUnassigned->isChecked();
    result.additionalRoomNames = m_additionalRoomNames->text().split(
        QRegularExpression(QStringLiteral("[,;]+")), Qt::SkipEmptyParts);
    for (QString &name : result.additionalRoomNames) name = name.trimmed();
    return result;
}

void RoomDetectionSetupDialog::saveDefaults() const
{
    const RoomDetectionRules current = rules();
    QSettings saved = settings();
    saved.setValue(QStringLiteral("roomDetection/maximumDistance"),
                   current.maximumDistance);
    saved.setValue(QStringLiteral("roomDetection/onlyUnassigned"),
                   current.onlyUnassignedPoints);
    saved.setValue(QStringLiteral("roomDetection/additionalNames"),
                   current.additionalRoomNames.join(QStringLiteral(", ")));
}

RoomDetectionResultsDialog::RoomDetectionResultsDialog(
    const RoomDetectionResult &result,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Ambientes detectados"));
    setMinimumSize(1050, 590);
    resize(1240, 700);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *summary = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Prévia dos ambientes</span><br>"
                       "%1 texto(s) reconhecido(s) • %2 recomendação(ões) • "
                       "%3 ambígua(s) • %4 sem correspondência")
            .arg(result.candidates.size())
            .arg(result.recommendedPointCount)
            .arg(result.ambiguousPointCount)
            .arg(result.unmatchedPointCount),
        this);
    root->addWidget(summary);

    auto *tabs = new QTabWidget(this);
    m_assignments = new QTableWidget(result.assignments.size(), 9, tabs);
    m_assignments->setHorizontalHeaderLabels({QStringLiteral("Aplicar"),
                                              QStringLiteral("Ponto"),
                                              QStringLiteral("Tipo"),
                                              QStringLiteral("Atual"),
                                              QStringLiteral("Sugerido"),
                                              QStringLiteral("Distância"),
                                              QStringLiteral("Camada"),
                                              QStringLiteral("Confiança"),
                                              QStringLiteral("ID")});
    prepareDashboardTable(m_assignments);
    for (int row = 0; row < result.assignments.size(); ++row) {
        const RoomDetectionAssignment &assignment = result.assignments.at(row);
        auto *applyItem = new QTableWidgetItem;
        applyItem->setData(Qt::UserRole, assignment.pointId);
        if (assignment.hasSuggestion) {
            applyItem->setFlags(applyItem->flags() | Qt::ItemIsUserCheckable);
            applyItem->setCheckState(assignment.recommended
                                         ? Qt::Checked : Qt::Unchecked);
        } else {
            applyItem->setFlags(applyItem->flags() & ~Qt::ItemIsEnabled);
            applyItem->setText(QStringLiteral("—"));
        }
        m_assignments->setItem(row, 0, applyItem);
        const QStringList values = {
            assignment.pointDescription,
            ElectricalModel::typeLabel(assignment.pointType),
            assignment.currentRoom.isEmpty() ? QStringLiteral("—") : assignment.currentRoom,
            assignment.suggestedRoom.isEmpty() ? QStringLiteral("—") : assignment.suggestedRoom,
            assignment.hasSuggestion
                ? dashboardNumber(assignment.distance, 3) : QStringLiteral("—"),
            assignment.sourceLayer.isEmpty() ? QStringLiteral("—") : assignment.sourceLayer,
            assignment.status,
            assignment.pointId.left(8)};
        for (int column = 0; column < values.size(); ++column) {
            auto *item = new QTableWidgetItem(values.at(column));
            if (column == 6) {
                item->setBackground(!assignment.hasSuggestion
                    ? QColor(QStringLiteral("#ffebee"))
                    : (assignment.recommended
                           ? QColor(QStringLiteral("#e8f5e9"))
                           : QColor(QStringLiteral("#fff8e1"))));
            }
            m_assignments->setItem(row, column + 1, item);
        }
    }
    m_assignments->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_assignments->horizontalHeader()->setSectionResizeMode(7, QHeaderView::Stretch);
    tabs->addTab(m_assignments, QStringLiteral("Associações"));

    auto *labels = new QTableWidget(result.candidates.size(), 6, tabs);
    labels->setHorizontalHeaderLabels({QStringLiteral("Ambiente"),
                                       QStringLiteral("Texto original"),
                                       QStringLiteral("Camada"),
                                       QStringLiteral("X"),
                                       QStringLiteral("Y"),
                                       QStringLiteral("Pontos")});
    prepareDashboardTable(labels);
    for (int row = 0; row < result.candidates.size(); ++row) {
        const RoomLabelCandidate &candidate = result.candidates.at(row);
        const QStringList values = {candidate.room,
                                    candidate.sourceText,
                                    candidate.layer,
                                    dashboardNumber(candidate.x, 3),
                                    dashboardNumber(candidate.y, 3),
                                    QString::number(candidate.suggestedPointCount)};
        for (int column = 0; column < values.size(); ++column) {
            labels->setItem(row, column, new QTableWidgetItem(values.at(column)));
        }
    }
    labels->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    labels->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    tabs->addTab(labels, QStringLiteral("Textos reconhecidos"));
    root->addWidget(tabs, 1);

    addHelpText(root,
                QStringLiteral("Linhas verdes são selecionadas automaticamente. Linhas amarelas "
                               "têm dois textos próximos e ficam desmarcadas; marque somente se a "
                               "associação estiver correta."));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *exportButton = buttons->addButton(
        QStringLiteral("Exportar CSV"), QDialogButtonBox::ActionRole);
    auto *applyButton = buttons->addButton(
        QStringLiteral("Aplicar selecionados"), QDialogButtonBox::AcceptRole);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Fechar sem aplicar"));
    connect(exportButton, &QPushButton::clicked, this, [this]() {
        m_exportRequested = true;
        accept();
    });
    connect(applyButton, &QPushButton::clicked, this, [this]() {
        m_applyRequested = true;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

QSet<QString> RoomDetectionResultsDialog::selectedPointIds() const
{
    QSet<QString> result;
    for (int row = 0; row < m_assignments->rowCount(); ++row) {
        const QTableWidgetItem *item = m_assignments->item(row, 0);
        if (item && item->checkState() == Qt::Checked) {
            result.insert(item->data(Qt::UserRole).toString());
        }
    }
    return result;
}

bool RoomDetectionResultsDialog::applyRequested() const
{
    return m_applyRequested;
}

bool RoomDetectionResultsDialog::exportRequested() const
{
    return m_exportRequested;
}

RoomContainmentSetupDialog::RoomContainmentSetupDialog(
    const QList<DrawingPolyline> &polylines,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Atribuir ambientes por contorno"));
    setMinimumWidth(620);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *title = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Associar pontos pelos limites dos ambientes</span><br>"
                       "<span style='color:#607d8b;'>Usar o nome escrito dentro de cada contorno fechado</span>"),
        this);
    root->addWidget(title);

    const QSettings saved = settings();
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_layerFilter = new QComboBox(this);
    m_layerFilter->addItem(QStringLiteral("Todas as camadas"), QString());
    QSet<QString> uniqueLayers;
    for (const DrawingPolyline &polyline : polylines) {
        const QString layer = polyline.layer.trimmed();
        if (!layer.isEmpty() &&
            (!layer.toUpper().startsWith(QStringLiteral("ELECTRICAD_")) ||
             layer.compare(ElectricalModel::roomContoursLayer(),
                           Qt::CaseInsensitive) == 0)) {
            uniqueLayers.insert(layer);
        }
    }
    QStringList layers = uniqueLayers.values();
    layers.sort(Qt::CaseInsensitive);
    for (const QString &layer : layers) m_layerFilter->addItem(layer, layer);
    const QString key = QStringLiteral("roomContainment/layerFilter");
    QString preferredLayer = saved.value(key).toString();
    if (!saved.contains(key) &&
        m_layerFilter->findData(ElectricalModel::roomContoursLayer()) >= 0) {
        preferredLayer = ElectricalModel::roomContoursLayer();
    }
    const int layerIndex = m_layerFilter->findData(preferredLayer);
    if (layerIndex >= 0) m_layerFilter->setCurrentIndex(layerIndex);
    form->addRow(QStringLiteral("Camada dos contornos:"), m_layerFilter);

    m_additionalRoomNames = new QLineEdit(this);
    m_additionalRoomNames->setPlaceholderText(
        QStringLiteral("Ex.: Área gourmet, Ateliê, Sala de jogos"));
    m_additionalRoomNames->setText(saved.value(
        QStringLiteral("roomDetection/additionalNames")).toString());
    form->addRow(QStringLiteral("Outros nomes separados por vírgula:"),
                 m_additionalRoomNames);
    root->addLayout(form);

    m_onlyUnassigned = new QCheckBox(
        QStringLiteral("Analisar somente pontos que ainda não têm ambiente"), this);
    m_onlyUnassigned->setChecked(saved.value(
        QStringLiteral("roomContainment/onlyUnassigned"), true).toBool());
    root->addWidget(m_onlyUnassigned);

    addHelpText(root,
                QStringLiteral("Cada contorno precisa conter um nome de ambiente em TEXT ou MTEXT. "
                               "Em contornos aninhados, o menor é usado. Contornos com nomes "
                               "diferentes e pontos no limite ficam desmarcados para revisão."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(
        QStringLiteral("Analisar contornos"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

RoomContainmentRules RoomContainmentSetupDialog::rules() const
{
    RoomContainmentRules result;
    result.layerFilter = m_layerFilter->currentData().toString();
    result.onlyUnassignedPoints = m_onlyUnassigned->isChecked();
    result.additionalRoomNames = m_additionalRoomNames->text().split(
        QRegularExpression(QStringLiteral("[,;]+")), Qt::SkipEmptyParts);
    for (QString &name : result.additionalRoomNames) name = name.trimmed();
    return result;
}

void RoomContainmentSetupDialog::saveDefaults() const
{
    const RoomContainmentRules current = rules();
    QSettings saved = settings();
    saved.setValue(QStringLiteral("roomContainment/layerFilter"),
                   current.layerFilter);
    saved.setValue(QStringLiteral("roomContainment/onlyUnassigned"),
                   current.onlyUnassignedPoints);
    saved.setValue(QStringLiteral("roomDetection/additionalNames"),
                   current.additionalRoomNames.join(QStringLiteral(", ")));
}

RoomContainmentResultsDialog::RoomContainmentResultsDialog(
    const RoomContainmentResult &result,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Ambientes por contorno"));
    setMinimumSize(1050, 590);
    resize(1240, 700);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *summary = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Prévia das associações por contorno</span><br>"
                       "%1 contorno(s) identificado(s) • %2 recomendação(ões) • "
                       "%3 ponto(s) para revisar • %4 fora dos contornos")
            .arg(result.namedContourCount)
            .arg(result.recommendedPointCount)
            .arg(result.ambiguousPointCount)
            .arg(result.unmatchedPointCount),
        this);
    root->addWidget(summary);

    auto *tabs = new QTabWidget(this);
    m_assignments = new QTableWidget(result.assignments.size(), 8, tabs);
    m_assignments->setHorizontalHeaderLabels({QStringLiteral("Aplicar"),
                                              QStringLiteral("Ponto"),
                                              QStringLiteral("Tipo"),
                                              QStringLiteral("Atual"),
                                              QStringLiteral("Sugerido"),
                                              QStringLiteral("Camada do contorno"),
                                              QStringLiteral("Situação"),
                                              QStringLiteral("ID")});
    prepareDashboardTable(m_assignments);
    for (int row = 0; row < result.assignments.size(); ++row) {
        const RoomContainmentAssignment &assignment = result.assignments.at(row);
        auto *applyItem = new QTableWidgetItem;
        applyItem->setData(Qt::UserRole, assignment.pointId);
        if (assignment.hasSuggestion) {
            applyItem->setFlags(applyItem->flags() | Qt::ItemIsUserCheckable);
            applyItem->setCheckState(assignment.recommended
                                         ? Qt::Checked : Qt::Unchecked);
        } else {
            applyItem->setFlags(applyItem->flags() & ~Qt::ItemIsEnabled);
            applyItem->setText(QStringLiteral("—"));
        }
        m_assignments->setItem(row, 0, applyItem);
        const QStringList values = {
            assignment.pointDescription,
            ElectricalModel::typeLabel(assignment.pointType),
            assignment.currentRoom.isEmpty() ? QStringLiteral("—") : assignment.currentRoom,
            assignment.suggestedRoom.isEmpty() ? QStringLiteral("—") : assignment.suggestedRoom,
            assignment.contourLayer.isEmpty() ? QStringLiteral("—") : assignment.contourLayer,
            assignment.status,
            assignment.pointId.left(8)};
        for (int column = 0; column < values.size(); ++column) {
            auto *item = new QTableWidgetItem(values.at(column));
            if (column == 5) {
                item->setBackground(!assignment.hasSuggestion
                    ? (assignment.status.startsWith(QStringLiteral("Revisar"))
                           ? QColor(QStringLiteral("#fff8e1"))
                           : QColor(QStringLiteral("#ffebee")))
                    : QColor(QStringLiteral("#e8f5e9")));
            }
            m_assignments->setItem(row, column + 1, item);
        }
    }
    m_assignments->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_assignments->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
    tabs->addTab(m_assignments, QStringLiteral("Pontos"));

    auto *contours = new QTableWidget(result.contours.size(), 8, tabs);
    contours->setHorizontalHeaderLabels({QStringLiteral("Ambiente"),
                                         QStringLiteral("Texto"),
                                         QStringLiteral("Camada do texto"),
                                         QStringLiteral("Camada do contorno"),
                                         QStringLiteral("Área (unid.²)"),
                                         QStringLiteral("Textos"),
                                         QStringLiteral("Pontos"),
                                         QStringLiteral("Situação")});
    prepareDashboardTable(contours);
    for (int row = 0; row < result.contours.size(); ++row) {
        const NamedRoomContour &contour = result.contours.at(row);
        const QStringList values = {contour.room,
                                    contour.sourceText,
                                    contour.textLayer,
                                    contour.contourLayer,
                                    dashboardNumber(contour.areaDrawingUnits, 3),
                                    QString::number(contour.labelCount),
                                    QString::number(contour.assignedPointCount),
                                    contour.status};
        for (int column = 0; column < values.size(); ++column) {
            auto *item = new QTableWidgetItem(values.at(column));
            if (column == 7) {
                item->setBackground(contour.usable
                    ? QColor(QStringLiteral("#e8f5e9"))
                    : QColor(QStringLiteral("#fff8e1")));
            }
            contours->setItem(row, column, item);
        }
    }
    contours->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    contours->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    contours->horizontalHeader()->setSectionResizeMode(7, QHeaderView::Stretch);
    tabs->addTab(contours, QStringLiteral("Contornos identificados"));
    root->addWidget(tabs, 1);

    addHelpText(root,
                QStringLiteral("Linhas verdes são selecionadas automaticamente. Pontos em "
                               "contornos ambíguos ou no limite entre dois ambientes não são "
                               "alterados. Confira a camada escolhida antes de aplicar."));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *exportButton = buttons->addButton(
        QStringLiteral("Exportar CSV"), QDialogButtonBox::ActionRole);
    auto *applyButton = buttons->addButton(
        QStringLiteral("Aplicar selecionados"), QDialogButtonBox::AcceptRole);
    buttons->button(QDialogButtonBox::Close)->setText(
        QStringLiteral("Fechar sem aplicar"));
    connect(exportButton, &QPushButton::clicked, this, [this]() {
        m_exportRequested = true;
        accept();
    });
    connect(applyButton, &QPushButton::clicked, this, [this]() {
        m_applyRequested = true;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

QSet<QString> RoomContainmentResultsDialog::selectedPointIds() const
{
    QSet<QString> result;
    for (int row = 0; row < m_assignments->rowCount(); ++row) {
        const QTableWidgetItem *item = m_assignments->item(row, 0);
        if (item && item->checkState() == Qt::Checked) {
            result.insert(item->data(Qt::UserRole).toString());
        }
    }
    return result;
}

bool RoomContainmentResultsDialog::applyRequested() const
{
    return m_applyRequested;
}

bool RoomContainmentResultsDialog::exportRequested() const
{
    return m_exportRequested;
}
CircuitPlanningSetupDialog::CircuitPlanningSetupDialog(
    const BoardConfig &board,
    bool hasBoard,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Sugerir circuitos"));
    setMinimumWidth(620);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *title = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Planejamento automático de circuitos</span><br>"
                       "<span style='color:#607d8b;'>Defina os limites usados para organizar os pontos da planta</span>"),
        this);
    root->addWidget(title);

    const QSettings saved = settings();
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    const auto loadLimit = [this](double value) {
        auto *spin = new QDoubleSpinBox(this);
        spin->setRange(100.0, 100000.0);
        spin->setDecimals(0);
        spin->setSingleStep(100.0);
        spin->setSuffix(QStringLiteral(" VA"));
        spin->setValue(value);
        return spin;
    };
    m_lightingMaxVA = loadLimit(
        saved.value(QStringLiteral("planning/lightingMaxVA"), 1200.0).toDouble());
    m_generalOutletMaxVA = loadLimit(
        saved.value(QStringLiteral("planning/generalOutletMaxVA"), 1800.0).toDouble());
    m_serviceOutletMaxVA = loadLimit(
        saved.value(QStringLiteral("planning/serviceOutletMaxVA"), 2200.0).toDouble());
    m_firstCircuitNumber = new QSpinBox(this);
    m_firstCircuitNumber->setRange(1, 999);
    m_firstCircuitNumber->setValue(
        saved.value(QStringLiteral("planning/firstCircuitNumber"), 1).toInt());
    m_branchVoltage = new QComboBox(this);
    const bool boardWithoutNeutral = hasBoard && !board.neutralRequired;
    if (!boardWithoutNeutral) {
        m_branchVoltage->addItem(QStringLiteral("127 V — F+N+PE"), 127);
    }
    m_branchVoltage->addItem(QStringLiteral("220 V — 2F+PE"), 220);
    const int suggestedVoltage = boardWithoutNeutral ? 220 : 127;
    const int voltage = saved.value(
        QStringLiteral("planning/branchVoltage"), suggestedVoltage).toInt();
    const int voltageIndex = m_branchVoltage->findData(voltage);
    m_branchVoltage->setCurrentIndex(voltageIndex >= 0 ? voltageIndex : 0);
    if (boardWithoutNeutral) {
        m_branchVoltage->setToolTip(
            QStringLiteral("O quadro está configurado sem neutro; os circuitos sugeridos usam 2F+PE."));
    }
    m_dedicatedEquipment = new QCheckBox(
        QStringLiteral("Criar um circuito para cada equipamento de uso específico"), this);
    m_dedicatedEquipment->setChecked(
        saved.value(QStringLiteral("planning/dedicatedEquipment"), true).toBool());

    form->addRow(QStringLiteral("Carga máxima de iluminação:"), m_lightingMaxVA);
    form->addRow(QStringLiteral("Carga máxima de TUG geral:"), m_generalOutletMaxVA);
    form->addRow(QStringLiteral("Carga máxima de TUG cozinha/serviço:"), m_serviceOutletMaxVA);
    form->addRow(QStringLiteral("Primeiro número de circuito:"), m_firstCircuitNumber);
    form->addRow(QStringLiteral("Tensão dos circuitos sugeridos:"), m_branchVoltage);
    root->addLayout(form);
    root->addWidget(m_dedicatedEquipment);

    addHelpText(root,
                QStringLiteral("Luminárias ligadas ao mesmo grupo de comando permanecem juntas com "
                               "seus interruptores. Cozinha e área de serviço recebem circuitos de "
                               "tomadas separados. A próxima janela permite revisar tudo antes de aplicar."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Analisar planta"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

CircuitPlanningRules CircuitPlanningSetupDialog::rules() const
{
    CircuitPlanningRules result;
    result.lightingMaxVA = m_lightingMaxVA->value();
    result.generalOutletMaxVA = m_generalOutletMaxVA->value();
    result.serviceOutletMaxVA = m_serviceOutletMaxVA->value();
    result.firstCircuitNumber = m_firstCircuitNumber->value();
    result.branchVoltage = m_branchVoltage->currentData().toInt();
    result.dedicatedEquipmentPerPoint = m_dedicatedEquipment->isChecked();
    return result;
}

void CircuitPlanningSetupDialog::saveDefaults() const
{
    const CircuitPlanningRules current = rules();
    QSettings saved = settings();
    saved.setValue(QStringLiteral("planning/lightingMaxVA"), current.lightingMaxVA);
    saved.setValue(QStringLiteral("planning/generalOutletMaxVA"), current.generalOutletMaxVA);
    saved.setValue(QStringLiteral("planning/serviceOutletMaxVA"), current.serviceOutletMaxVA);
    saved.setValue(QStringLiteral("planning/firstCircuitNumber"), current.firstCircuitNumber);
    saved.setValue(QStringLiteral("planning/branchVoltage"), current.branchVoltage);
    saved.setValue(QStringLiteral("planning/dedicatedEquipment"),
                   current.dedicatedEquipmentPerPoint);
}

CircuitPlanningResultsDialog::CircuitPlanningResultsDialog(
    const CircuitPlanResult &plan,
    QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Circuitos sugeridos"));
    setMinimumSize(1080, 600);
    resize(1280, 720);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    auto *summary = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Prévia do planejamento</span><br>"
                       "%1 circuito(s) • %2 ponto(s) serão alterados • %3 mantido(s) • %4 para revisar")
            .arg(plan.circuits.size())
            .arg(plan.reassignedPointCount)
            .arg(plan.unchangedPointCount)
            .arg(plan.pendingPointCount),
        this);
    root->addWidget(summary);

    auto *tabs = new QTabWidget(this);
    auto *circuitTable = new QTableWidget(plan.circuits.size(), 7, tabs);
    circuitTable->setHorizontalHeaderLabels({QStringLiteral("Circuito"),
                                             QStringLiteral("Descrição"),
                                             QStringLiteral("Categoria"),
                                             QStringLiteral("Pontos"),
                                             QStringLiteral("Carga"),
                                             QStringLiteral("Tensão"),
                                             QStringLiteral("Configuração inicial")});
    prepareDashboardTable(circuitTable);
    for (int row = 0; row < plan.circuits.size(); ++row) {
        const CircuitPlanCircuit &circuit = plan.circuits.at(row);
        const QStringList values = {
            circuit.config.id,
            circuit.config.description,
            CircuitPlanner::categoryLabel(circuit.category),
            QString::number(circuit.pointCount),
            QStringLiteral("%1 VA").arg(dashboardNumber(circuit.loadVA)),
            QStringLiteral("%1 V").arg(circuit.config.voltage),
            QStringLiteral("%1 • %2 mm² • dimensionar disjuntor")
                .arg(circuit.config.phases == 1
                         ? QStringLiteral("F+N+PE") : QStringLiteral("2F+PE"))
                .arg(dashboardNumber(circuit.config.cableSquareMm, 2))};
        for (int column = 0; column < values.size(); ++column) {
            circuitTable->setItem(row, column, new QTableWidgetItem(values.at(column)));
        }
    }
    circuitTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    circuitTable->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
    tabs->addTab(circuitTable, QStringLiteral("Circuitos sugeridos"));

    auto *pointTable = new QTableWidget(plan.assignments.size(), 8, tabs);
    pointTable->setHorizontalHeaderLabels({QStringLiteral("Ponto"),
                                           QStringLiteral("Tipo"),
                                           QStringLiteral("Ambiente"),
                                           QStringLiteral("Categoria"),
                                           QStringLiteral("Atual"),
                                           QStringLiteral("Sugerido"),
                                           QStringLiteral("Carga"),
                                           QStringLiteral("Situação")});
    prepareDashboardTable(pointTable);
    for (int row = 0; row < plan.assignments.size(); ++row) {
        const CircuitPlanAssignment &assignment = plan.assignments.at(row);
        const QStringList values = {
            assignment.pointDescription,
            ElectricalModel::typeLabel(assignment.type),
            assignment.room.isEmpty() ? QStringLiteral("—") : assignment.room,
            CircuitPlanner::categoryLabel(assignment.category),
            assignment.currentCircuit.isEmpty() ? QStringLiteral("—") : assignment.currentCircuit,
            assignment.suggestedCircuit.isEmpty() ? QStringLiteral("—") : assignment.suggestedCircuit,
            assignment.loadVA > 0.0
                ? QStringLiteral("%1 VA").arg(dashboardNumber(assignment.loadVA))
                : QStringLiteral("—"),
            assignment.status};
        for (int column = 0; column < values.size(); ++column) {
            auto *item = new QTableWidgetItem(values.at(column));
            if (column == 7) {
                item->setBackground(assignment.status.startsWith(QStringLiteral("Revisar"))
                    ? QColor(QStringLiteral("#fff8e1"))
                    : QColor(QStringLiteral("#e8f5e9")));
            }
            pointTable->setItem(row, column, item);
        }
    }
    pointTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    pointTable->horizontalHeader()->setSectionResizeMode(7, QHeaderView::Stretch);
    tabs->addTab(pointTable, QStringLiteral("Pontos da planta"));
    root->addWidget(tabs, 1);

    addHelpText(root,
                QStringLiteral("Aplicar grava os novos circuitos e atualiza os pontos. Eletrodutos "
                               "manuais que continuarem ligando o mesmo circuito serão preservados; "
                               "ligações incompatíveis serão retiradas e informadas ao final."));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *exportButton = buttons->addButton(
        QStringLiteral("Exportar CSV"), QDialogButtonBox::ActionRole);
    auto *applyButton = buttons->addButton(
        QStringLiteral("Aplicar sugestões"), QDialogButtonBox::AcceptRole);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Fechar sem aplicar"));
    connect(exportButton, &QPushButton::clicked, this, [this]() {
        m_exportRequested = true;
        accept();
    });
    connect(applyButton, &QPushButton::clicked, this, [this]() {
        m_applyRequested = true;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

bool CircuitPlanningResultsDialog::applyRequested() const
{
    return m_applyRequested;
}

bool CircuitPlanningResultsDialog::exportRequested() const
{
    return m_exportRequested;
}

MaterialEstimateDialog::MaterialEstimateDialog(bool hasWiringPlan,
                                               QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Lista automática de materiais"));
    setMinimumWidth(560);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    auto *title = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Lista de materiais</span><br>"
                       "<span style='color:#607d8b;'>Quantidades, proteções e comprimentos estimados</span>"),
        this);
    root->addWidget(title);

    auto *form = new QFormLayout;
    m_drawingUnit = new QComboBox(this);
    m_drawingUnit->addItem(QStringLiteral("Metros (1 unidade = 1 m)"), 1.0);
    m_drawingUnit->setItemData(0, QStringLiteral("m"), Qt::UserRole + 1);
    m_drawingUnit->addItem(QStringLiteral("Centímetros (100 unidades = 1 m)"), 0.01);
    m_drawingUnit->setItemData(1, QStringLiteral("cm"), Qt::UserRole + 1);
    m_drawingUnit->addItem(QStringLiteral("Milímetros (1000 unidades = 1 m)"), 0.001);
    m_drawingUnit->setItemData(2, QStringLiteral("mm"), Qt::UserRole + 1);

    const QSettings saved = settings();
    const QString savedUnit = saved.value(
        QStringLiteral("materials/drawingUnit"), QStringLiteral("m")).toString();
    for (int index = 0; index < m_drawingUnit->count(); ++index) {
        if (m_drawingUnit->itemData(index, Qt::UserRole + 1).toString() == savedUnit) {
            m_drawingUnit->setCurrentIndex(index);
            break;
        }
    }
    form->addRow(QStringLiteral("Unidade usada na planta:"), m_drawingUnit);

    m_reserve = new QDoubleSpinBox(this);
    m_reserve->setRange(0.0, 100.0);
    m_reserve->setDecimals(1);
    m_reserve->setSingleStep(1.0);
    m_reserve->setSuffix(QStringLiteral(" %"));
    m_reserve->setValue(saved.value(QStringLiteral("materials/reservePercent"), 10.0).toDouble());
    form->addRow(QStringLiteral("Reserva para cortes e sobras:"), m_reserve);

    m_verticalRuns = new QLineEdit(this);
    m_verticalRuns->setText(saved.value(
        QStringLiteral("materials/verticalRuns"),
        MaterialEstimator::defaultVerticalRunTable()).toString());
    form->addRow(QStringLiteral("Desníveis por ponto (variante=m):"), m_verticalRuns);
    root->addLayout(form);

    addHelpText(root,
                QStringLiteral("Tomadas, luminárias, interruptores, equipamentos, caixas e proteções "
                               "são contados diretamente. Os comprimentos seguem os trechos da fiação "
                               "e os desvios dos eletrodutos manuais."));
    if (!hasWiringPlan) {
        auto *warning = new QLabel(
            QStringLiteral("Gere a fiação na planta para incluir comprimentos de eletrodutos e condutores."),
            this);
        warning->setWordWrap(true);
        warning->setStyleSheet(QStringLiteral(
            "QLabel { background:#fff8e1; border:1px solid #ffcc80; "
            "border-radius:6px; padding:9px; color:#6d4c41; }"));
        root->addWidget(warning);
    }

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Exportar CSV"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

double MaterialEstimateDialog::drawingUnitToMeters() const
{
    return m_drawingUnit->currentData().toDouble();
}

QString MaterialEstimateDialog::drawingUnitLabel() const
{
    return m_drawingUnit->currentData(Qt::UserRole + 1).toString();
}

double MaterialEstimateDialog::reservePercent() const
{
    return m_reserve->value();
}

QString MaterialEstimateDialog::verticalRunTable() const
{
    return m_verticalRuns->text();
}

void MaterialEstimateDialog::saveDefaults() const
{
    QSettings saved = settings();
    saved.setValue(QStringLiteral("materials/drawingUnit"), drawingUnitLabel());
    saved.setValue(QStringLiteral("materials/reservePercent"), reservePercent());
    saved.setValue(QStringLiteral("materials/verticalRuns"), verticalRunTable());
}

WallRoutingDialog::WallRoutingDialog(const QStringList &layers,
                                     const WallRoutingRules &initial, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Fiação na planta — percurso"));
    setMinimumWidth(540);
    auto *layout = new QVBoxLayout(this);
    auto *title = new QLabel(QStringLiteral("Traçado dos eletrodutos"), this);
    title->setStyleSheet(QStringLiteral("font-size:18px; font-weight:600;"));
    layout->addWidget(title);
    m_enabled = new QCheckBox(QStringLiteral("Planejar percurso por paredes e teto"), this);
    m_enabled->setChecked(!initial.layer.isEmpty() || initial.allowCeiling);
    layout->addWidget(m_enabled);
    auto *form = new QFormLayout;
    m_strategy = new QComboBox(this);
    m_strategy->addItem(QStringLiteral("Somente paredes"));
    m_strategy->addItem(QStringLiteral("Automático: parede, teto ou misto"));
    m_strategy->setCurrentIndex(initial.allowCeiling ? 1 : 0);
    form->addRow(QStringLiteral("Modo de traçado:"), m_strategy);
    m_preference = new QComboBox(this);
    m_preference->addItems({QStringLiteral("Equilibrado"), QStringLiteral("Priorizar paredes"),
                            QStringLiteral("Menor percurso")});
    m_preference->setCurrentIndex(static_cast<int>(initial.preference));
    form->addRow(QStringLiteral("Critério de escolha:"), m_preference);
    m_layer = new QComboBox(this);
    m_layer->addItem(QString());
    m_layer->addItems(layers);
    if (!initial.layer.isEmpty() && m_layer->findText(initial.layer) < 0)
        m_layer->addItem(initial.layer);
    int layerIndex = m_layer->findText(initial.layer);
    if (layerIndex < 0) {
        for (int index = 0; index < layers.size(); ++index) {
            if (layers.at(index).contains(QStringLiteral("PARED"), Qt::CaseInsensitive) ||
                layers.at(index).contains(QStringLiteral("WALL"), Qt::CaseInsensitive)) {
                layerIndex = m_layer->findText(layers.at(index));
                break;
            }
        }
    }
    if (layerIndex >= 0) m_layer->setCurrentIndex(layerIndex);
    form->addRow(QStringLiteral("Camada das duas faces das paredes:"), m_layer);
    m_unit = new QComboBox(this);
    m_unit->addItem(QStringLiteral("Metros"), 1.0);
    m_unit->addItem(QStringLiteral("Centímetros"), 0.01);
    m_unit->addItem(QStringLiteral("Milímetros"), 0.001);
    const int unitIndex = m_unit->findData(initial.drawingUnitToMeters);
    m_unit->setCurrentIndex(unitIndex >= 0 ? unitIndex : 0);
    form->addRow(QStringLiteral("Unidade usada na planta:"), m_unit);
    m_automaticLimits = new QCheckBox(QStringLiteral("Limites automáticos (recomendado)"), this);
    m_automaticLimits->setChecked(initial.automaticLimits);
    m_automaticLimits->setToolTip(QStringLiteral(
        "Estima as espessuras e a aproximação dos pontos pela geometria. "
        "Desmarque para ajustar as medidas manualmente."));
    form->addRow(m_automaticLimits);
    auto *manualLimits = new QWidget(this);
    auto *manualForm = new QFormLayout(manualLimits);
    manualForm->setContentsMargins(0, 0, 0, 0);
    const auto dimension = [this](double meters) {
        auto *spin = new QDoubleSpinBox(this);
        spin->setRange(1.0, 200.0);
        spin->setDecimals(1);
        spin->setSuffix(QStringLiteral(" cm"));
        spin->setValue(meters * 100.0);
        return spin;
    };
    m_minimum = dimension(initial.minimumThicknessMeters);
    m_maximum = dimension(initial.maximumThicknessMeters);
    m_distance = dimension(initial.maximumPointDistanceMeters);
    manualForm->addRow(QStringLiteral("Espessura mínima da parede:"), m_minimum);
    manualForm->addRow(QStringLiteral("Espessura máxima da parede:"), m_maximum);
    manualForm->addRow(QStringLiteral("Distância máxima dos pontos de parede ao eixo:"), m_distance);
    form->addRow(manualLimits);
    layout->addLayout(form);
    addHelpText(layout, QStringLiteral(
        "Selecione uma camada com linhas ou polilinhas retas representando as duas faces das paredes. "
        "Com Limites automáticos, não é necessário preencher espessuras nem distância dos pontos: "
        "o programa estima essas medidas. Desmarque para fazer ajustes manuais em centímetros. "
        "No modo automático de traçado, pode deixar a camada vazia para usar o teto.\n\n"
        "O modo automático compara o comprimento e as trocas entre parede e teto. Priorizar paredes aceita "
        "desvios maiores; Menor percurso favorece atalhos pelo teto. O desenho identifica TETO, PAREDE e as transições. "
        "A planta 2D não verifica vigas, lajes nem alturas; confira a viabilidade dos trechos de teto e os desníveis. "
        "Somente paredes mantém REVISAR PAREDES onde faltar continuidade. "
        "Percursos manuais têm prioridade; tomadas no piso mantêm o traçado habitual. "
        "Arcos, hachuras e paredes dentro de blocos não são reconhecidos nesta versão."));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Continuar"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
        if (m_enabled->isChecked() && ((m_strategy->currentIndex() == 0 && m_layer->currentText().isEmpty()) ||
            (!m_automaticLimits->isChecked() && m_minimum->value() > m_maximum->value()))) {
            QMessageBox::warning(this, windowTitle(),
                QStringLiteral("Escolha uma camada e informe uma espessura mínima menor ou igual à máxima."));
            return;
        }
        accept();
    });
    const auto updateEnabled = [this, manualLimits](bool enabled) {
        m_layer->setEnabled(enabled);
        m_unit->setEnabled(enabled);
        m_automaticLimits->setEnabled(enabled);
        manualLimits->setVisible(!m_automaticLimits->isChecked());
        manualLimits->setEnabled(enabled && !m_automaticLimits->isChecked());
        m_strategy->setEnabled(enabled);
        m_preference->setEnabled(enabled && m_strategy->currentIndex() == 1);
    };
    connect(m_enabled, &QCheckBox::toggled, this, updateEnabled);
    connect(m_automaticLimits, &QCheckBox::toggled, this,
            [this, updateEnabled](bool) { updateEnabled(m_enabled->isChecked()); });
    connect(m_strategy, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this, updateEnabled](int) { updateEnabled(m_enabled->isChecked()); });
    updateEnabled(m_enabled->isChecked());
    layout->addWidget(buttons);
}

WallRoutingRules WallRoutingDialog::rules() const
{
    WallRoutingRules result;
    if (m_enabled->isChecked()) result.layer = m_layer->currentText();
    result.allowCeiling = m_enabled->isChecked() && m_strategy->currentIndex() == 1;
    result.preference = static_cast<RoutingPreference>(m_preference->currentIndex());
    result.drawingUnitToMeters = m_unit->currentData().toDouble();
    result.minimumThicknessMeters = m_minimum->value() / 100.0;
    result.maximumThicknessMeters = m_maximum->value() / 100.0;
    result.maximumPointDistanceMeters = m_distance->value() / 100.0;
    result.automaticLimits = m_automaticLimits->isChecked();
    return result;
}

DashboardDialog::DashboardDialog(const QList<ElectricalPoint> &points,
                                 const QList<CircuitSummary> &circuits,
                                 const BoardConfig &board,
                                 bool hasBoard,
                                 QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Central ElectriCAD"));
    setObjectName(QStringLiteral("electricadDashboard"));
    setMinimumSize(1120, 700);
    resize(1320, 800);
    setStyleSheet(QStringLiteral(R"(
QDialog#electricadDashboard { background:#f4f7fb; color:#172936; }
QFrame#dashboardHeader { background:#fff; border-bottom:1px solid #dce4ec; }
QLabel#dashboardTitle { color:#142733; font-size:23px; font-weight:700; }
QLabel#dashboardSubtitle, QLabel[role="muted"] { color:#667784; font-size:12px; }
QLabel[role="badge"] { background:#e8f5f7; color:#006f7b; border:1px solid #b8dde2; border-radius:11px; padding:4px 10px; font-weight:600; }
QFrame#dashboardSidebar { background:#172936; border:none; }
QLabel#brandMark { background:#00a0ad; color:white; border-radius:9px; font-size:18px; font-weight:800; padding:8px; }
QLabel#brandText { color:white; font-size:15px; font-weight:700; }
QLabel#brandCaption { color:#9fb3c1; font-size:10px; }
QListWidget#dashboardNavigation { background:transparent; border:none; outline:none; color:#c9d5dc; font-size:13px; }
QListWidget#dashboardNavigation::item { border-radius:6px; margin:2px 8px; padding:9px 11px; }
QListWidget#dashboardNavigation::item:hover { background:#243e4d; color:white; }
QListWidget#dashboardNavigation::item:selected { background:#00a0ad; color:white; font-weight:600; }
QPushButton#sidebarClose { color:#d8e2e8; background:transparent; border:1px solid #49606e; border-radius:6px; padding:8px; }
QPushButton#sidebarClose:hover { background:#243e4d; color:white; }
QScrollArea#dashboardPage, QScrollArea#dashboardPage > QWidget > QWidget { background:#f4f7fb; border:none; }
QLabel#pageTitle { color:#172936; font-size:22px; font-weight:700; }
QLabel#pageSubtitle { color:#667784; font-size:12px; }
QLabel#sectionTitle { color:#213744; font-size:14px; font-weight:700; padding-top:3px; }
QFrame[card="true"] { background:#fff; border:1px solid #dce4ec; border-radius:8px; }
QFrame#metricBlue { border-top:3px solid #2f80ed; }
QFrame#metricGreen { border-top:3px solid #23a26d; }
QFrame#metricOrange { border-top:3px solid #ef9b32; }
QFrame#metricPurple { border-top:3px solid #8a63d2; }
QLabel#metricCaption { color:#71808b; font-size:10px; font-weight:600; }
QLabel#metricValue { color:#172936; font-size:20px; font-weight:700; }
QFrame#nextStepCard { background:#eaf7f8; border:1px solid #9dd8dd; border-radius:9px; }
QLabel#nextStepEyebrow { color:#007b86; font-size:10px; font-weight:700; }
QLabel#nextStepTitle { color:#153642; font-size:18px; font-weight:700; }
QCommandLinkButton { background:#fff; color:#1b313d; border:1px solid #d7e0e7; border-radius:7px; padding:9px 12px; text-align:left; }
QCommandLinkButton:hover { background:#f0f9fa; border-color:#62bbc3; }
QCommandLinkButton[kind="primary"] { background:#008c99; color:white; border-color:#008c99; }
QCommandLinkButton[kind="primary"]:hover { background:#007b86; border-color:#007b86; }
QLineEdit#dashboardSearch { background:#fff; border:1px solid #cfd9e2; border-radius:6px; padding:7px 10px; }
QLineEdit#dashboardSearch:focus { border-color:#00a0ad; }
QTableWidget { background:#fff; alternate-background-color:#f7f9fb; border:1px solid #dce4ec; border-radius:7px; gridline-color:#e8edf1; selection-background-color:#d9f0f2; selection-color:#172936; }
QHeaderView::section { background:#edf2f6; color:#344955; border:none; border-right:1px solid #dce4ec; border-bottom:1px solid #dce4ec; padding:7px; font-weight:600; }
QProgressBar { background:#dbe7e9; border:none; border-radius:4px; height:8px; }
QProgressBar::chunk { background:#00a0ad; border-radius:4px; }
QFrame#statusRow { background:#fff; border:1px solid #e1e7ec; border-radius:6px; }
QLabel[status="done"] { background:#dff3e8; color:#18794e; border-radius:10px; font-weight:700; padding:2px 6px; }
QLabel[status="pending"] { background:#fff1d8; color:#a15c00; border-radius:10px; font-weight:700; padding:2px 6px; }
QToolButton#symbolCard { background:#fff; color:#263c48; border:1px solid #dce4ec; border-radius:7px; padding:7px; }
QToolButton#symbolCard:hover { border-color:#65bac2; background:#f2fafb; }
)"));

    int configuredCount = 0;
    int sizedCount = 0;
    double totalLoadVA = 0.0;
    for (const CircuitSummary &circuit : circuits) {
        totalLoadVA += ElectricalModel::apparentPowerVA(circuit);
        if (circuit.configured) ++configuredCount;
        if (circuit.configured && circuit.breakerAmps > 0.0 &&
            circuit.cableSquareMm > 0.0) ++sizedCount;
    }

    DashboardAction nextAction = DashboardAction::InsertPoint;
    QString nextTitle = QStringLiteral("Comece lançando os pontos elétricos");
    QString nextDetail = QStringLiteral("Insira tomadas, iluminação, interruptores e equipamentos na planta.");
    if (!points.isEmpty() && !hasBoard) {
        nextAction = DashboardAction::ConfigureBoard;
        nextTitle = QStringLiteral("Configure o quadro de distribuição");
        nextDetail = QStringLiteral("Defina alimentação, proteções e dados do alimentador.");
    } else if (!points.isEmpty() && configuredCount < circuits.size()) {
        nextAction = DashboardAction::ConfigureCircuit;
        nextTitle = QStringLiteral("Complete a configuração dos circuitos");
        nextDetail = QStringLiteral("%1 circuito(s) ainda precisam de tensão, fases e condutores.")
                         .arg(circuits.size() - configuredCount);
    } else if (!circuits.isEmpty() && sizedCount < circuits.size()) {
        nextAction = DashboardAction::SizeCircuits;
        nextTitle = QStringLiteral("Dimensione cabos e disjuntores");
        nextDetail = QStringLiteral("%1 circuito(s) ainda possuem dimensionamento pendente.")
                         .arg(circuits.size() - sizedCount);
    } else if (!points.isEmpty()) {
        nextAction = DashboardAction::VerifyProject;
        nextTitle = QStringLiteral("Confira o projeto antes de documentar");
        nextDetail = QStringLiteral("Execute a verificação de associações, circuitos e proteções.");
    }

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *header = new QFrame(this);
    header->setObjectName(QStringLiteral("dashboardHeader"));
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(24, 14, 24, 14);
    auto *heading = new QVBoxLayout;
    heading->setSpacing(1);
    auto *title = new QLabel(QStringLiteral("Central ElectriCAD"), header);
    title->setObjectName(QStringLiteral("dashboardTitle"));
    auto *subtitle = new QLabel(QStringLiteral("Projeto elétrico ativo no desenho atual"), header);
    subtitle->setObjectName(QStringLiteral("dashboardSubtitle"));
    heading->addWidget(title);
    heading->addWidget(subtitle);
    headerLayout->addLayout(heading);
    headerLayout->addStretch();
    auto *boardBadge = new QLabel(
        hasBoard ? QStringLiteral("%1  •  %2  •  %3 V").arg(board.id, phaseText(board.phases)).arg(board.voltage)
                 : QStringLiteral("Quadro não configurado"), header);
    boardBadge->setProperty("role", QStringLiteral("badge"));
    auto *circuitBadge = new QLabel(QStringLiteral("%1 circuito(s)").arg(circuits.size()), header);
    circuitBadge->setProperty("role", QStringLiteral("badge"));
    headerLayout->addWidget(boardBadge);
    headerLayout->addWidget(circuitBadge);
    root->addWidget(header);

    auto *body = new QHBoxLayout;
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);
    auto *sidebar = new QFrame(this);
    sidebar->setObjectName(QStringLiteral("dashboardSidebar"));
    sidebar->setFixedWidth(224);
    auto *side = new QVBoxLayout(sidebar);
    side->setContentsMargins(14, 18, 14, 14);
    side->setSpacing(12);
    auto *brandRow = new QHBoxLayout;
    auto *brandMark = new QLabel(QStringLiteral("EC"), sidebar);
    brandMark->setObjectName(QStringLiteral("brandMark"));
    brandMark->setAlignment(Qt::AlignCenter);
    brandMark->setFixedSize(46, 42);
    auto *brandWords = new QVBoxLayout;
    brandWords->setSpacing(0);
    auto *brandText = new QLabel(QStringLiteral("ElectriCAD"), sidebar);
    brandText->setObjectName(QStringLiteral("brandText"));
    auto *brandCaption = new QLabel(QStringLiteral("FLUXO DO PROJETO"), sidebar);
    brandCaption->setObjectName(QStringLiteral("brandCaption"));
    brandWords->addWidget(brandText);
    brandWords->addWidget(brandCaption);
    brandRow->addWidget(brandMark);
    brandRow->addLayout(brandWords, 1);
    side->addLayout(brandRow);

    auto *navigation = new QListWidget(sidebar);
    navigation->setObjectName(QStringLiteral("dashboardNavigation"));
    navigation->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    navigation->addItems({QStringLiteral("Visão geral"), QStringLiteral("Ambientes"),
                          QStringLiteral("Pontos elétricos"), QStringLiteral("Circuitos"),
                          QStringLiteral("Fiação e eletrodutos"), QStringLiteral("Dimensionamento"),
                          QStringLiteral("Quadro e unifilar"), QStringLiteral("Documentação"),
                          QStringLiteral("Verificações"), QStringLiteral("Biblioteca")});
    side->addWidget(navigation, 1);
    auto *closeButton = new QPushButton(QStringLiteral("Fechar central"), sidebar);
    closeButton->setObjectName(QStringLiteral("sidebarClose"));
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
    side->addWidget(closeButton);
    body->addWidget(sidebar);

    auto *stack = new QStackedWidget(this);
    body->addWidget(stack, 1);
    root->addLayout(body, 1);

    const auto createPage = [&](const QString &caption, const QString &description) {
        auto *scroll = new QScrollArea(stack);
        scroll->setObjectName(QStringLiteral("dashboardPage"));
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto *content = new QWidget(scroll);
        auto *layout = new QVBoxLayout(content);
        layout->setContentsMargins(26, 22, 26, 26);
        layout->setSpacing(13);
        auto *pageTitle = new QLabel(caption, content);
        pageTitle->setObjectName(QStringLiteral("pageTitle"));
        auto *pageSubtitle = new QLabel(description, content);
        pageSubtitle->setObjectName(QStringLiteral("pageSubtitle"));
        pageSubtitle->setWordWrap(true);
        layout->addWidget(pageTitle);
        layout->addWidget(pageSubtitle);
        scroll->setWidget(content);
        stack->addWidget(scroll);
        return layout;
    };
    const auto sectionTitle = [](QVBoxLayout *layout, const QString &text) {
        auto *label = new QLabel(text);
        label->setObjectName(QStringLiteral("sectionTitle"));
        layout->addWidget(label);
    };
    struct ActionCard {
        QString caption;
        QString description;
        DashboardAction action;
        bool primary;
    };
    const auto addActionGrid = [&](QVBoxLayout *layout, const QList<ActionCard> &cards) {
        auto *grid = new QGridLayout;
        grid->setSpacing(10);
        grid->setColumnStretch(0, 1);
        grid->setColumnStretch(1, 1);
        for (int index = 0; index < cards.size(); ++index) {
            const ActionCard &card = cards.at(index);
            auto *button = new QCommandLinkButton(card.caption, card.description, this);
            button->setMinimumHeight(72);
            button->setProperty("kind", card.primary ? QStringLiteral("primary")
                                                      : QStringLiteral("normal"));
            connect(button, &QCommandLinkButton::clicked, this,
                    [this, card]() { selectAction(card.action); });
            grid->addWidget(button, index / 2, index % 2);
        }
        layout->addLayout(grid);
    };
    const auto addSearch = [this](QVBoxLayout *layout, QTableWidget *table, const QString &hint) {
        auto *search = new QLineEdit;
        search->setObjectName(QStringLiteral("dashboardSearch"));
        search->setClearButtonEnabled(true);
        search->setPlaceholderText(hint);
        QObject::connect(search, &QLineEdit::textChanged, table, [table](const QString &value) {
            const QString needle = value.trimmed();
            for (int row = 0; row < table->rowCount(); ++row) {
                bool match = needle.isEmpty();
                for (int column = 0; !match && column < table->columnCount(); ++column) {
                    const QTableWidgetItem *item = table->item(row, column);
                    match = item && item->text().contains(needle, Qt::CaseInsensitive);
                }
                table->setRowHidden(row, !match);
            }
        });
        layout->addWidget(search);
    };

    QVBoxLayout *overview = createPage(
        QStringLiteral("Visão geral"),
        QStringLiteral("Acompanhe o desenho e continue pela próxima etapa recomendada."));
    auto *metrics = new QGridLayout;
    metrics->setSpacing(10);
    const auto addMetric = [&](int column, const QString &name,
                               const QString &caption, const QString &value) {
        auto *frame = new QFrame(this);
        frame->setObjectName(name);
        frame->setProperty("card", true);
        auto *layout = new QVBoxLayout(frame);
        layout->setContentsMargins(13, 10, 13, 10);
        auto *small = new QLabel(caption, frame);
        small->setObjectName(QStringLiteral("metricCaption"));
        auto *large = new QLabel(value, frame);
        large->setObjectName(QStringLiteral("metricValue"));
        layout->addWidget(small);
        layout->addWidget(large);
        metrics->addWidget(frame, 0, column);
        metrics->setColumnStretch(column, 1);
    };
    addMetric(0, QStringLiteral("metricBlue"), QStringLiteral("PONTOS"), QString::number(points.size()));
    addMetric(1, QStringLiteral("metricGreen"), QStringLiteral("CIRCUITOS"), QString::number(circuits.size()));
    addMetric(2, QStringLiteral("metricOrange"), QStringLiteral("QUADRO"),
              hasBoard ? board.id : QStringLiteral("Pendente"));
    addMetric(3, QStringLiteral("metricPurple"), QStringLiteral("CARGA APARENTE"),
              QStringLiteral("%1 VA").arg(dashboardNumber(totalLoadVA)));
    overview->addLayout(metrics);

    auto *next = new QFrame(this);
    next->setObjectName(QStringLiteral("nextStepCard"));
    auto *nextLayout = new QHBoxLayout(next);
    nextLayout->setContentsMargins(18, 15, 16, 15);
    auto *nextText = new QVBoxLayout;
    auto *eyebrow = new QLabel(QStringLiteral("PRÓXIMO PASSO"), next);
    eyebrow->setObjectName(QStringLiteral("nextStepEyebrow"));
    auto *nextHeading = new QLabel(nextTitle, next);
    nextHeading->setObjectName(QStringLiteral("nextStepTitle"));
    auto *nextDescription = new QLabel(nextDetail, next);
    nextDescription->setProperty("role", QStringLiteral("muted"));
    nextDescription->setWordWrap(true);
    nextText->addWidget(eyebrow);
    nextText->addWidget(nextHeading);
    nextText->addWidget(nextDescription);
    nextLayout->addLayout(nextText, 1);
    auto *nextButton = new QCommandLinkButton(QStringLiteral("Executar agora"),
                                               QStringLiteral("Abrir a etapa recomendada"), next);
    nextButton->setProperty("kind", QStringLiteral("primary"));
    nextButton->setMinimumWidth(230);
    connect(nextButton, &QCommandLinkButton::clicked, this,
            [this, nextAction]() { selectAction(nextAction); });
    nextLayout->addWidget(nextButton);
    overview->addWidget(next);

    sectionTitle(overview, QStringLiteral("Ações rápidas"));
    addActionGrid(overview, {
        {QStringLiteral("Inserir ponto"), QStringLiteral("Tomada, iluminação, interruptor ou equipamento"), DashboardAction::InsertPoint, true},
        {QStringLiteral("Gerar fiação"), QStringLiteral("Atualizar eletrodutos e condutores"), DashboardAction::GenerateDiagram, false},
        {QStringLiteral("Configurar circuito"), QStringLiteral("Tensão, fases, condutores e proteção"), DashboardAction::ConfigureCircuit, false},
        {QStringLiteral("Verificar projeto"), QStringLiteral("Localizar pendências antes da entrega"), DashboardAction::VerifyProject, false}
    });

    sectionTitle(overview, QStringLiteral("Andamento do projeto"));
    const bool hasPoints = !points.isEmpty();
    const bool circuitsReady = !circuits.isEmpty() && configuredCount == circuits.size();
    const bool sizingReady = !circuits.isEmpty() && sizedCount == circuits.size();
    auto *progress = new QProgressBar(this);
    progress->setRange(0, 4);
    progress->setValue((hasPoints ? 1 : 0) + (circuitsReady ? 1 : 0) +
                       (hasBoard ? 1 : 0) + (sizingReady ? 1 : 0));
    progress->setTextVisible(false);
    overview->addWidget(progress);
    const auto addStatus = [](QVBoxLayout *layout, const QString &caption,
                              const QString &detail, bool done) {
        auto *row = new QFrame;
        row->setObjectName(QStringLiteral("statusRow"));
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(11, 8, 11, 8);
        auto *icon = new QLabel(done ? QStringLiteral("✓") : QStringLiteral("!"), row);
        icon->setProperty("status", done ? QStringLiteral("done") : QStringLiteral("pending"));
        icon->setAlignment(Qt::AlignCenter);
        icon->setFixedWidth(24);
        line->addWidget(icon);
        auto *words = new QVBoxLayout;
        auto *name = new QLabel(caption, row);
        QFont font = name->font();
        font.setBold(true);
        name->setFont(font);
        auto *description = new QLabel(detail, row);
        description->setProperty("role", QStringLiteral("muted"));
        words->addWidget(name);
        words->addWidget(description);
        line->addLayout(words, 1);
        layout->addWidget(row);
    };
    addStatus(overview, QStringLiteral("Pontos lançados"),
              hasPoints ? QStringLiteral("%1 ponto(s) cadastrado(s)").arg(points.size())
                        : QStringLiteral("Nenhum ponto inserido"), hasPoints);
    addStatus(overview, QStringLiteral("Circuitos configurados"),
              QStringLiteral("%1 de %2 configurado(s)").arg(configuredCount).arg(circuits.size()),
              circuitsReady);
    addStatus(overview, QStringLiteral("Quadro configurado"),
              hasBoard ? QStringLiteral("%1 • %2 V").arg(board.id).arg(board.voltage)
                       : QStringLiteral("Alimentação e proteções pendentes"), hasBoard);
    addStatus(overview, QStringLiteral("Cabos e disjuntores"),
              QStringLiteral("%1 de %2 dimensionado(s)").arg(sizedCount).arg(circuits.size()),
              sizingReady);
    overview->addStretch();

    QVBoxLayout *rooms = createPage(
        QStringLiteral("Ambientes"),
        QStringLiteral("Reconheça os cômodos, meça seus contornos e confira os pontos mínimos."));
    addActionGrid(rooms, {
        {QStringLiteral("Detectar nomes"), QStringLiteral("Ler os ambientes escritos na planta"), DashboardAction::DetectRooms, true},
        {QStringLiteral("Criar contorno"), QStringLiteral("Marcar o limite interno de um ambiente"), DashboardAction::CreateRoomContour, false},
        {QStringLiteral("Medir ambientes"), QStringLiteral("Calcular área e perímetro"), DashboardAction::MeasureRooms, false},
        {QStringLiteral("Excluir contorno"), QStringLiteral("Remover um limite do ElectriCAD"), DashboardAction::DeleteRoomContour, false},
        {QStringLiteral("Ambientes por contorno"), QStringLiteral("Associar automaticamente os pontos internos"), DashboardAction::AssignRoomsByContour, false},
        {QStringLiteral("Atribuir ambiente"), QStringLiteral("Nomear pontos diretamente na planta"), DashboardAction::AssignRoom, false},
        {QStringLiteral("Etiquetar ambientes"), QStringLiteral("Exibir área e perímetro"), DashboardAction::GenerateRoomAnnotations, false},
        {QStringLiteral("Verificar ambientes"), QStringLiteral("Conferir iluminação e tomadas mínimas"), DashboardAction::VerifyRooms, false}
    });
    rooms->addStretch();

    QVBoxLayout *pointPage = createPage(
        QStringLiteral("Pontos elétricos"),
        QStringLiteral("Lance e organize tomadas, iluminação, comandos, equipamentos e caixas."));
    addActionGrid(pointPage, {
        {QStringLiteral("Inserir ponto"), QStringLiteral("Escolher símbolo, circuito, ambiente e carga"), DashboardAction::InsertPoint, true},
        {QStringLiteral("Inserir caixa"), QStringLiteral("Criar um nó de distribuição"), DashboardAction::InsertJunction, false},
        {QStringLiteral("Copiar ponto"), QStringLiteral("Repetir rapidamente um lançamento"), DashboardAction::CopyPoint, false},
        {QStringLiteral("Editar ponto"), QStringLiteral("Alterar símbolo, circuito, grupo ou carga"), DashboardAction::EditPoint, false},
        {QStringLiteral("Mover ponto"), QStringLiteral("Reposicionar diretamente na planta"), DashboardAction::MovePoint, false},
        {QStringLiteral("Girar ponto"), QStringLiteral("Alinhar o símbolo com a parede"), DashboardAction::RotatePoint, false},
        {QStringLiteral("Excluir ponto"), QStringLiteral("Remover o elemento e atualizar o projeto"), DashboardAction::RemovePoint, false}
    });
    sectionTitle(pointPage, QStringLiteral("Pontos cadastrados"));
    auto *pointTable = new QTableWidget(points.size(), 9, this);
    pointTable->setHorizontalHeaderLabels({QStringLiteral("Circuito"), QStringLiteral("Tipo"),
        QStringLiteral("Símbolo"), QStringLiteral("Descrição"), QStringLiteral("Ambiente"),
        QStringLiteral("Grupo"), QStringLiteral("Carga"), QStringLiteral("Ângulo"),
        QStringLiteral("Identificador")});
    prepareDashboardTable(pointTable);
    pointTable->setMinimumHeight(310);
    for (int row = 0; row < points.size(); ++row) {
        const ElectricalPoint &point = points.at(row);
        const QStringList values = {point.circuit, ElectricalModel::typeLabel(point.type),
            dashboardSymbolName(point.symbolVariant), point.description, point.room,
            point.controlGroup,
            (point.type == QStringLiteral("INT") || point.type == QStringLiteral("CX"))
                ? QStringLiteral("—")
                : QStringLiteral("%1 %2").arg(dashboardNumber(point.powerWatts), point.powerUnit),
            QStringLiteral("%1°").arg(dashboardNumber(point.rotationDegrees)),
            point.id.left(8)};
        for (int column = 0; column < values.size(); ++column)
            pointTable->setItem(row, column, new QTableWidgetItem(values.at(column)));
    }
    addSearch(pointPage, pointTable, QStringLiteral("Pesquisar por circuito, ambiente ou descrição..."));
    pointPage->addWidget(pointTable);

    QVBoxLayout *circuitPage = createPage(
        QStringLiteral("Circuitos"),
        QStringLiteral("Organize os pontos, configure a alimentação e acompanhe as pendências."));
    addActionGrid(circuitPage, {
        {QStringLiteral("Sugerir circuitos"), QStringLiteral("Organizar pontos e comandos automaticamente"), DashboardAction::PlanCircuits, true},
        {QStringLiteral("Configurar circuito"), QStringLiteral("Tensão, fases, condutores, cabo e disjuntor"), DashboardAction::ConfigureCircuit, false},
        {QStringLiteral("Atribuir circuito"), QStringLiteral("Alterar vários pontos diretamente na planta"), DashboardAction::AssignCircuit, false}
    });
    sectionTitle(circuitPage, QStringLiteral("Circuitos do projeto"));
    auto *circuitTable = new QTableWidget(circuits.size(), 10, this);
    circuitTable->setHorizontalHeaderLabels({QStringLiteral("Circuito"), QStringLiteral("Descrição"),
        QStringLiteral("Tensão"), QStringLiteral("Fases"), QStringLiteral("Condutores"),
        QStringLiteral("Pontos"), QStringLiteral("Carga"), QStringLiteral("Disjuntor"),
        QStringLiteral("Cabo"), QStringLiteral("Situação")});
    prepareDashboardTable(circuitTable);
    circuitTable->setMinimumHeight(320);
    for (int row = 0; row < circuits.size(); ++row) {
        const CircuitSummary &circuit = circuits.at(row);
        const bool sized = circuit.configured && circuit.breakerAmps > 0.0 &&
                           circuit.cableSquareMm > 0.0;
        const QStringList values = {circuit.id, circuit.description,
            circuit.voltage > 0 ? QStringLiteral("%1 V").arg(circuit.voltage) : QStringLiteral("—"),
            circuit.phases > 0 ? phaseText(circuit.phases) : QStringLiteral("—"),
            circuit.configured ? ElectricalModel::conductorSet(circuit) : QStringLiteral("A definir"),
            QString::number(circuit.pointCount),
            QStringLiteral("%1 VA").arg(dashboardNumber(ElectricalModel::apparentPowerVA(circuit))),
            circuit.breakerAmps > 0.0 ? QStringLiteral("%1 A").arg(dashboardNumber(circuit.breakerAmps)) : QStringLiteral("—"),
            circuit.cableSquareMm > 0.0 ? QStringLiteral("%1 mm²").arg(dashboardNumber(circuit.cableSquareMm, 2)) : QStringLiteral("—"),
            !circuit.configured ? QStringLiteral("Configuração pendente")
                                : sized ? QStringLiteral("Completo") : QStringLiteral("Dimensionar")};
        for (int column = 0; column < values.size(); ++column)
            circuitTable->setItem(row, column, new QTableWidgetItem(values.at(column)));
        circuitTable->item(row, 9)->setBackground(
            !circuit.configured ? QColor(255, 235, 238)
            : sized ? QColor(226, 244, 234) : QColor(255, 245, 224));
    }
    addSearch(circuitPage, circuitTable, QStringLiteral("Pesquisar circuitos..."));
    circuitPage->addWidget(circuitTable);

    QVBoxLayout *wiring = createPage(
        QStringLiteral("Fiação e eletrodutos"),
        QStringLiteral("Gere os condutores e ajuste somente os percursos necessários."));
    addActionGrid(wiring, {
        {QStringLiteral("Gerar fiação na planta"), QStringLiteral("Desenhar fases, neutro, terra, retornos e eletrodutos"), DashboardAction::GenerateDiagram, true},
        {QStringLiteral("Traçar eletroduto"), QStringLiteral("Definir manualmente o percurso"), DashboardAction::TraceRoute, false},
        {QStringLiteral("Excluir eletroduto"), QStringLiteral("Voltar ao percurso automático"), DashboardAction::RemoveRoute, false}
    });
    wiring->addStretch();

    QVBoxLayout *sizing = createPage(
        QStringLiteral("Dimensionamento"),
        QStringLiteral("Calcule condutores, proteções, eletrodutos, demanda e alimentadores."));
    addActionGrid(sizing, {
        {QStringLiteral("Dimensionar circuitos"), QStringLiteral("Selecionar cabos e disjuntores"), DashboardAction::SizeCircuits, true},
        {QStringLiteral("Dimensionar eletrodutos"), QStringLiteral("Calcular ocupação e DN"), DashboardAction::SizeConduits, false},
        {QStringLiteral("Queda de tensão"), QStringLiteral("Conferir percurso, corrente e seção"), DashboardAction::AnalyzeVoltageDrop, false},
        {QStringLiteral("Demanda do quadro"), QStringLiteral("Aplicar simultaneidade e estimar proteção"), DashboardAction::AnalyzeDemand, false},
        {QStringLiteral("Dimensionar alimentador"), QStringLiteral("Calcular disjuntor e cabos da alimentação"), DashboardAction::SizeFeeder, false},
        {QStringLiteral("Entrada de serviço"), QStringLiteral("Categoria, disjuntor e ramal da concessionária"), DashboardAction::SizeServiceEntrance, false}
    });
    sizing->addStretch();

    QVBoxLayout *boardPage = createPage(
        QStringLiteral("Quadro e diagrama unifilar"),
        QStringLiteral("Configure a distribuição e gere os circuitos e proteções."));
    addActionGrid(boardPage, {
        {QStringLiteral("Configurar quadro"), QStringLiteral("Alimentação, disjuntor geral, DR, DPS e alimentador"), DashboardAction::ConfigureBoard, true},
        {QStringLiteral("Gerar quadro e unifilar"), QStringLiteral("Desenhar cargas, proteções e balanceamento"), DashboardAction::GeneratePanel, false}
    });
    sectionTitle(boardPage, QStringLiteral("Resumo do quadro"));
    auto *boardCard = new QFrame(this);
    boardCard->setProperty("card", true);
    auto *boardCardLayout = new QVBoxLayout(boardCard);
    if (hasBoard) {
        auto *boardName = new QLabel(QStringLiteral("%1 — %2").arg(board.id, board.description), boardCard);
        boardName->setObjectName(QStringLiteral("sectionTitle"));
        auto *boardData = new QLabel(
            QStringLiteral("Alimentação: <b>%1</b> &nbsp; • &nbsp; %2 V &nbsp; • &nbsp; %3<br>"
                           "Alimentador: <b>%4</b><br>"
                           "Disjuntor geral: <b>%5</b> &nbsp; • &nbsp; DR: <b>%6</b> &nbsp; • &nbsp; DPS: <b>%7</b>")
                .arg(ElectricalModel::boardConductorSet(board))
                .arg(board.voltage).arg(phaseText(board.phases))
                .arg(ElectricalModel::boardFeederDescription(board))
                .arg(board.mainBreakerAmps > 0.0 ? QStringLiteral("%1 A").arg(dashboardNumber(board.mainBreakerAmps))
                                                  : QStringLiteral("a definir"))
                .arg(board.hasRcd ? QStringLiteral("%1 A / %2 mA").arg(dashboardNumber(board.rcdAmps),
                                                                       dashboardNumber(board.rcdSensitivityMa))
                                  : QStringLiteral("não incluído"))
                .arg(board.hasSpd ? QStringLiteral("incluído") : QStringLiteral("não incluído")),
            boardCard);
        boardData->setWordWrap(true);
        boardCardLayout->addWidget(boardName);
        boardCardLayout->addWidget(boardData);
    } else {
        auto *emptyTitle = new QLabel(QStringLiteral("Quadro ainda não configurado"), boardCard);
        emptyTitle->setObjectName(QStringLiteral("sectionTitle"));
        auto *emptyText = new QLabel(QStringLiteral("Use Configurar quadro para definir a alimentação e as proteções."), boardCard);
        emptyText->setProperty("role", QStringLiteral("muted"));
        boardCardLayout->addWidget(emptyTitle);
        boardCardLayout->addWidget(emptyText);
    }
    boardPage->addWidget(boardCard);
    if (hasBoard) {
        const PhaseBalanceResult balance = ElectricalModel::balancePhases(circuits, board.phases);
        auto *phaseTable = new QTableWidget(balance.phaseLoadsVA.size(), 2, this);
        phaseTable->setHorizontalHeaderLabels({QStringLiteral("Fase"), QStringLiteral("Carga atribuída")});
        prepareDashboardTable(phaseTable);
        phaseTable->setMaximumHeight(190);
        int row = 0;
        for (auto item = balance.phaseLoadsVA.constBegin();
             item != balance.phaseLoadsVA.constEnd(); ++item, ++row) {
            phaseTable->setItem(row, 0, new QTableWidgetItem(item.key()));
            phaseTable->setItem(row, 1, new QTableWidgetItem(
                QStringLiteral("%1 VA").arg(dashboardNumber(item.value()))));
        }
        boardPage->addWidget(phaseTable);
    }
    boardPage->addStretch();

    QVBoxLayout *documents = createPage(
        QStringLiteral("Documentação"),
        QStringLiteral("Prepare a entrega do projeto e seus quantitativos."));
    addActionGrid(documents, {
        {QStringLiteral("Gerar legenda"), QStringLiteral("Listar os símbolos usados"), DashboardAction::GenerateLegend, true},
        {QStringLiteral("Memorial descritivo"), QStringLiteral("Gerar o documento do projeto em ODT ou HTML"), DashboardAction::GenerateMemorial, false},
        {QStringLiteral("Prancha e carimbo"), QStringLiteral("Inserir folha e identificação"), DashboardAction::InsertSheet, false},
        {QStringLiteral("Exportar relatório"), QStringLiteral("Gerar os dados completos para o Excel"), DashboardAction::ExportReport, false},
        {QStringLiteral("Lista de materiais"), QStringLiteral("Quantificar componentes e condutores"), DashboardAction::ExportMaterials, false}
    });
    documents->addStretch();

    QVBoxLayout *checks = createPage(
        QStringLiteral("Verificações"),
        QStringLiteral("Localize pendências e confira as proteções do projeto."));
    addActionGrid(checks, {
        {QStringLiteral("Verificar projeto"), QStringLiteral("Conferir pontos, circuitos, grupos e quadros"), DashboardAction::VerifyProject, true},
        {QStringLiteral("Verificar ambientes"), QStringLiteral("Conferir iluminação e tomadas previstas"), DashboardAction::VerifyRooms, false},
        {QStringLiteral("Verificar DR e DPS"), QStringLiteral("Conferir proteção diferencial e contra surtos"), DashboardAction::CheckProtectionDevices, false},
        {QStringLiteral("Curto-circuito"), QStringLiteral("Verificar interrupção, atuação e seletividade"), DashboardAction::AnalyzeShortCircuit, false}
    });
    checks->addStretch();

    QVBoxLayout *symbols = createPage(
        QStringLiteral("Biblioteca de símbolos"),
        QStringLiteral("Referência visual dos símbolos disponíveis ao inserir um ponto."));
    auto *symbolGrid = new QGridLayout;
    symbolGrid->setSpacing(10);
    const QStringList variants = {QStringLiteral("TUG_BAIXA"), QStringLiteral("TUG_MEDIA"),
        QStringLiteral("TUG_ALTA"), QStringLiteral("TUG_PISO"), QStringLiteral("LUZ_TETO"),
        QStringLiteral("LUZ_PAREDE"), QStringLiteral("LUZ_LINEAR"), QStringLiteral("INT_SIMPLES"),
        QStringLiteral("INT_DUPLO"), QStringLiteral("INT_TRIPLO"), QStringLiteral("INT_PARALELO"),
        QStringLiteral("INT_INTERMEDIARIO"), QStringLiteral("CX_PASSAGEM"), QStringLiteral("EQUIP_TUE"),
        QStringLiteral("EQUIP_CHUVEIRO"), QStringLiteral("EQUIP_AR"), QStringLiteral("EQUIP_MOTOR")};
    for (int index = 0; index < variants.size(); ++index) {
        auto *symbol = new QToolButton(this);
        symbol->setObjectName(QStringLiteral("symbolCard"));
        symbol->setText(dashboardSymbolName(variants.at(index)));
        symbol->setIcon(dashboardSymbolIcon(variants.at(index)));
        symbol->setIconSize(QSize(104, 58));
        symbol->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        symbol->setMinimumSize(170, 96);
        symbol->setToolTip(QStringLiteral("Disponível em Inserir ponto elétrico"));
        symbolGrid->addWidget(symbol, index / 4, index % 4);
    }
    for (int column = 0; column < 4; ++column) symbolGrid->setColumnStretch(column, 1);
    symbols->addLayout(symbolGrid);
    auto *insertButton = new QCommandLinkButton(QStringLiteral("Inserir ponto elétrico"),
                                                 QStringLiteral("Abrir a seleção completa de símbolos"), this);
    insertButton->setProperty("kind", QStringLiteral("primary"));
    connect(insertButton, &QCommandLinkButton::clicked, this,
            [this]() { selectAction(DashboardAction::InsertPoint); });
    symbols->addWidget(insertButton);

    connect(navigation, &QListWidget::currentRowChanged,
            stack, &QStackedWidget::setCurrentIndex);
    navigation->setCurrentRow(0);
}

DashboardAction DashboardDialog::selectedAction() const
{
    return m_action;
}

void DashboardDialog::selectAction(DashboardAction action)
{
    m_action = action;
    accept();
}





