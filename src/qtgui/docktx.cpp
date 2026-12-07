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
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "qtgui/docktx.h"

DockTx::DockTx(QWidget *parent)
    : QDockWidget(parent),
      d_rf_start(0.0),
      d_rf_stop(0.0),
      d_rf_step(1.0),
      d_rf_gain(0.0),
      d_has_rf_range(false),
      d_transmitting(false)
{
    setObjectName("dockTx");
    setWindowTitle(tr("Transmit"));

    auto *widget = new QWidget(this);
    auto *layout = new QVBoxLayout(widget);

    statusLabel = new QLabel(tr("Idle"), widget);
    QFont statusFont = statusLabel->font();
    statusFont.setBold(true);
    statusLabel->setFont(statusFont);
    layout->addWidget(statusLabel);

    modeLabel = new QLabel(tr("Mode: --"), widget);
    layout->addWidget(modeLabel);

    pttButton = new QPushButton(tr("Transmit (PTT)"), widget);
    pttButton->setCheckable(true);
    pttButton->setMinimumHeight(38);
    pttButton->setToolTip(tr("Toggle transmit (Ctrl+Shift+T). Press Esc to stop."));
    pttButton->setStyleSheet(
        "QPushButton:checked { background-color: #b00020; color: white; font-weight: bold; }");
    layout->addWidget(pttButton);

    auto *form = new QFormLayout();

    auto make_row = [widget](QSlider *slider, QLabel *label) {
        auto *row = new QWidget(widget);
        auto *row_layout = new QHBoxLayout(row);
        row_layout->setContentsMargins(0, 0, 0, 0);
        row_layout->addWidget(slider, 1);
        label->setMinimumWidth(70);
        label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        row_layout->addWidget(label);
        return row;
    };

    driveSlider = new QSlider(Qt::Horizontal, widget);
    driveSlider->setRange(0, 100);
    driveSlider->setValue(50);
    driveValueLabel = new QLabel(widget);
    form->addRow(tr("TX drive"), make_row(driveSlider, driveValueLabel));

    micSlider = new QSlider(Qt::Horizontal, widget);
    micSlider->setRange(-20, 20);
    micSlider->setValue(0);
    micValueLabel = new QLabel(widget);
    form->addRow(tr("Mic gain"), make_row(micSlider, micValueLabel));

    rfSlider = new QSlider(Qt::Horizontal, widget);
    rfSlider->setRange(0, 100);
    rfSlider->setValue(0);
    rfSlider->setEnabled(false);
    rfValueLabel = new QLabel(widget);
    form->addRow(tr("TX gain"), make_row(rfSlider, rfValueLabel));

    offsetSpin = new QSpinBox(widget);
    offsetSpin->setRange(-5000, 5000);
    offsetSpin->setValue(0);
    offsetSpin->setSuffix(tr(" kHz"));
    form->addRow(tr("TX offset"), offsetSpin);

    splitCheck = new QCheckBox(tr("Split"), widget);
    form->addRow(splitCheck);

    ctcssCombo = new QComboBox(widget);
    ctcssCombo->addItem(tr("Off"), 0.0);
    ctcssCombo->addItem(tr("67.0 Hz"), 67.0);
    ctcssCombo->addItem(tr("88.5 Hz"), 88.5);
    ctcssCombo->addItem(tr("103.5 Hz"), 103.5);
    ctcssCombo->addItem(tr("123.0 Hz"), 123.0);
    form->addRow(tr("CTCSS"), ctcssCombo);

    layout->addLayout(form);

    levelLabel = new QLabel(tr("TX level: --"), widget);
    layout->addWidget(levelLabel);

    levelBar = new QProgressBar(widget);
    levelBar->setRange(-60, 0);
    levelBar->setValue(-60);
    levelBar->setTextVisible(false);
    layout->addWidget(levelBar);

    auto *note = new QLabel(tr("TX follows the RX demodulator. Transmitting may require "
                               "a licence, suitable filtering and an antenna or dummy load."),
                            widget);
    note->setWordWrap(true);
    QFont noteFont = note->font();
    noteFont.setPointSizeF(noteFont.pointSizeF() * 0.9);
    note->setFont(noteFont);
    layout->addWidget(note);

    layout->addStretch(1);
    setWidget(widget);

    connect(pttButton, &QPushButton::toggled, this, &DockTx::onPttToggled);
    connect(driveSlider, &QSlider::valueChanged, this, &DockTx::onDriveChanged);
    connect(micSlider, &QSlider::valueChanged, this, &DockTx::onMicGainChanged);
    connect(rfSlider, &QSlider::valueChanged, this, &DockTx::onRfGainChanged);
    connect(offsetSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &DockTx::onOffsetChanged);
    connect(splitCheck, &QCheckBox::stateChanged, this, &DockTx::onSplitChanged);
    connect(ctcssCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &DockTx::onCtcssChanged);

    updateDriveLabel();
    updateMicLabel();
    updateRfLabel();
}

DockTx::~DockTx()
{
}

void DockTx::readSettings(QSettings *settings)
{
    int drive_value = settings->value("tx/drive", 50).toInt();
    int mic_value = settings->value("tx/mic_gain", 0).toInt();
    d_rf_gain = settings->value("tx/rf_gain", 0.0).toDouble();
    int offset_value = settings->value("tx/offset_hz", 0).toInt();
    bool split_value = settings->value("tx/split", false).toBool();
    float ctcss_value = settings->value("tx/ctcss", 0.0).toFloat();

    {
        QSignalBlocker block(driveSlider);
        driveSlider->setValue(std::max(0, std::min(100, drive_value)));
    }
    {
        QSignalBlocker block(micSlider);
        micSlider->setValue(std::max(-20, std::min(20, mic_value)));
    }
    {
        QSignalBlocker block(offsetSpin);
        offsetSpin->setValue(std::max(-5000, std::min(5000, offset_value / 1000)));
    }
    {
        QSignalBlocker block(splitCheck);
        splitCheck->setChecked(split_value);
    }
    {
        QSignalBlocker block(ctcssCombo);
        int idx = ctcssCombo->findData((double)ctcss_value);
        ctcssCombo->setCurrentIndex(idx < 0 ? 0 : idx);
    }

    updateDriveLabel();
    updateMicLabel();
    updateRfLabel();
}

void DockTx::saveSettings(QSettings *settings)
{
    settings->setValue("tx/drive", drive());
    settings->setValue("tx/mic_gain", micGain());
    settings->setValue("tx/rf_gain", rfGain());
    settings->setValue("tx/offset_hz", txOffsetHz());
    settings->setValue("tx/split", splitOn());
    settings->setValue("tx/ctcss", ctcssFreq());
}

int DockTx::drive() const
{
    return driveSlider->value();
}

double DockTx::micGain() const
{
    return micSlider->value();
}

double DockTx::rfGain() const
{
    return d_rf_gain;
}

int DockTx::txOffsetHz() const
{
    return offsetSpin->value() * 1000;
}

bool DockTx::splitOn() const
{
    return splitCheck->isChecked();
}

void DockTx::setOffsetHz(int hz)
{
    QSignalBlocker block(offsetSpin);
    offsetSpin->setValue(std::max(-5000, std::min(5000, hz / 1000)));
}

void DockTx::setSplit(bool on)
{
    QSignalBlocker block(splitCheck);
    splitCheck->setChecked(on);
}

float DockTx::ctcssFreq() const
{
    return (float)ctcssCombo->currentData().toDouble();
}

void DockTx::setCtcss(float freq)
{
    QSignalBlocker block(ctcssCombo);
    int idx = ctcssCombo->findData((double)freq);
    ctcssCombo->setCurrentIndex(idx < 0 ? 0 : idx);
}

void DockTx::setPtt(bool transmitting)
{
    d_transmitting = transmitting;

    {
        QSignalBlocker block(pttButton);
        pttButton->setChecked(transmitting);
    }

    if (!transmitting)
        setLevel(-120.0f);

    syncPttButton();
}

void DockTx::setPttEnabled(bool enabled)
{
    pttButton->setEnabled(enabled);
}

void DockTx::setModeName(const QString &mode)
{
    modeLabel->setText(tr("Mode: %1").arg(mode));
}

void DockTx::setStatus(const QString &status)
{
    statusLabel->setText(status);
}

void DockTx::setDriveValue(int percent)
{
    QSignalBlocker block(driveSlider);
    driveSlider->setValue(std::max(0, std::min(100, percent)));
    updateDriveLabel();
}

void DockTx::setMicGainValue(double gain_db)
{
    QSignalBlocker block(micSlider);
    int value = (int)std::round(gain_db);
    micSlider->setValue(std::max(-20, std::min(20, value)));
    updateMicLabel();
}

void DockTx::setRfGainRange(double start, double stop, double step)
{
    d_rf_start = start;
    d_rf_stop = stop;
    d_rf_step = step;
    d_has_rf_range = (stop > start);

    if (!d_has_rf_range)
    {
        d_rf_step = 1.0;
        rfSlider->setEnabled(false);
        updateRfLabel();
        return;
    }

    if (d_rf_step <= 0.0)
        d_rf_step = (stop - start) / 100.0;

    int steps = (int)std::round((stop - start) / d_rf_step);
    QSignalBlocker block(rfSlider);
    rfSlider->setRange(0, std::max(1, steps));
    rfSlider->setEnabled(true);

    int index = (int)std::round((d_rf_gain - d_rf_start) / d_rf_step);
    index = std::max(0, std::min(steps, index));
    rfSlider->setValue(index);
    d_rf_gain = d_rf_start + index * d_rf_step;

    updateRfLabel();
}

void DockTx::setRfGain(double gain)
{
    d_rf_gain = gain;

    if (d_has_rf_range)
    {
        int index = (int)std::round((gain - d_rf_start) / d_rf_step);
        int maximum = rfSlider->maximum();
        index = std::max(0, std::min(maximum, index));

        QSignalBlocker block(rfSlider);
        rfSlider->setValue(index);
        d_rf_gain = d_rf_start + index * d_rf_step;
    }

    updateRfLabel();
}

void DockTx::setLevel(float dbfs)
{
    if (!d_transmitting)
    {
        levelLabel->setText(tr("TX level: --"));
        levelBar->setValue(levelBar->minimum());
        return;
    }

    int value = (int)std::round(dbfs);
    value = std::max(levelBar->minimum(), std::min(levelBar->maximum(), value));
    levelBar->setValue(value);
    levelLabel->setText(tr("TX level: %1 dBFS").arg(dbfs, 0, 'f', 0));
}

void DockTx::onPttToggled(bool checked)
{
    d_transmitting = checked;
    syncPttButton();
    emit pttToggled(checked);
}

void DockTx::onDriveChanged(int value)
{
    Q_UNUSED(value);
    updateDriveLabel();
    emit driveChanged(driveSlider->value());
}

void DockTx::onMicGainChanged(int value)
{
    Q_UNUSED(value);
    updateMicLabel();
    emit micGainChanged(micSlider->value());
}

void DockTx::onRfGainChanged(int value)
{
    if (!d_has_rf_range)
        return;

    d_rf_gain = d_rf_start + value * d_rf_step;
    updateRfLabel();
    emit rfGainChanged(d_rf_gain);
}

void DockTx::onOffsetChanged(int value)
{
    Q_UNUSED(value);
    emit offsetChanged(offsetSpin->value() * 1000);
}

void DockTx::onSplitChanged(int state)
{
    emit splitChanged(state == Qt::Checked);
}

void DockTx::onCtcssChanged(int index)
{
    Q_UNUSED(index);
    emit ctcssChanged(ctcssFreq());
}

void DockTx::updateDriveLabel()
{
    driveValueLabel->setText(tr("%1 %").arg(driveSlider->value()));
}

void DockTx::updateMicLabel()
{
    micValueLabel->setText(tr("%1 dB").arg(micSlider->value()));
}

void DockTx::updateRfLabel()
{
    if (!d_has_rf_range)
    {
        rfValueLabel->setText(tr("--"));
        return;
    }

    rfValueLabel->setText(tr("%1 dB").arg(d_rf_gain, 0, 'f', 1));
}

void DockTx::syncPttButton()
{
    pttButton->setText(d_transmitting ? tr("Transmitting...") : tr("Transmit (PTT)"));
}
