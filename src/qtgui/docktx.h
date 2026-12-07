/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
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
#pragma once

#include <QDockWidget>
#include <QSettings>
#include <QString>

class QLabel;
class QProgressBar;
class QPushButton;
class QSlider;
class QSpinBox;
class QCheckBox;
class QComboBox;

/*! \brief Transmit controls dock. */
class DockTx : public QDockWidget
{
    Q_OBJECT

public:
    explicit DockTx(QWidget *parent = 0);
    ~DockTx();

    void readSettings(QSettings *settings);
    void saveSettings(QSettings *settings);

    int    drive() const;
    double micGain() const;
    double rfGain() const;
    int    txOffsetHz() const;
    bool   splitOn() const;
    float  ctcssFreq() const;

    void setPtt(bool transmitting);
    void setPttEnabled(bool enabled);
    void setModeName(const QString &mode);
    void setStatus(const QString &status);
    void setDriveValue(int percent);
    void setMicGainValue(double gain_db);
    void setRfGainRange(double start, double stop, double step);
    void setRfGain(double gain);
    void setLevel(float dbfs);
    void setOffsetHz(int hz);
    void setSplit(bool on);
    void setCtcss(float freq);

signals:
    void pttToggled(bool transmitting);
    void driveChanged(int percent);
    void micGainChanged(double gain_db);
    void rfGainChanged(double gain_db);
    void offsetChanged(int hz);
    void splitChanged(bool on);
    void ctcssChanged(float freq);

private slots:
    void onPttToggled(bool checked);
    void onDriveChanged(int value);
    void onMicGainChanged(int value);
    void onRfGainChanged(int value);
    void onOffsetChanged(int value);
    void onSplitChanged(int state);
    void onCtcssChanged(int index);

private:
    void updateDriveLabel();
    void updateMicLabel();
    void updateRfLabel();
    void syncPttButton();

    QPushButton  *pttButton;
    QSlider      *driveSlider;
    QSlider      *micSlider;
    QSlider      *rfSlider;
    QSpinBox     *offsetSpin;
    QCheckBox    *splitCheck;
    QComboBox    *ctcssCombo;
    QLabel       *modeLabel;
    QLabel       *statusLabel;
    QLabel       *driveValueLabel;
    QLabel       *micValueLabel;
    QLabel       *rfValueLabel;
    QLabel       *levelLabel;
    QProgressBar *levelBar;

    double d_rf_start;
    double d_rf_stop;
    double d_rf_step;
    double d_rf_gain;
    bool   d_has_rf_range;
    bool   d_transmitting;
};
