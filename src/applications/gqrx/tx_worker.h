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
#ifndef TX_WORKER_H
#define TX_WORKER_H

#include "applications/gqrx/tx_audio_capture.h"
#include "applications/gqrx/tx_runtime.h"
#include "applications/gqrx/tx_sink_session.h"

#include <QObject>
#include <QString>
#include <QtGlobal>

#include <memory>

/**
 * Serialized Qt worker for blocking RX/TX ownership transitions.
 *
 * MainWindow must suspend all direct receiver access before queuing a key
 * request and keep it suspended until the corresponding unkey/recovery result.
 */
class tx_worker : public QObject
{
    Q_OBJECT

public:
    explicit tx_worker(receiver *rx, QObject *parent = nullptr);
    ~tx_worker() override;

signals:
    void transitionFinished(quint64 owner,
                            bool keyed,
                            bool ok,
                            int state,
                            const QString &error);
    void shutdownFinished(bool ok, const QString &error);

public slots:
    void requestKey(quint64 owner,
                    int mode,
                    double frequency_hz,
                    double sample_rate,
                    double mic_gain,
                    double tx_gain,
                    const QString &audio_device);
    void requestUnkey(quint64 owner);
    void requestShutdown();

private:
    bool ensureCapture(const QString &audio_device, std::string &error);
    static bool decodeMode(int mode,
                           tx_settings::mode &decoded,
                           std::string &error);
    void emitResult(quint64 owner, bool keyed, bool ok);
    void stopCaptureAfterTransition();

    receiver_tx_session d_rx_session;
    std::unique_ptr<tx_sink_factory> d_factory;
    std::unique_ptr<tx_sink_session> d_sink;
    tx_audio_capture d_capture;
    tx_runtime d_runtime;
    QString d_audio_device;
};

#endif // TX_WORKER_H
