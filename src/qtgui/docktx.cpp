/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * Copyright 2026 Md. Fazlul Karim.
 *
 * Gqrx is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3, or (at your option)
 * any later version.
 *
 * Gqrx is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Gqrx; see the file COPYING.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street,
 * Boston, MA 02110-1301, USA.
 */
#include "qtgui/docktx.h"
#include "ui_docktx.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <QMapIterator>

DockTx::DockTx(QWidget *parent)
    : QDockWidget(parent),
      ui(new Ui::DockTx),
      m_mode(TX_MOD_OFF),
      m_rxFreqHz(144500000),
      m_splitTxFreqHz(144500000),
      m_savedCtcssHz(100.0f),
      m_savedDcsOctal(23),
      m_savedDcsInverted(false)
{
    ui->setupUi(this);

    gainLayout = new QGridLayout();
    gainLayout->setObjectName(QString::fromUtf8("txGainLayout"));
    ui->verticalLayout->insertLayout(3, gainLayout);

    connect(ui->cwTextEdit, SIGNAL(returnPressed()), this, SLOT(on_cwSendButton_clicked()));

    ui->antLabel->setVisible(false);
    ui->txAntSelector->setVisible(false);

    setTxMode(TX_MOD_OFF);
    updatePttAppearance(false);
}

DockTx::~DockTx()
{
    clearGainWidgets();
    delete gainLayout;
    delete ui;
}

void DockTx::readSettings(QSettings *settings)
{
    if (!settings)
        return;

    int pwr_pct = settings->value("tx/rf_power_pct", 80).toInt();
    setRfPower(static_cast<float>(pwr_pct) / 100.0f);
    emit rfPowerChanged(rfPower());

    int mic_tenth_db = settings->value("tx/mic_gain_tenth_db", 0).toInt();
    setMicGainDb(static_cast<float>(mic_tenth_db) / 10.0f);
    emit micGainChanged(micGainDb());

    bool split = settings->value("tx/split_enabled", false).toBool();
    qint64 split_freq = settings->value("tx/split_frequency", m_rxFreqHz).toLongLong();
    if (split_freq > 0)
        m_splitTxFreqHz = split_freq;
    setSplitEnabled(split);
    if (split)
        setTxFrequency(m_splitTxFreqHz);
    emit splitChanged(isSplitEnabled());
    emit txFreqChanged(txFrequency());

    int wpm = settings->value("tx/cw_wpm", 20).toInt();
    ui->cwWpmSpinBox->setValue(wpm);
    emit cwWpmChanged(ui->cwWpmSpinBox->value());

    m_savedCtcssHz = settings->value("tx/ctcss_hz", 100.0f).toFloat();
    m_savedDcsOctal = settings->value("tx/dcs_octal", 23).toInt();
    m_savedDcsInverted = settings->value("tx/dcs_inverted", false).toBool();

    int tone_mode = settings->value("tx/tone_mode", 0).toInt();
    if (tone_mode < 0 || tone_mode > 2)
        tone_mode = 0;
    ui->toneModeCombo->setCurrentIndex(tone_mode);
    populateToneValues(tone_mode);

    if (ui->txAntSelector->count() > 1)
    {
        QString ant = settings->value("tx/antenna", "").toString();
        if (!ant.isEmpty())
        {
            setAntenna(ant);
            emit antennaSelected(ui->txAntSelector->currentText());
        }
    }

    if (settings->contains("tx/gains"))
    {
        QMap<QString, QVariant> allgains = settings->value("tx/gains").toMap();
        QMapIterator<QString, QVariant> it(allgains);
        while (it.hasNext())
        {
            it.next();
            double gval = 0.1 * static_cast<double>(it.value().toInt());
            if (setGain(it.key(), gval))
                emit gainChanged(it.key(), gval);
        }
    }
}

void DockTx::saveSettings(QSettings *settings)
{
    if (!settings)
        return;

    settings->setValue("tx/rf_power_pct", ui->rfPowerSlider->value());
    settings->setValue("tx/mic_gain_tenth_db", ui->micGainSlider->value());
    settings->setValue("tx/split_enabled", isSplitEnabled());
    settings->setValue("tx/split_frequency", m_splitTxFreqHz);
    settings->setValue("tx/cw_wpm", ui->cwWpmSpinBox->value());
    settings->setValue("tx/tone_mode", ui->toneModeCombo->currentIndex());
    settings->setValue("tx/ctcss_hz", static_cast<double>(m_savedCtcssHz));
    settings->setValue("tx/dcs_octal", m_savedDcsOctal);
    settings->setValue("tx/dcs_inverted", m_savedDcsInverted);

    if (ui->txAntSelector->count() > 1)
        settings->setValue("tx/antenna", ui->txAntSelector->currentText());
    else
        settings->remove("tx/antenna");

    QMap<QString, QVariant> gains;
    getGains(&gains);
    if (gains.isEmpty())
        settings->remove("tx/gains");
    else
        settings->setValue("tx/gains", gains);
}

void DockTx::setPttState(bool transmitting)
{
    ui->pttButton->blockSignals(true);
    ui->pttButton->setChecked(transmitting);
    ui->pttButton->blockSignals(false);
    updatePttAppearance(transmitting);
}

bool DockTx::pttState() const
{
    return ui->pttButton->isChecked();
}

void DockTx::updatePttAppearance(bool transmitting)
{
    if (transmitting)
    {
        ui->pttButton->setText(tr("ON AIR (TX)"));
        ui->pttButton->setStyleSheet(
            "QPushButton { background-color: #c62828; color: #ffffff; font-weight: bold; }");
    }
    else
    {
        ui->pttButton->setText(tr("PTT (Transmit)"));
        ui->pttButton->setStyleSheet(QString());
        ui->telemetryLabel->setText(m_mode == TX_MOD_OFF
            ? tr("Select AM, NFM, SSB, or CW mode")
            : tr("Standby"));
    }
}

void DockTx::setTxMode(tx_mod_mode mode)
{
    m_mode = mode;

    QString name;
    switch (mode)
    {
    case TX_MOD_AM:  name = "AM";   break;
    case TX_MOD_NFM: name = "NFM";  break;
    case TX_MOD_LSB: name = "LSB";  break;
    case TX_MOD_USB: name = "USB";  break;
    case TX_MOD_CWL: name = "CW-L"; break;
    case TX_MOD_CWU: name = "CW-U"; break;
    default:         name = "Off";  break;
    }

    ui->modeLabel->setText(name);
    ui->pttButton->setEnabled(mode != TX_MOD_OFF);

    bool is_nfm = (mode == TX_MOD_NFM);
    ui->toneLabel->setEnabled(is_nfm);
    ui->toneModeCombo->setEnabled(is_nfm);
    ui->toneValueCombo->setEnabled(is_nfm && ui->toneModeCombo->currentIndex() > 0);

    bool is_cw = (mode == TX_MOD_CWL || mode == TX_MOD_CWU);
    ui->cwLabel->setEnabled(is_cw);
    ui->cwWpmSpinBox->setEnabled(is_cw);
    ui->cwTextEdit->setEnabled(is_cw);
    ui->cwSendButton->setEnabled(is_cw);

    if (!pttState())
        updatePttAppearance(false);
}

void DockTx::setRxFrequency(qint64 rx_freq_hz)
{
    m_rxFreqHz = rx_freq_hz;
    if (!isSplitEnabled())
    {
        ui->txFreqSpinBox->blockSignals(true);
        ui->txFreqSpinBox->setValue(static_cast<double>(rx_freq_hz) * 1.0e-6);
        ui->txFreqSpinBox->blockSignals(false);
    }
}

void DockTx::setSplitEnabled(bool enabled)
{
    ui->splitCheckBox->blockSignals(true);
    ui->splitCheckBox->setChecked(enabled);
    ui->splitCheckBox->blockSignals(false);

    ui->txFreqSpinBox->setEnabled(enabled);
    ui->txFreqSpinBox->blockSignals(true);
    if (enabled)
        ui->txFreqSpinBox->setValue(static_cast<double>(m_splitTxFreqHz) * 1.0e-6);
    else
        ui->txFreqSpinBox->setValue(static_cast<double>(m_rxFreqHz) * 1.0e-6);
    ui->txFreqSpinBox->blockSignals(false);
}

bool DockTx::isSplitEnabled() const
{
    return ui->splitCheckBox->isChecked();
}

void DockTx::setTxFrequency(qint64 tx_freq_hz)
{
    if (tx_freq_hz <= 0)
        return;
    m_splitTxFreqHz = tx_freq_hz;
    if (isSplitEnabled())
    {
        ui->txFreqSpinBox->blockSignals(true);
        ui->txFreqSpinBox->setValue(static_cast<double>(tx_freq_hz) * 1.0e-6);
        ui->txFreqSpinBox->blockSignals(false);
    }
}

qint64 DockTx::txFrequency() const
{
    if (isSplitEnabled())
        return m_splitTxFreqHz;
    return m_rxFreqHz;
}

void DockTx::setRfPower(float power_0_to_1)
{
    int pct = static_cast<int>(std::lround(std::max(0.0f, std::min(1.0f, power_0_to_1)) * 100.0f));
    ui->rfPowerSlider->blockSignals(true);
    ui->rfPowerSlider->setValue(pct);
    ui->rfPowerSlider->blockSignals(false);
    ui->rfPowerValueLabel->setText(QString("%1%").arg(pct));
}

float DockTx::rfPower() const
{
    return static_cast<float>(ui->rfPowerSlider->value()) / 100.0f;
}

void DockTx::setMicGainDb(float gain_db)
{
    int tenth = static_cast<int>(std::lround(std::max(-30.0f, std::min(30.0f, gain_db)) * 10.0f));
    ui->micGainSlider->blockSignals(true);
    ui->micGainSlider->setValue(tenth);
    ui->micGainSlider->blockSignals(false);
    ui->micGainValueLabel->setText(QString("%1 dB").arg(static_cast<double>(tenth) / 10.0, 0, 'f', 1));
}

float DockTx::micGainDb() const
{
    return static_cast<float>(ui->micGainSlider->value()) / 10.0f;
}

void DockTx::setGainStages(const gain_list_t &gain_list)
{
    clearGainWidgets();

    for (unsigned int i = 0; i < gain_list.size(); i++)
    {
        int start = static_cast<int>(10.0 * gain_list[i].start);
        int stop  = static_cast<int>(10.0 * gain_list[i].stop);
        int step  = std::max(1, static_cast<int>(10.0 * gain_list[i].step));
        int gain  = static_cast<int>(10.0 * gain_list[i].value);

        QLabel *label = new QLabel(QString("%1 ").arg(gain_list[i].name.c_str()), this);
        label->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Minimum);

        QLabel *value = new QLabel(QString(" %1 dB").arg(gain_list[i].value, 0, 'f', 1), this);
        value->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Minimum);

        QSlider *slider = new QSlider(Qt::Horizontal, this);
        slider->setProperty("idx", static_cast<int>(i));
        slider->setProperty("name", QString(gain_list[i].name.c_str()));
        slider->setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::Minimum);
        slider->setRange(start, stop);
        slider->setSingleStep(step);
        slider->setValue(gain);
        if (std::abs(stop - start) > 10 * step)
            slider->setPageStep(10 * step);

        gainLayout->addWidget(label, static_cast<int>(i), 0, Qt::AlignLeft);
        gainLayout->addWidget(slider, static_cast<int>(i), 1);
        gainLayout->addWidget(value, static_cast<int>(i), 2, Qt::AlignLeft);

        gain_labels.push_back(label);
        gain_sliders.push_back(slider);
        value_labels.push_back(value);

        connect(slider, SIGNAL(valueChanged(int)), this, SLOT(sliderValueChanged(int)));
    }
}

bool DockTx::setGain(const QString &name, double value)
{
    for (int idx = 0; idx < gain_sliders.length(); ++idx)
    {
        if (gain_sliders.at(idx)->property("name").toString() == name)
        {
            gain_sliders.at(idx)->setValue(static_cast<int>(std::lround(10.0 * value)));
            return true;
        }
    }
    return false;
}

double DockTx::gain(const QString &name) const
{
    for (int idx = 0; idx < gain_sliders.length(); ++idx)
    {
        if (gain_sliders.at(idx)->property("name").toString() == name)
            return 0.1 * static_cast<double>(gain_sliders.at(idx)->value());
    }
    return 0.0;
}

void DockTx::setAntennas(const std::vector<std::string> &antennas)
{
    ui->txAntSelector->blockSignals(true);
    ui->txAntSelector->clear();
    for (const std::string &ant : antennas)
        ui->txAntSelector->addItem(QString(ant.c_str()));
    ui->txAntSelector->blockSignals(false);

    bool show_ant = (antennas.size() > 1);
    ui->antLabel->setVisible(show_ant);
    ui->txAntSelector->setVisible(show_ant);
}

void DockTx::setAntenna(const QString &antenna)
{
    int idx = ui->txAntSelector->findText(antenna, Qt::MatchExactly);
    if (idx != -1)
        ui->txAntSelector->setCurrentIndex(idx);
}

void DockTx::setTelemetryText(const QString &text)
{
    ui->telemetryLabel->setText(text);
}

void DockTx::on_pttButton_toggled(bool checked)
{
    updatePttAppearance(checked);
    emit pttToggled(checked);
}

void DockTx::on_splitCheckBox_toggled(bool checked)
{
    ui->txFreqSpinBox->setEnabled(checked);
    ui->txFreqSpinBox->blockSignals(true);
    if (checked)
    {
        if (m_splitTxFreqHz <= 0)
            m_splitTxFreqHz = m_rxFreqHz;
        ui->txFreqSpinBox->setValue(static_cast<double>(m_splitTxFreqHz) * 1.0e-6);
    }
    else
    {
        ui->txFreqSpinBox->setValue(static_cast<double>(m_rxFreqHz) * 1.0e-6);
    }
    ui->txFreqSpinBox->blockSignals(false);

    emit splitChanged(checked);
    emit txFreqChanged(txFrequency());
}

void DockTx::on_txFreqSpinBox_valueChanged(double freq_mhz)
{
    qint64 freq_hz = static_cast<qint64>(std::llround(freq_mhz * 1.0e6));
    if (isSplitEnabled())
    {
        m_splitTxFreqHz = freq_hz;
        emit txFreqChanged(freq_hz);
    }
}

void DockTx::on_copyRxButton_clicked()
{
    m_splitTxFreqHz = m_rxFreqHz;
    if (isSplitEnabled())
    {
        ui->txFreqSpinBox->blockSignals(true);
        ui->txFreqSpinBox->setValue(static_cast<double>(m_splitTxFreqHz) * 1.0e-6);
        ui->txFreqSpinBox->blockSignals(false);
        emit txFreqChanged(m_splitTxFreqHz);
    }
}

void DockTx::on_rfPowerSlider_valueChanged(int value)
{
    ui->rfPowerValueLabel->setText(QString("%1%").arg(value));
    emit rfPowerChanged(static_cast<float>(value) / 100.0f);
}

void DockTx::on_micGainSlider_valueChanged(int value)
{
    double db = static_cast<double>(value) / 10.0;
    ui->micGainValueLabel->setText(QString("%1 dB").arg(db, 0, 'f', 1));
    emit micGainChanged(static_cast<float>(db));
}

void DockTx::on_txAntSelector_currentIndexChanged(int index)
{
    if (index >= 0)
        emit antennaSelected(ui->txAntSelector->itemText(index));
}

void DockTx::on_inputSourceCombo_currentIndexChanged(int index)
{
    if (index >= 0)
        emit inputSourceChanged(index);
}

void DockTx::populateToneValues(int tone_mode)
{
    ui->toneValueCombo->blockSignals(true);
    ui->toneValueCombo->clear();

    if (tone_mode == TX_TONE_CTCSS)
    {
        int sel_idx = 0;
        float best_diff = 1.0e9f;
        for (int i = 0; i < tx_modulator::NUM_CTCSS_TONES; ++i)
        {
            float hz = tx_modulator::CTCSS_TONES_HZ[i];
            ui->toneValueCombo->addItem(QString("%1 Hz").arg(static_cast<double>(hz), 0, 'f', 1),
                                        QVariant(static_cast<double>(hz)));
            float diff = std::fabs(hz - m_savedCtcssHz);
            if (diff < best_diff)
            {
                best_diff = diff;
                sel_idx = i;
            }
        }
        ui->toneValueCombo->setCurrentIndex(sel_idx);
        ui->toneValueCombo->setEnabled(m_mode == TX_MOD_NFM);
    }
    else if (tone_mode == TX_TONE_DCS)
    {
        int sel_idx = 0;
        for (int i = 0; i < tx_modulator::NUM_DCS_CODES; ++i)
        {
            int code = tx_modulator::DCS_CODES_OCTAL[i];
            QString normal_lbl = QString("D%1N").arg(code, 3, 10, QChar('0'));
            ui->toneValueCombo->addItem(normal_lbl, QVariant(code));
            if (!m_savedDcsInverted && code == m_savedDcsOctal)
                sel_idx = ui->toneValueCombo->count() - 1;

            QString inv_lbl = QString("D%1I").arg(code, 3, 10, QChar('0'));
            ui->toneValueCombo->addItem(inv_lbl, QVariant(-code));
            if (m_savedDcsInverted && code == m_savedDcsOctal)
                sel_idx = ui->toneValueCombo->count() - 1;
        }
        ui->toneValueCombo->setCurrentIndex(sel_idx);
        ui->toneValueCombo->setEnabled(m_mode == TX_MOD_NFM);
    }
    else
    {
        ui->toneValueCombo->setEnabled(false);
    }

    ui->toneValueCombo->blockSignals(false);
}

void DockTx::on_toneModeCombo_currentIndexChanged(int index)
{
    populateToneValues(index);
    emit toneModeChanged(index);
    if (index > 0 && ui->toneValueCombo->currentIndex() >= 0)
        on_toneValueCombo_currentIndexChanged(ui->toneValueCombo->currentIndex());
}

void DockTx::on_toneValueCombo_currentIndexChanged(int index)
{
    if (index < 0)
        return;

    int mode = ui->toneModeCombo->currentIndex();
    if (mode == TX_TONE_CTCSS)
    {
        m_savedCtcssHz = ui->toneValueCombo->itemData(index).toFloat();
        emit ctcssFreqChanged(m_savedCtcssHz);
    }
    else if (mode == TX_TONE_DCS)
    {
        int encoded = ui->toneValueCombo->itemData(index).toInt();
        m_savedDcsInverted = (encoded < 0);
        m_savedDcsOctal = std::abs(encoded);
        emit dcsCodeChanged(m_savedDcsOctal, m_savedDcsInverted);
    }
}

void DockTx::on_cwWpmSpinBox_valueChanged(int value)
{
    emit cwWpmChanged(value);
}

void DockTx::on_cwSendButton_clicked()
{
    QString text = ui->cwTextEdit->text().trimmed();
    if (text.isEmpty())
        return;
    emit cwSendRequested(text);
    ui->cwTextEdit->clear();
}

void DockTx::clearGainWidgets()
{
    while (!gain_sliders.isEmpty())
    {
        QWidget *w = gain_sliders.takeFirst();
        gainLayout->removeWidget(w);
        delete w;
    }
    while (!gain_labels.isEmpty())
    {
        QWidget *w = gain_labels.takeFirst();
        gainLayout->removeWidget(w);
        delete w;
    }
    while (!value_labels.isEmpty())
    {
        QWidget *w = value_labels.takeFirst();
        gainLayout->removeWidget(w);
        delete w;
    }
}

void DockTx::sliderValueChanged(int value)
{
    QSlider *slider = static_cast<QSlider *>(sender());
    if (!slider)
        return;
    int idx = slider->property("idx").toInt();

    if (slider->singleStep() > 0)
        value = slider->singleStep() * (value / slider->singleStep());

    double gain_db = static_cast<double>(value) / 10.0;
    updateGainLabel(idx, gain_db);
    emit gainChanged(slider->property("name").toString(), gain_db);
}

void DockTx::updateGainLabel(int idx, double value)
{
    if (idx >= 0 && idx < value_labels.length())
        value_labels.at(idx)->setText(QString(" %1 dB").arg(value, 0, 'f', 1));
}

void DockTx::getGains(QMap<QString, QVariant> *gains) const
{
    for (int idx = 0; idx < gain_sliders.length(); ++idx)
    {
        gains->insert(gain_sliders.at(idx)->property("name").toString(),
                      QVariant(gain_sliders.at(idx)->value()));
    }
}
