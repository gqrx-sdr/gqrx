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
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QStringList>
#include <QTcpSocket>
#include <QThread>
#include <cstdio>

#include "applications/gqrx/remote_control.h"

static int failures = 0;

static void check(bool condition, const char *what)
{
    if (!condition)
    {
        std::printf("FAIL: %s\n", what);
        failures++;
    }
    else
    {
        std::printf("ok:   %s\n", what);
    }
}

static QString send_cmd(QTcpSocket &socket, const QString &command)
{
    socket.write(command.toLatin1());
    socket.flush();

    QByteArray data;
    QElapsedTimer timer;
    qint64 last_data_ms = 0;
    timer.start();

    while (timer.elapsed() < 1000)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);

        const QByteArray chunk = socket.readAll();
        if (!chunk.isEmpty())
        {
            data += chunk;
            last_data_ms = timer.elapsed();
        }
        else if (!data.isEmpty() && timer.elapsed() - last_data_ms > 100)
        {
            break;
        }

        QThread::msleep(2);
    }

    return QString::fromLatin1(data).trimmed();
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    RemoteControl rc;
    rc.setHosts(QStringList() << "127.0.0.1" << "::1" << "::ffff:127.0.0.1");
    rc.setTxAvailable(true);

    bool last_ptt = false;
    QObject::connect(&rc, &RemoteControl::newPtt,
                     [&last_ptt](bool on) { last_ptt = on; });

    QTcpSocket socket;
    bool connected = false;
    int port = 17356;

    for (int attempt = 0; attempt < 10 && !connected; attempt++, port++)
    {
        rc.setPort(port);
        rc.start_server();
        socket.connectToHost("127.0.0.1", port);
        connected = socket.waitForConnected(500);
        if (!connected)
            rc.stop_server();
    }

    check(connected, "Remote control server accepts a connection");
    if (!connected)
        return 1;

    check(send_cmd(socket, "t\n") == "0", "PTT starts in receive mode");
    check(send_cmd(socket, "T 1\n") == "RPRT 0", "T 1 is accepted");
    check(last_ptt, "T 1 emits newPtt(true)");
    check(send_cmd(socket, "t\n") == "1", "PTT reads back as transmitting");
    check(send_cmd(socket, "T 0\n") == "RPRT 0", "T 0 is accepted");
    check(!last_ptt, "T 0 emits newPtt(false)");

    check(send_cmd(socket, "L RFPOWER 0.25\n") == "RPRT 0", "Set RFPOWER");
    check(send_cmd(socket, "l RFPOWER\n") == "0.250000", "Get RFPOWER");
    check(send_cmd(socket, "L MICGAIN 0.75\n") == "RPRT 0", "Set MICGAIN");
    check(send_cmd(socket, "l MICGAIN\n") == "0.750000", "Get MICGAIN");

    const QString levels = send_cmd(socket, "l ?\n");
    check(levels.contains("RFPOWER") && levels.contains("MICGAIN"),
          "Level list advertises TX levels");

    const QString state = send_cmd(socket, "\\dump_state\n");
    check(state.contains("0x40003020"), "dump_state advertises TX levels");
    check(state.contains("0x22d"), "dump_state advertises TX modes");

    check(send_cmd(socket, "\\get_ptt\n") == "0", "\\get_ptt alias");

    rc.setTxAvailable(false);
    check(send_cmd(socket, "T 1\n") == "RPRT -11", "PTT is rejected when TX is unavailable");
    check(send_cmd(socket, "T 0\n") == "RPRT 0", "PTT can always be released");

    socket.close();
    rc.stop_server();

    if (failures > 0)
    {
        std::printf("\n%d check(s) failed\n", failures);
        return 1;
    }

    std::printf("\nAll remote TX checks passed\n");
    return 0;
}
