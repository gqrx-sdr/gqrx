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
#include "qtgui/docktxctl.h"
#include "qtgui/dockrxopt.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>
#include <QWidget>

DockTxCtl::DockTxCtl(QWidget *parent)
    : QDockWidget(tr("Transmit"), parent),
      d_supported(false),
      d_busy(false),
      d_active(false),
      d_capability_reason(tr("TX capability has not been qualified")),
      d_enabled(new QCheckBox(tr("Enable transmit"))),
      d_mode(new QComboBox()),
      d_mic_gain(new QSlider(Qt::Horizontal)),
      d_tx_gain(new QSlider(Qt::Horizontal)),
      d_audio_device(new QLineEdit()),
      d_ptt(new QPushButton(tr("PTT"))),
      d_status(new QLabel())
{
    d_mode->addItem(tr("AM"));
    d_mode->addItem(tr("USB"));
    d_mode->addItem(tr("LSB"));
    d_mode->addItem(tr("NFM"));
    d_mode->setCurrentIndex(3);

    d_mic_gain->setRange(0, 100);
    d_mic_gain->setValue(50);
    d_tx_gain->setRange(0, 100);
    d_tx_gain->setValue(25);

    d_audio_device->setPlaceholderText(
        tr("Default GNU Radio input device"));

    d_ptt->setCheckable(true);
    d_ptt->setMinimumHeight(36);

    auto *form = new QFormLayout();
    form->addRow(tr("Mode"), d_mode);
    form->addRow(tr("Microphone gain"), d_mic_gain);
    form->addRow(tr("TX gain"), d_tx_gain);
    form->addRow(tr("Microphone device"), d_audio_device);

    auto *layout = new QVBoxLayout();
    layout->addWidget(d_enabled);
    layout->addLayout(form);
    layout->addWidget(d_ptt);
    layout->addWidget(d_status);

    auto *container = new QWidget(this);
    container->setLayout(layout);
    setWidget(container);

    connect(d_enabled, &QCheckBox::toggled, this,
            [this](bool enabled) {
                refreshControls();
                emit enabledChanged(enabled);
            });
    connect(d_mic_gain, &QSlider::valueChanged, this,
            [this](int value) {
                emit micGainChanged(static_cast<double>(value) / 100.0);
            });
    connect(d_ptt, &QPushButton::toggled, this,
            [this](bool keyed) {
                if (!d_supported || !d_enabled->isChecked())
                {
                    QSignalBlocker blocker(d_ptt);
                    d_ptt->setChecked(d_active);
                    return;
                }

                if (d_busy)
                {
                    // During RX->TX only, preserve a dekey requested before
                    // the asynchronous key transition completes. Re-keying
                    // during TX->RX remains blocked.
                    if (!d_active && !keyed)
                    {
                        emit pttRequested(false);
                        refreshControls();
                        return;
                    }

                    QSignalBlocker blocker(d_ptt);
                    d_ptt->setChecked(d_active);
                    return;
                }

                emit pttRequested(keyed);
            });

    refreshControls();
}

void DockTxCtl::readSettings(QSettings *settings)
{
    if (!settings)
        return;

    QSignalBlocker enabled_blocker(d_enabled);
    QSignalBlocker ptt_blocker(d_ptt);

    // Arming is intentionally session-only. A saved configuration may allow
    // TX for this input profile, but loading it must never silently re-arm RF.
    d_enabled->setChecked(false);

    int mode = settings->value("tx/mode", 3).toInt();
    if (mode < 0 || mode >= d_mode->count())
        mode = 3;
    d_mode->setCurrentIndex(mode);

    const double mic =
        settings->value("tx/mic_gain", 0.5).toDouble();
    const double gain =
        settings->value("tx/gain", 0.25).toDouble();
    d_mic_gain->setValue(
        qBound(0, static_cast<int>(mic * 100.0 + 0.5), 100));
    d_tx_gain->setValue(
        qBound(0, static_cast<int>(gain * 100.0 + 0.5), 100));

    d_audio_device->setText(
        settings->value("tx/audio_device", "").toString());

    d_active = false;
    d_ptt->setChecked(false);
    refreshControls();
}

void DockTxCtl::saveSettings(QSettings *settings) const
{
    if (!settings)
        return;

    // Do not persist the moment-to-moment RF arm. Remove legacy values so a
    // profile saved by this version cannot reopen already armed.
    settings->remove("tx/enabled");
    settings->setValue("tx/mode", d_mode->currentIndex());
    settings->setValue("tx/mic_gain", micGain());
    settings->setValue("tx/gain", txGain());

    if (d_audio_device->text().isEmpty())
        settings->remove("tx/audio_device");
    else
        settings->setValue("tx/audio_device", d_audio_device->text());
}

bool DockTxCtl::txEnabled() const
{
    return d_enabled->isChecked();
}

void DockTxCtl::setTxEnabled(bool enabled)
{
    // Never let a programmatic arm/disarm mutate the policy control while an
    // ownership transition or active TX epoch is in progress.
    if (d_busy || d_active)
        return;
    d_enabled->setChecked(enabled);
}

int DockTxCtl::mode() const
{
    return d_mode->currentIndex();
}

int DockTxCtl::txModeForRxDemod(int rx_mode)
{
    switch (rx_mode)
    {
    case DockRxOpt::MODE_AM:
    case DockRxOpt::MODE_AM_SYNC:
        return 0; // AM
    case DockRxOpt::MODE_USB:
        return 1; // USB
    case DockRxOpt::MODE_LSB:
        return 2; // LSB
    case DockRxOpt::MODE_NFM:
        return 3; // NFM
    default:
        return -1;
    }
}

double DockTxCtl::micGain() const
{
    return static_cast<double>(d_mic_gain->value()) / 100.0;
}

double DockTxCtl::txGain() const
{
    return static_cast<double>(d_tx_gain->value()) / 100.0;
}

QString DockTxCtl::audioDevice() const
{
    return d_audio_device->text();
}

void DockTxCtl::setCapability(bool supported, const QString &reason)
{
    d_supported = supported;
    d_capability_reason = reason;

    if (!d_supported)
    {
        // Capability loss is a fail-closed boundary. Clear both the active
        // indication and the session-only RF arm so capability restoration
        // cannot silently make PTT available again without an explicit re-arm.
        d_active = false;
        {
            QSignalBlocker blocker(d_ptt);
            d_ptt->setChecked(false);
        }
        {
            QSignalBlocker blocker(d_enabled);
            d_enabled->setChecked(false);
        }
    }
    refreshControls();
}

void DockTxCtl::setBusy(bool busy)
{
    d_busy = busy;
    refreshControls();
}

void DockTxCtl::setActive(bool active)
{
    d_active = active;
    {
        QSignalBlocker blocker(d_ptt);
        d_ptt->setChecked(active);
    }
    d_ptt->setText(active ? tr("PTT — TRANSMITTING") : tr("PTT"));
    refreshControls();
}

void DockTxCtl::setStatus(const QString &status)
{
    d_status->setText(status);
}

void DockTxCtl::togglePtt()
{
    if (!d_supported || !d_enabled->isChecked())
        return;

    if (d_busy)
    {
        // A second shortcut activation during RX->TX means "release as soon
        // as the key transition finishes". Never queue the inverse re-key
        // while TX->RX is already in progress.
        if (!d_active && d_ptt->isChecked())
            d_ptt->setChecked(false);
        return;
    }

    d_ptt->setChecked(!d_ptt->isChecked());
}

void DockTxCtl::setMicGain(double value)
{
    const int slider_value =
        qBound(0, static_cast<int>(value * 100.0 + 0.5), 100);
    d_mic_gain->setValue(slider_value);
}

void DockTxCtl::refreshControls()
{
    d_enabled->setEnabled(d_supported && !d_busy && !d_active);

    const bool configurable =
        d_supported && d_enabled->isChecked() && !d_busy && !d_active;
    d_mode->setEnabled(configurable);
    d_mic_gain->setEnabled(configurable);
    d_tx_gain->setEnabled(configurable);
    d_audio_device->setEnabled(configurable);

    const bool release_during_key =
        d_busy && !d_active && d_ptt->isChecked();
    d_ptt->setEnabled(
        d_supported && d_enabled->isChecked() &&
        (!d_busy || release_during_key));

    if (!d_supported)
        d_status->setText(d_capability_reason);
    else if (d_busy)
        d_status->setText(tr("Switching RX/TX ownership…"));
    else if (d_active)
        d_status->setText(tr("Transmit active"));
    else if (!d_enabled->isChecked())
        d_status->setText(tr("TX disabled"));
    else
        d_status->setText(tr("Ready"));
}
