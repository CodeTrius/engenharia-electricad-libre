#include "dialogs.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include <cmath>

namespace {

QString boardPhaseText(int phases)
{
    if (phases == 1) return QStringLiteral("1F");
    if (phases == 2) return QStringLiteral("2F");
    if (phases == 3) return QStringLiteral("3F");
    return QStringLiteral("?F");
}

void addBoardHelpText(QVBoxLayout *layout, const QString &value)
{
    auto *label = new QLabel(value);
    label->setWordWrap(true);
    label->setStyleSheet(QStringLiteral(
        "QLabel { color: palette(mid); padding: 6px 2px; }"));
    layout->addWidget(label);
}

} // namespace

BoardDialog::BoardDialog(const BoardConfig &board,
                         const QList<BoardConfig> &boards,
                         bool hasExistingBoard,
                         QWidget *parent)
    : QDialog(parent), m_original(board), m_boards(boards)
{
    setWindowTitle(QStringLiteral("Configurar quadro de distribuição"));
    setMinimumWidth(580);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    auto *title = new QLabel(
        QStringLiteral("<span style='font-size:19px; font-weight:700;'>"
                       "Quadro de distribuição</span><br>"
                       "<span style='color:#607d8b;'>%1</span>")
            .arg(hasExistingBoard
                     ? QStringLiteral("Configuração carregada deste desenho")
                     : QStringLiteral("Defina a alimentação e as proteções gerais")),
        this);
    root->addWidget(title);

    auto *identificationGroup = new QGroupBox(QStringLiteral("Identificação"), this);
    auto *identificationForm = new QFormLayout(identificationGroup);
    m_id = new QComboBox(identificationGroup);
    m_id->setEditable(true);
    for (const BoardConfig &existing : m_boards) {
        if (m_id->findText(existing.id, Qt::MatchFixedString) < 0) {
            m_id->addItem(existing.id);
        }
    }
    if (m_id->findText(board.id, Qt::MatchFixedString) < 0) {
        m_id->addItem(board.id);
    }
    m_id->setCurrentText(board.id);

    // Quem alimenta este quadro. A origem é a entrada da concessionária;
    // qualquer outro quadro do projeto pode ser o alimentador.
    m_supplier = new QComboBox(identificationGroup);
    m_supplier->addItem(QStringLiteral("Origem — entrada da concessionária"),
                        QString());
    for (const BoardConfig &existing : m_boards) {
        if (existing.id.compare(board.id, Qt::CaseInsensitive) == 0) continue;
        m_supplier->addItem(existing.id, existing.id);
    }
    const int supplierIndex = m_supplier->findData(board.supplierId);
    m_supplier->setCurrentIndex(supplierIndex >= 0 ? supplierIndex : 0);

    m_description = new QLineEdit(board.description, identificationGroup);
    identificationForm->addRow(QStringLiteral("Identificador:"), m_id);
    identificationForm->addRow(QStringLiteral("Alimentado por:"), m_supplier);
    identificationForm->addRow(QStringLiteral("Descrição:"), m_description);
    root->addWidget(identificationGroup);

    auto *supplyGroup = new QGroupBox(QStringLiteral("Alimentação"), this);
    auto *supplyForm = new QFormLayout(supplyGroup);
    m_voltage = new QComboBox(supplyGroup);
    m_voltage->setEditable(true);
    m_voltage->addItems({QStringLiteral("127"), QStringLiteral("220"),
                         QStringLiteral("380")});
    m_voltage->setCurrentText(QString::number(board.voltage));
    m_phases = new QComboBox(supplyGroup);
    m_phases->addItem(QStringLiteral("Monofásica (1F)"), 1);
    m_phases->addItem(QStringLiteral("Bifásica (2F)"), 2);
    m_phases->addItem(QStringLiteral("Trifásica (3F)"), 3);
    const int phaseIndex = m_phases->findData(board.phases);
    m_phases->setCurrentIndex(phaseIndex >= 0 ? phaseIndex : 1);
    m_neutralRequired = new QCheckBox(QStringLiteral("Incluir neutro"), supplyGroup);
    m_neutralRequired->setChecked(board.neutralRequired);
    m_protectiveEarth = new QCheckBox(QStringLiteral("Incluir condutor de proteção (PE)"),
                                      supplyGroup);
    m_protectiveEarth->setChecked(board.protectiveEarth);
    m_conductorPreview = new QLabel(supplyGroup);
    m_conductorPreview->setStyleSheet(QStringLiteral(
        "QLabel { background:#e8f5e9; border:1px solid #a5d6a7; "
        "border-radius:5px; padding:7px 9px; font-weight:600; }"));
    supplyForm->addRow(QStringLiteral("Tensão:"), m_voltage);
    supplyForm->addRow(QStringLiteral("Sistema:"), m_phases);
    supplyForm->addRow(QStringLiteral("Neutro:"), m_neutralRequired);
    supplyForm->addRow(QStringLiteral("Proteção:"), m_protectiveEarth);
    supplyForm->addRow(QStringLiteral("Condutores:"), m_conductorPreview);
    root->addWidget(supplyGroup);

    auto *feederGroup = new QGroupBox(QStringLiteral("Alimentador cadastrado"), this);
    auto *feederForm = new QFormLayout(feederGroup);
    const auto sectionField = [feederGroup](double value) {
        auto *field = new QDoubleSpinBox(feederGroup);
        field->setRange(0.0, 500.0);
        field->setDecimals(2);
        field->setSingleStep(0.5);
        field->setSuffix(QStringLiteral(" mm²"));
        field->setSpecialValueText(QStringLiteral("A definir"));
        field->setValue(value);
        return field;
    };
    m_feederPhase = sectionField(board.feederPhaseSquareMm);
    m_feederNeutral = sectionField(board.feederNeutralSquareMm);
    m_feederProtectiveEarth =
        sectionField(board.feederProtectiveEarthSquareMm);
    m_feederLength = new QDoubleSpinBox(feederGroup);
    m_feederLength->setRange(0.0, 100000.0);
    m_feederLength->setDecimals(2);
    m_feederLength->setSuffix(QStringLiteral(" m"));
    m_feederLength->setSpecialValueText(QStringLiteral("A definir"));
    m_feederLength->setValue(board.feederLengthMeters);
    // Entre quadros, o comprimento pode vir da planta; a unidade do desenho
    // fica gravada no quadro, junto da escolha.
    m_feederLengthSource = new QComboBox(feederGroup);
    m_feederLengthSource->addItem(QStringLiteral("Informado abaixo"), 0.0);
    m_feederLengthSource->addItem(
        QStringLiteral("Medido na planta — desenho em metros"), 1.0);
    m_feederLengthSource->addItem(
        QStringLiteral("Medido na planta — desenho em centímetros"), 0.01);
    m_feederLengthSource->addItem(
        QStringLiteral("Medido na planta — desenho em milímetros"), 0.001);
    m_feederLengthSource->setToolTip(QStringLiteral(
        "Mede do símbolo do quadro alimentador até o deste quadro, em linha reta "
        "ou pelo percurso traçado com Traçar eletroduto. Use o comprimento "
        "informado quando os quadros estão em plantas de pavimentos diferentes."));
    selectFeederLengthSource(board.feederPlanUnitToMeters);
    // A planta só dá o percurso horizontal: o que o alimentador sobe e
    // desce entre os quadros entra aqui.
    m_feederVertical = new QDoubleSpinBox(feederGroup);
    m_feederVertical->setRange(0.0, 1000.0);
    m_feederVertical->setDecimals(2);
    m_feederVertical->setSingleStep(0.5);
    m_feederVertical->setSuffix(QStringLiteral(" m"));
    m_feederVertical->setToolTip(QStringLiteral(
        "Somado ao percurso medido na planta: descida do quadro alimentador até "
        "o piso ou subida até o teto, e o trecho equivalente até este quadro."));
    m_feederVertical->setValue(board.feederVerticalMeters);
    feederForm->addRow(QStringLiteral("Seção das fases:"), m_feederPhase);
    feederForm->addRow(QStringLiteral("Seção do neutro:"), m_feederNeutral);
    feederForm->addRow(QStringLiteral("Seção do PE:"), m_feederProtectiveEarth);
    feederForm->addRow(QStringLiteral("Comprimento:"), m_feederLengthSource);
    feederForm->addRow(QStringLiteral("Subidas e descidas:"), m_feederVertical);
    feederForm->addRow(QStringLiteral("Comprimento até o QD:"), m_feederLength);
    root->addWidget(feederGroup);

    auto *protectionGroup = new QGroupBox(QStringLiteral("Proteções gerais"), this);
    auto *protectionForm = new QFormLayout(protectionGroup);
    m_mainBreaker = new QDoubleSpinBox(protectionGroup);
    m_mainBreaker->setRange(0.0, 1000.0);
    m_mainBreaker->setDecimals(1);
    m_mainBreaker->setSuffix(QStringLiteral(" A"));
    m_mainBreaker->setSpecialValueText(QStringLiteral("Definir depois"));
    m_mainBreaker->setValue(board.mainBreakerAmps);
    m_hasRcd = new QCheckBox(QStringLiteral("Incluir DR geral"), protectionGroup);
    m_hasRcd->setChecked(board.hasRcd);
    m_rcdAmps = new QDoubleSpinBox(protectionGroup);
    m_rcdAmps->setRange(0.0, 1000.0);
    m_rcdAmps->setDecimals(1);
    m_rcdAmps->setSuffix(QStringLiteral(" A"));
    m_rcdAmps->setSpecialValueText(QStringLiteral("Definir depois"));
    m_rcdAmps->setValue(board.rcdAmps);
    m_rcdSensitivity = new QDoubleSpinBox(protectionGroup);
    m_rcdSensitivity->setRange(0.0, 1000.0);
    m_rcdSensitivity->setDecimals(0);
    m_rcdSensitivity->setSuffix(QStringLiteral(" mA"));
    m_rcdSensitivity->setValue(board.rcdSensitivityMa);
    m_hasSpd = new QCheckBox(QStringLiteral("Incluir DPS"), protectionGroup);
    m_hasSpd->setChecked(board.hasSpd);
    protectionForm->addRow(QStringLiteral("Disjuntor geral:"), m_mainBreaker);
    protectionForm->addRow(QStringLiteral("DR:"), m_hasRcd);
    protectionForm->addRow(QStringLiteral("Corrente nominal do DR:"), m_rcdAmps);
    protectionForm->addRow(QStringLiteral("Sensibilidade do DR:"), m_rcdSensitivity);
    protectionForm->addRow(QStringLiteral("DPS:"), m_hasSpd);
    root->addWidget(protectionGroup);

    addBoardHelpText(root, QStringLiteral(
        "Em um quadro alimentado por duas fases, inclua o neutro quando houver "
        "circuitos monofásicos fase-neutro, como cargas de 127 V em um sistema "
        "127/220 V. Os circuitos terminais de 220 V continuam em F+F, sem neutro."));

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Salvar quadro"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    connect(m_id, &QComboBox::currentTextChanged, this,
            [this](const QString &value) {
                if (!m_loading) loadBoard(value);
            });
    connect(m_phases, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { updateNeutralAvailability(); });
    connect(m_neutralRequired, &QCheckBox::toggled,
            this, [this](bool) { updateNeutralAvailability(); });
    connect(m_protectiveEarth, &QCheckBox::toggled,
            this, [this](bool) { updateNeutralAvailability(); });
    connect(m_hasRcd, &QCheckBox::toggled,
            this, [this](bool) { updateRcdFields(); });
    // Durante loadBoard a lista de alimentadores é refeita; a escolha do
    // comprimento só é revista quando o quadro terminou de carregar.
    connect(m_supplier, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) {
                if (!m_loading) updateFeederLengthSource();
            });
    connect(m_feederLengthSource,
            QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) {
                if (!m_loading) updateFeederLengthSource();
            });

    updateNeutralAvailability();
    updateRcdFields();
    updateFeederLengthSource();
}

BoardConfig BoardDialog::board() const
{
    BoardConfig result = m_original;
    result.id = m_id->currentText().trimmed().toUpper();
    if (result.id.isEmpty()) result.id = QStringLiteral("QD1");
    result.supplierId = m_supplier->currentData().toString().trimmed().toUpper();
    if (result.supplierId.compare(result.id, Qt::CaseInsensitive) == 0) {
        result.supplierId.clear();
    }
    result.description = m_description->text().trimmed();
    result.voltage = m_voltage->currentText().toInt();
    result.phases = m_phases->currentData().toInt();
    result.neutralRequired = m_neutralRequired->isChecked();
    result.protectiveEarth = m_protectiveEarth->isChecked();
    result.feederPhaseSquareMm = m_feederPhase->value();
    result.feederNeutralSquareMm =
        result.neutralRequired ? m_feederNeutral->value() : 0.0;
    result.feederProtectiveEarthSquareMm =
        result.protectiveEarth ? m_feederProtectiveEarth->value() : 0.0;
    result.feederLengthMeters = m_feederLength->value();
    result.feederPlanUnitToMeters = result.supplierId.isEmpty()
        ? 0.0 : m_feederLengthSource->currentData().toDouble();
    result.feederVerticalMeters = m_feederVertical->value();
    result.mainBreakerAmps = m_mainBreaker->value();
    result.hasRcd = m_hasRcd->isChecked();
    result.rcdAmps = m_rcdAmps->value();
    result.rcdSensitivityMa = m_rcdSensitivity->value();
    result.hasSpd = m_hasSpd->isChecked();
    return result;
}

void BoardDialog::loadBoard(const QString &id)
{
    const QString normalized = id.trimmed().toUpper();
    const BoardConfig *existing = nullptr;
    for (const BoardConfig &candidate : m_boards) {
        if (candidate.id.compare(normalized, Qt::CaseInsensitive) == 0) {
            existing = &candidate;
            break;
        }
    }
    // Quadro novo: mantém os valores elétricos da tela como ponto de
    // partida, mas nunca reutiliza as posições gráficas nem a revisão do
    // quadro que estava selecionado.
    if (!existing) {
        const QString previousSupplier =
            m_supplier->currentData().toString().trimmed().toUpper();
        m_loading = true;
        m_original.id = normalized;
        m_original.supplierId.clear();
        m_original.planPlaced = false;
        m_original.planX = 0.0;
        m_original.planY = 0.0;
        m_original.diagramPlaced = false;
        m_original.diagramX = 0.0;
        m_original.diagramY = 0.0;
        m_original.revision = 0;

        // Ao digitar um novo identificador, todos os quadros existentes
        // voltam a ser candidatos a alimentador. Só o identificador que
        // está sendo criado deve ficar fora da lista.
        m_supplier->clear();
        m_supplier->addItem(
            QStringLiteral("Origem — entrada da concessionária"), QString());
        for (const BoardConfig &candidate : m_boards) {
            if (candidate.id.compare(normalized, Qt::CaseInsensitive) == 0) {
                continue;
            }
            m_supplier->addItem(candidate.id, candidate.id);
        }
        const int supplierIndex = m_supplier->findData(previousSupplier);
        m_supplier->setCurrentIndex(supplierIndex >= 0 ? supplierIndex : 0);
        selectFeederLengthSource(0.0);
        m_feederVertical->setValue(0.0);
        m_loading = false;
        updateFeederLengthSource();
        return;
    }

    m_loading = true;
    m_original = *existing;
    m_description->setText(existing->description);
    m_voltage->setCurrentText(QString::number(existing->voltage));
    const int phaseIndex = m_phases->findData(existing->phases);
    if (phaseIndex >= 0) m_phases->setCurrentIndex(phaseIndex);
    m_neutralRequired->setChecked(existing->neutralRequired);
    m_protectiveEarth->setChecked(existing->protectiveEarth);
    m_feederPhase->setValue(existing->feederPhaseSquareMm);
    m_feederNeutral->setValue(existing->feederNeutralSquareMm);
    m_feederProtectiveEarth->setValue(existing->feederProtectiveEarthSquareMm);
    m_feederLength->setValue(existing->feederLengthMeters);
    selectFeederLengthSource(existing->feederPlanUnitToMeters);
    m_feederVertical->setValue(existing->feederVerticalMeters);
    m_mainBreaker->setValue(existing->mainBreakerAmps);
    m_hasRcd->setChecked(existing->hasRcd);
    m_rcdAmps->setValue(existing->rcdAmps);
    m_rcdSensitivity->setValue(existing->rcdSensitivityMa);
    m_hasSpd->setChecked(existing->hasSpd);

    // O próprio quadro não pode se alimentar, então some da lista.
    m_supplier->clear();
    m_supplier->addItem(QStringLiteral("Origem — entrada da concessionária"),
                        QString());
    for (const BoardConfig &candidate : m_boards) {
        if (candidate.id.compare(normalized, Qt::CaseInsensitive) == 0) continue;
        m_supplier->addItem(candidate.id, candidate.id);
    }
    const int supplierIndex = m_supplier->findData(existing->supplierId);
    m_supplier->setCurrentIndex(supplierIndex >= 0 ? supplierIndex : 0);

    m_loading = false;
    updateNeutralAvailability();
    updateRcdFields();
    updateFeederLengthSource();
}

void BoardDialog::selectFeederLengthSource(double planUnitToMeters)
{
    int selected = 0;
    for (int index = 1; index < m_feederLengthSource->count(); ++index) {
        if (std::abs(m_feederLengthSource->itemData(index).toDouble() -
                     planUnitToMeters) < 1.0e-9) {
            selected = index;
        }
    }
    m_feederLengthSource->setCurrentIndex(selected);
}

void BoardDialog::updateFeederLengthSource()
{
    // O quadro alimentado pela origem não tem o outro lado desenhado: a
    // entrada da concessionária não está na planta.
    const bool fedByBoard =
        !m_supplier->currentData().toString().trimmed().isEmpty();
    m_feederLengthSource->setEnabled(fedByBoard);
    if (!fedByBoard) m_feederLengthSource->setCurrentIndex(0);
    const bool measured = m_feederLengthSource->currentData().toDouble() > 0.0;
    m_feederLength->setEnabled(!measured);
    m_feederVertical->setEnabled(measured);
    m_feederLength->setToolTip(measured
        ? QStringLiteral("Medido na planta cada vez que o projeto é lido. "
                         "O valor mostrado é a última medida.")
        : QString());
}

void BoardDialog::updateNeutralAvailability()
{
    const int phases = m_phases->currentData().toInt();
    m_neutralRequired->setEnabled(true);
    m_neutralRequired->setToolTip(
        phases == 2
            ? QStringLiteral(
                  "Marque para alimentar circuitos fase-neutro a partir deste quadro.")
            : QString());

    m_feederNeutral->setEnabled(m_neutralRequired->isChecked());
    m_feederProtectiveEarth->setEnabled(
        m_protectiveEarth->isChecked());

    BoardConfig preview = m_original;
    preview.phases = phases;
    preview.neutralRequired = m_neutralRequired->isChecked();
    preview.protectiveEarth = m_protectiveEarth->isChecked();
    m_conductorPreview->setText(
        QStringLiteral("%1  •  %2")
            .arg(ElectricalModel::boardConductorSet(preview), boardPhaseText(phases)));
}

void BoardDialog::updateRcdFields()
{
    const bool enabled = m_hasRcd->isChecked();
    m_rcdAmps->setEnabled(enabled);
    m_rcdSensitivity->setEnabled(enabled);
}
