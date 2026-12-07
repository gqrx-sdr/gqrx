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
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QString>
#include <QStringList>
#include <QTcpSocket>

#include "applications/gqrx/remote_control.h"
#include "qtgui/dockrxopt.h"
#include "test_util.h"

namespace {

/** Send one command and collect `lines` reply lines while pumping the event loop. */
QStringList transact(QTcpSocket &sock, const QString &cmd, int lines = 1)
{
    sock.write((cmd + "\n").toLatin1());
    sock.flush();

    QStringList out;
    QElapsedTimer timer;
    timer.start();
    while (out.size() < lines && timer.elapsed() < 3000)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        while (out.size() < lines && sock.canReadLine())
            out << QString::fromLatin1(sock.readLine()).trimmed();
    }
    return out;
}

QString ask(QTcpSocket &sock, const QString &cmd)
{
    return transact(sock, cmd).value(0);
}

/** Send a command whose reply length is not known in advance. */
QString ask_all(QTcpSocket &sock, const QString &cmd)
{
    sock.write((cmd + "\n").toLatin1());
    sock.flush();

    QString text;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 400)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        text += QString::fromLatin1(sock.readAll());
    }
    return text;
}

void pump(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}

bool connect_client(QTcpSocket &sock, int port)
{
    sock.connectToHost("127.0.0.1", static_cast<quint16>(port));
    QElapsedTimer timer;
    timer.start();
    while (sock.state() != QAbstractSocket::ConnectedState && timer.elapsed() < 3000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    pump(100);   // let the server finish accepting the connection
    return sock.state() == QAbstractSocket::ConnectedState;
}

} // namespace

static void test_tx_unavailable(RemoteControl &remote, QTcpSocket &sock)
{
    remote.setTxAvailable(false);
    remote.setMode(DockRxOpt::MODE_USB);

    CHECK(ask(sock, "t") == "0");
    CHECK(ask(sock, "T 1") == "RPRT 1");
    CHECK(ask(sock, "t") == "0");
    CHECK(ask(sock, "u PTT") == "RPRT 1");
    CHECK(ask(sock, "S 1 VFOB") == "RPRT 1");
    CHECK(ask(sock, "I 144800000") == "RPRT 1");
    CHECK(ask(sock, "l RFPOWER") == "RPRT 1");
    CHECK(ask(sock, "L RFPOWER 0.5") == "RPRT 1");
    CHECK(ask(sock, "l MICGAIN") == "RPRT 1");
    CHECK(ask(sock, "V VFOB") == "RPRT 1");
    CHECK(ask(sock, "v") == "VFOA");

    QStringList split = transact(sock, "s", 2);
    CHECK(split.value(0) == "0");
    CHECK(split.value(1) == "VFOA");

    QString dump = ask_all(sock, "\\dump_state");
    CHECK(dump.contains("0.000000 10000000000.000000 0x2ef -1 -1 0x1 0x0"));
    CHECK(!dump.contains("0x2af 1 1000"));
}

static void test_ptt(RemoteControl &remote, QTcpSocket &sock)
{
    int requests = 0;
    bool accept = true;
    QMetaObject::Connection conn = QObject::connect(&remote, &RemoteControl::newPtt, [&](bool on) {
        ++requests;
        // behave like MainWindow::setPtt(): report back whether keying worked
        remote.setPttStatus(on && accept);
    });

    remote.setTxAvailable(true);

    // no mode selected: nothing to modulate
    remote.setMode(DockRxOpt::MODE_OFF);
    CHECK(ask(sock, "T 1") == "RPRT 1");
    CHECK(requests == 0);

    // receive-only demodulator modes cannot transmit either
    remote.setMode(DockRxOpt::MODE_WFM_MONO);
    CHECK(ask(sock, "T 1") == "RPRT 1");
    CHECK(requests == 0);

    remote.setMode(DockRxOpt::MODE_USB);
    CHECK(ask(sock, "T 1") == "RPRT 0");
    CHECK(requests == 1);
    CHECK(ask(sock, "t") == "1");
    CHECK(ask(sock, "u PTT") == "1");

    CHECK(ask(sock, "T 0") == "RPRT 0");
    CHECK(ask(sock, "t") == "0");

    // Hamlib clients may prefix the VFO name
    CHECK(ask(sock, "T VFOA 1") == "RPRT 0");
    CHECK(ask(sock, "t") == "1");
    CHECK(ask(sock, "T VFOA 0") == "RPRT 0");

    CHECK(ask(sock, "\\set_ptt 1") == "RPRT 0");
    CHECK(ask(sock, "\\get_ptt") == "1");
    CHECK(ask(sock, "U PTT 0") == "RPRT 0");
    CHECK(ask(sock, "\\get_ptt") == "0");

    CHECK(ask(sock, "T foo") == "RPRT 1");
    CHECK(ask(sock, "T -1") == "RPRT 1");

    // keying failure inside the application must be reported to the client
    accept = false;
    CHECK(ask(sock, "T 1") == "RPRT 1");
    CHECK(ask(sock, "t") == "0");

    QObject::disconnect(conn);
}

static void test_split(RemoteControl &remote, QTcpSocket &sock)
{
    remote.setTxAvailable(true);
    remote.setMode(DockRxOpt::MODE_USB);
    remote.setNewFrequency(144300000);

    bool split_on = false;
    qint64 split_freq = 0;
    qint64 rx_freq = 0;
    QMetaObject::Connection c1 = QObject::connect(&remote, &RemoteControl::newSplitVfo, [&](bool on) { split_on = on; });
    QMetaObject::Connection c2 = QObject::connect(&remote, &RemoteControl::newSplitFreq, [&](qint64 f) { split_freq = f; });
    QMetaObject::Connection c3 = QObject::connect(&remote, &RemoteControl::newFrequency, [&](qint64 f) { rx_freq = f; });

    CHECK(ask(sock, "S 1 VFOB") == "RPRT 0");
    pump(20);
    CHECK(split_on);
    QStringList s = transact(sock, "s", 2);
    CHECK(s.value(0) == "1");
    CHECK(s.value(1) == "VFOB");

    CHECK(ask(sock, "I 144800000") == "RPRT 0");
    pump(20);
    CHECK(split_freq == 144800000);
    CHECK(ask(sock, "i") == "144800000");

    CHECK(ask(sock, "S 7 VFOB") == "RPRT 1");
    CHECK(ask(sock, "S 1 VFOC") == "RPRT 1");
    CHECK(ask(sock, "I -5") == "RPRT 1");

    // While VFOB is selected, F/f address the TX frequency, not the receiver
    CHECK(ask(sock, "V VFOB") == "RPRT 0");
    CHECK(ask(sock, "v") == "VFOB");
    CHECK(ask(sock, "F 145000000") == "RPRT 0");
    pump(20);
    CHECK(split_freq == 145000000);
    CHECK(rx_freq == 0);
    CHECK(ask(sock, "f") == "145000000");

    CHECK(ask(sock, "V VFOA") == "RPRT 0");
    CHECK(ask(sock, "f") == "144300000");

    // TX mode follows the generic mode commands
    QStringList m = transact(sock, "x", 2);
    CHECK(m.value(0) == "USB");
    CHECK(ask(sock, "X LSB") == "RPRT 0");

    CHECK(ask(sock, "S 0 VFOA") == "RPRT 0");
    pump(20);
    CHECK(!split_on);
    s = transact(sock, "s", 2);
    CHECK(s.value(0) == "0");

    QObject::disconnect(c1);
    QObject::disconnect(c2);
    QObject::disconnect(c3);
}

static void test_levels(RemoteControl &remote, QTcpSocket &sock)
{
    remote.setTxAvailable(true);
    remote.setMode(DockRxOpt::MODE_NFM);

    gain_list_t stages;
    stages.push_back(gain_t{"IF", 24.0, 0.0, 47.0, 1.0});
    stages.push_back(gain_t{"RF", 0.0, 0.0, 14.0, 14.0});
    remote.setTxGainStages(stages);

    float power = -1.0f;
    float mic = -100.0f;
    QMetaObject::Connection c1 = QObject::connect(&remote, &RemoteControl::newRfPower, [&](float p) { power = p; });
    QMetaObject::Connection c2 = QObject::connect(&remote, &RemoteControl::newMicGain, [&](float g) { mic = g; });

    CHECK(ask(sock, "L RFPOWER 0.5") == "RPRT 0");
    pump(20);
    CHECK(power > 0.49f && power < 0.51f);
    CHECK(ask(sock, "l RFPOWER") == "0.50");

    // out of range values are clamped, not rejected
    CHECK(ask(sock, "L RFPOWER 7") == "RPRT 0");
    CHECK(ask(sock, "l RFPOWER") == "1.00");
    CHECK(ask(sock, "L RFPOWER nope") == "RPRT 1");

    CHECK(ask(sock, "L MICGAIN 1.0") == "RPRT 0");
    pump(20);
    CHECK(mic > 29.9f && mic < 30.1f);
    CHECK(ask(sock, "l MICGAIN") == "1.00");
    CHECK(ask(sock, "L MICGAIN 0.5") == "RPRT 0");
    pump(20);
    CHECK(mic > -0.1f && mic < 0.1f);

    remote.setAlcLevelDb(4.5f);
    CHECK(ask(sock, "l ALC") == "4.5");

    CHECK(ask(sock, "L TX_IF_GAIN 30") == "RPRT 0");
    CHECK(ask(sock, "l TX_IF_GAIN") == "30");
    CHECK(ask(sock, "L TX_IF_GAIN 99") == "RPRT 0");     // clamped to the stage maximum
    CHECK(ask(sock, "l TX_IF_GAIN") == "47");
    CHECK(ask(sock, "L TX_NOPE_GAIN 3") == "RPRT 1");
    CHECK(ask(sock, "l TX_NOPE_GAIN") == "RPRT 1");

    QString levels = ask(sock, "l ?");
    CHECK(levels.contains("RFPOWER"));
    CHECK(levels.contains("MICGAIN"));
    CHECK(levels.contains("TX_IF_GAIN"));

    QString dump = ask_all(sock, "\\dump_state");
    CHECK(dump.contains("0.000000 10000000000.000000 0x2af 1 1000 0x3 0x0"));

    // switching TX off again hides everything
    remote.setTxAvailable(false);
    CHECK(ask(sock, "l RFPOWER") == "RPRT 1");
    CHECK(!ask(sock, "l ?").contains("RFPOWER"));

    QObject::disconnect(c1);
    QObject::disconnect(c2);
}

static void test_cw_text(RemoteControl &remote, QTcpSocket &sock)
{
    QString sent;
    QMetaObject::Connection conn = QObject::connect(&remote, &RemoteControl::newCwText, [&](QString t) { sent = t; });

    remote.setTxAvailable(true);
    remote.setMode(DockRxOpt::MODE_USB);
    CHECK(ask(sock, "b CQ TEST") == "RPRT 1");

    remote.setMode(DockRxOpt::MODE_CWU);
    CHECK(ask(sock, "b CQ TEST") == "RPRT 0");
    pump(20);
    CHECK(sent == "CQ TEST");
    CHECK(ask(sock, "b") == "RPRT 1");

    QObject::disconnect(conn);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    const int port = 17356 + static_cast<int>(QCoreApplication::applicationPid() % 1000);

    RemoteControl remote;
    remote.setPort(port);
    remote.start_server();

    QTcpSocket sock;
    if (!connect_client(sock, port))
    {
        std::fprintf(stderr, "could not connect to remote control server on port %d\n", port);
        return 2;
    }

    test_tx_unavailable(remote, sock);
    test_ptt(remote, sock);
    test_split(remote, sock);
    test_levels(remote, sock);
    test_cw_text(remote, sock);

    sock.close();
    remote.stop_server();
    QCoreApplication::processEvents();
    return test_result();
}
