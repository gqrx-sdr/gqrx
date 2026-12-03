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
#include "applications/gqrx/tx_worker.h"

#include <QDebug>

#include <string>

tx_worker::tx_worker(receiver *rx, QObject *parent)
    : QObject(parent),
      d_rx_session(*rx),
      d_factory(make_osmosdr_tx_sink_factory()),
      d_sink(new tx_sink_session(*d_factory)),
      d_capture(),
      d_runtime(d_rx_session, *d_sink, d_capture),
      d_audio_device()
{
}

tx_worker::~tx_worker()
{
    // Keep the first RF-off attempt ahead of microphone teardown even if an
    // orderly requestShutdown() was skipped or previously faulted.
    std::string ignored;
    d_runtime.shutdown_tx_resources(ignored);
    d_capture.stop(ignored);
}

bool tx_worker::decodeMode(int mode,
                           tx_settings::mode &decoded,
                           std::string &error)
{
    error.clear();
    switch (mode)
    {
    case 0:
        decoded = tx_settings::mode::am;
        return true;
    case 1:
        decoded = tx_settings::mode::usb;
        return true;
    case 2:
        decoded = tx_settings::mode::lsb;
        return true;
    case 3:
        decoded = tx_settings::mode::nfm;
        return true;
    default:
        error = "unsupported TX mode";
        return false;
    }
}

bool tx_worker::ensureCapture(const QString &audio_device,
                              std::string &error)
{
    error.clear();

    if (d_capture.running() && d_audio_device == audio_device)
        return true;

    if (d_capture.running())
    {
        if (!d_capture.stop(error))
            return false;
        d_audio_device.clear();
    }

    if (!d_capture.start(audio_device.toStdString(), error))
        return false;

    d_audio_device = audio_device;
    return true;
}

void tx_worker::requestKey(quint64 owner,
                           int mode,
                           double frequency_hz,
                           double sample_rate,
                           double mic_gain,
                           double tx_gain,
                           const QString &audio_device)
{
    std::string error;
    tx_settings::mode decoded = tx_settings::mode::nfm;

    // Admission must be checked before microphone capture is touched. A stale
    // or conflicting queued key request must never stop/reopen the capture
    // service that belongs to an already active TX epoch.
    const tx_transition::state runtime_state = d_runtime.state();
    if (runtime_state == tx_transition::state::tx &&
        d_runtime.owner() == owner)
    {
        // Preserve the transition controller's same-owner idempotence without
        // reapplying settings or changing the active capture device.
        emitResult(owner, true, true);
        return;
    }

    if (owner == tx_transition::no_owner ||
        runtime_state != tx_transition::state::rx ||
        d_runtime.owner() != tx_transition::no_owner)
    {
        emit transitionFinished(
            owner,
            true,
            false,
            static_cast<int>(runtime_state),
            QStringLiteral("PTT requester does not have an available RX ownership state"));
        return;
    }

    if (!decodeMode(mode, decoded, error))
    {
        emit transitionFinished(
            owner,
            true,
            false,
            static_cast<int>(d_runtime.state()),
            QString::fromStdString(error));
        return;
    }

    tx_settings settings;
    settings.modulation = decoded;
    settings.frequency_hz = frequency_hz;
    settings.sample_rate = sample_rate;
    settings.audio_rate = tx_settings::default_audio_rate;
    settings.mic_gain = mic_gain;
    settings.tx_gain = tx_gain;

    // Validate and commit settings while RX is still untouched. Opening the
    // microphone is deliberately later so invalid requests cannot acquire an
    // audio device as a side effect.
    if (!d_runtime.set_settings(settings, error))
    {
        emit transitionFinished(
            owner,
            true,
            false,
            static_cast<int>(d_runtime.state()),
            QString::fromStdString(error));
        return;
    }

    if (!ensureCapture(audio_device, error))
    {
        emit transitionFinished(
            owner,
            true,
            false,
            static_cast<int>(d_runtime.state()),
            QString::fromStdString(error));
        return;
    }

    const bool ok = d_runtime.key(owner);
    emitResult(owner, true, ok);
    if (d_runtime.state() != tx_transition::state::tx)
        stopCaptureAfterTransition();
}

void tx_worker::requestUnkey(quint64 owner)
{
    const bool ok = d_runtime.unkey(owner);
    emitResult(owner, false, ok);
    if (d_runtime.state() != tx_transition::state::tx)
        stopCaptureAfterTransition();
}

void tx_worker::requestShutdown()
{
    bool ok = true;
    std::string error;

    if (d_runtime.state() == tx_transition::state::tx)
    {
        const tx_transition::owner_id owner = d_runtime.owner();
        if (!d_runtime.unkey(owner))
        {
            ok = false;
            error = d_runtime.last_error();
        }
    }
    else if (d_runtime.state() != tx_transition::state::rx)
    {
        ok = false;
        error = d_runtime.last_error().empty()
            ? "TX runtime is not in a recoverable RX state during shutdown"
            : d_runtime.last_error();
    }

    // Whether the orderly transition succeeded or the runtime was already in
    // sticky FAULT, make the terminal RF graph/sink cleanup attempt before any
    // potentially blocking microphone backend teardown.
    std::string tx_cleanup_error;
    if (!d_runtime.shutdown_tx_resources(tx_cleanup_error))
    {
        ok = false;
        if (!error.empty())
            error += "; ";
        error += tx_cleanup_error;
    }

    std::string capture_error;
    if (!d_capture.stop(capture_error))
    {
        ok = false;
        if (!error.empty())
            error += "; ";
        error += capture_error;
    }

    emit shutdownFinished(ok, QString::fromStdString(error));
}

void tx_worker::stopCaptureAfterTransition()
{
    // RF ownership has already returned to RX (or entered a fail-closed
    // non-TX state) before this backend teardown begins.
    std::string error;
    if (!d_capture.stop(error) && !error.empty())
        qWarning() << "TX microphone capture cleanup:" << error.c_str();
    d_audio_device.clear();
}

void tx_worker::emitResult(quint64 owner, bool keyed, bool ok)
{
    emit transitionFinished(
        owner,
        keyed,
        ok,
        static_cast<int>(d_runtime.state()),
        QString::fromStdString(d_runtime.last_error()));
}
