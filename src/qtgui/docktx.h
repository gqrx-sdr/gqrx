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
#ifndef DOCKTX_H
#define DOCKTX_H

#include <QDockWidget>
#include <QGridLayout>
#include <QLabel>
#include <QList>
#include <QMap>
#include <QSettings>
#include <QSlider>
#include <QString>
#include <QVariant>
#include <string>
#include <vector>

#include "dsp/tx_modulator.h"
#include "qtgui/dockinputctl.h"

namespace Ui {
    class DockTx;
}

/**
 * @brief Dock widget providing Push-To-Talk (PTT), split frequency, RF drive,
 *        hardware TX gain stages, mic gain, CTCSS/DCS, and CW controls.
 */
class DockTx : public QDockWidget
{
    Q_OBJECT

public:
    explicit DockTx(QWidget *parent = nullptr);
    ~DockTx() override;

    void readSettings(QSettings *settings);
    void saveSettings(QSettings *settings);

    void setPttState(bool transmitting);
    bool pttState() const;

    void setTxMode(tx_mod_mode mode);
    tx_mod_mode txMode() const { return m_mode; }

    void setRxFrequency(qint64 rx_freq_hz);
    void setSplitEnabled(bool enabled);
    bool isSplitEnabled() const;

    void setTxFrequency(qint64 tx_freq_hz);
    qint64 txFrequency() const;

    void setRfPower(float power_0_to_1);
    float rfPower() const;

    void setMicGainDb(float gain_db);
    float micGainDb() const;

    void setGainStages(const gain_list_t &gain_list);
    double gain(const QString &name) const;

    void setAntennas(const std::vector<std::string> &antennas);
    void setAntenna(const QString &antenna);

    void setTelemetryText(const QString &text);

public slots:
    bool setGain(const QString &name, double value);

signals:
    void pttToggled(bool on);
    void splitChanged(bool enabled);
    void txFreqChanged(qint64 freq_hz);
    void rfPowerChanged(float power_0_to_1);
    void micGainChanged(float gain_db);
    void gainChanged(QString name, double value);
    void antennaSelected(QString antenna);
    void inputSourceChanged(int src);
    void toneModeChanged(int mode);
    void ctcssFreqChanged(float tone_hz);
    void dcsCodeChanged(int octal_code, bool inverted);
    void cwWpmChanged(int wpm);
    void cwSendRequested(QString text);

private slots:
    void on_pttButton_toggled(bool checked);
    void on_splitCheckBox_toggled(bool checked);
    void on_txFreqSpinBox_valueChanged(double freq_mhz);
    void on_copyRxButton_clicked();
    void on_rfPowerSlider_valueChanged(int value);
    void on_micGainSlider_valueChanged(int value);
    void on_txAntSelector_currentIndexChanged(int index);
    void on_inputSourceCombo_currentIndexChanged(int index);
    void on_toneModeCombo_currentIndexChanged(int index);
    void on_toneValueCombo_currentIndexChanged(int index);
    void on_cwWpmSpinBox_valueChanged(int value);
    void on_cwSendButton_clicked();
    void sliderValueChanged(int value);

private:
    void clearGainWidgets();
    void updateGainLabel(int idx, double value);
    void getGains(QMap<QString, QVariant> *gains) const;
    void populateToneValues(int tone_mode);
    void updatePttAppearance(bool transmitting);

private:
    Ui::DockTx     *ui;
    QGridLayout    *gainLayout;
    QList<QSlider*> gain_sliders;
    QList<QLabel*>  gain_labels;
    QList<QLabel*>  value_labels;

    tx_mod_mode     m_mode;
    qint64          m_rxFreqHz;
    qint64          m_splitTxFreqHz;
    float           m_savedCtcssHz;
    int             m_savedDcsOctal;
    bool            m_savedDcsInverted;
};

#endif // DOCKTX_H
