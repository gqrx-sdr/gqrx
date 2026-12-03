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
#include "test_check.h"

#include <QApplication>
#include <QSettings>
#include <QTemporaryDir>

#include <cmath>

namespace
{

bool close_to(double a, double b)
{
    return std::abs(a - b) < 0.011;
}

void test_remote_rx_mode_mapping()
{
    TEST_CHECK(DockTxCtl::txModeForRxDemod(DockRxOpt::MODE_AM) == 0);
    TEST_CHECK(DockTxCtl::txModeForRxDemod(DockRxOpt::MODE_AM_SYNC) == 0);
    TEST_CHECK(DockTxCtl::txModeForRxDemod(DockRxOpt::MODE_USB) == 1);
    TEST_CHECK(DockTxCtl::txModeForRxDemod(DockRxOpt::MODE_LSB) == 2);
    TEST_CHECK(DockTxCtl::txModeForRxDemod(DockRxOpt::MODE_NFM) == 3);

    TEST_CHECK(DockTxCtl::txModeForRxDemod(DockRxOpt::MODE_OFF) == -1);
    TEST_CHECK(DockTxCtl::txModeForRxDemod(DockRxOpt::MODE_RAW) == -1);
    TEST_CHECK(DockTxCtl::txModeForRxDemod(DockRxOpt::MODE_CWL) == -1);
    TEST_CHECK(DockTxCtl::txModeForRxDemod(DockRxOpt::MODE_CWU) == -1);
    TEST_CHECK(DockTxCtl::txModeForRxDemod(DockRxOpt::MODE_WFM_MONO) == -1);
    TEST_CHECK(DockTxCtl::txModeForRxDemod(DockRxOpt::MODE_WFM_STEREO) == -1);
    TEST_CHECK(DockTxCtl::txModeForRxDemod(
        DockRxOpt::MODE_WFM_STEREO_OIRT) == -1);
}

void test_default_disabled_and_capability_gate()
{
    QTemporaryDir dir;
    TEST_CHECK(dir.isValid());

    QSettings empty(dir.filePath("empty.ini"), QSettings::IniFormat);
    DockTxCtl dock;
    dock.readSettings(&empty);
    TEST_CHECK(!dock.txEnabled());

    int ptt_events = 0;
    bool last_keyed = false;
    QObject::connect(
        &dock,
        &DockTxCtl::pttRequested,
        [&](bool keyed) {
            ++ptt_events;
            last_keyed = keyed;
        });

    dock.togglePtt();
    TEST_CHECK(ptt_events == 0);

    dock.setCapability(true, QString());
    dock.togglePtt();
    TEST_CHECK(ptt_events == 0); // still disabled by user policy
}

void test_settings_round_trip_and_ptt_gate()
{
    QTemporaryDir dir;
    TEST_CHECK(dir.isValid());

    QSettings source(dir.filePath("source.ini"), QSettings::IniFormat);
    source.setValue("tx/enabled", true);
    source.setValue("tx/mode", 1);
    source.setValue("tx/mic_gain", 0.60);
    source.setValue("tx/gain", 0.35);
    source.setValue("tx/audio_device", "unit-test-input");
    source.sync();

    DockTxCtl dock;
    dock.readSettings(&source);

    // Legacy tx/enabled values are ignored: an input profile may permit TX,
    // but the user must explicitly arm it again in each session/config load.
    TEST_CHECK(!dock.txEnabled());
    TEST_CHECK(dock.mode() == 1);
    TEST_CHECK(close_to(dock.micGain(), 0.60));
    TEST_CHECK(close_to(dock.txGain(), 0.35));
    TEST_CHECK(dock.audioDevice() == QString("unit-test-input"));

    int ptt_events = 0;
    bool last_keyed = false;
    QObject::connect(
        &dock,
        &DockTxCtl::pttRequested,
        [&](bool keyed) {
            ++ptt_events;
            last_keyed = keyed;
        });

    // Enabled in settings is still insufficient until device capability is
    // explicitly qualified.
    dock.togglePtt();
    TEST_CHECK(ptt_events == 0);

    dock.setCapability(true, QString());
    dock.setTxEnabled(true);
    TEST_CHECK(dock.txEnabled());

    // Losing device/policy capability must also clear the session-only arm.
    // Restoring capability alone must never make PTT available again.
    dock.setCapability(false, QStringLiteral("synthetic capability loss"));
    TEST_CHECK(!dock.txEnabled());
    dock.setCapability(true, QString());
    dock.togglePtt();
    TEST_CHECK(ptt_events == 0);

    dock.setTxEnabled(true);
    TEST_CHECK(dock.txEnabled());
    dock.togglePtt();
    TEST_CHECK(ptt_events == 1);
    TEST_CHECK(last_keyed);

    // A dekey during an in-flight RX->TX transition must be preserved.
    dock.setBusy(true);
    dock.togglePtt();
    TEST_CHECK(ptt_events == 2);
    TEST_CHECK(!last_keyed);

    // Once the release is queued, another busy toggle cannot re-key.
    dock.togglePtt();
    TEST_CHECK(ptt_events == 2);
    dock.setBusy(false);

    // During an in-flight TX->RX transition, re-key remains blocked.
    dock.setActive(true);
    dock.setBusy(true);
    dock.togglePtt();
    TEST_CHECK(ptt_events == 2);
    dock.setBusy(false);
    dock.setActive(false);

    QSettings saved(dir.filePath("saved.ini"), QSettings::IniFormat);
    dock.saveSettings(&saved);
    saved.sync();

    TEST_CHECK(!saved.contains("tx/enabled"));
    TEST_CHECK(saved.value("tx/mode").toInt() == 1);
    TEST_CHECK(close_to(saved.value("tx/mic_gain").toDouble(), 0.60));
    TEST_CHECK(close_to(saved.value("tx/gain").toDouble(), 0.35));
    TEST_CHECK(saved.value("tx/audio_device").toString() ==
               QString("unit-test-input"));
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    test_remote_rx_mode_mapping();
    test_default_disabled_and_capability_gate();
    test_settings_round_trip_and_ptt_gate();
    return 0;
}
