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
#include "applications/gqrx/remote_control.h"
#include "test_check.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>

#include <functional>
#include <string>

namespace
{

bool spin_until(const std::function<bool()> &predicate, int timeout_ms = 2000)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < timeout_ms)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    return predicate();
}

quint16 reserve_port()
{
    QTcpServer probe;
    TEST_CHECK(probe.listen(QHostAddress::LocalHost, 0));
    const quint16 port = probe.serverPort();
    probe.close();
    return port;
}

void connect_client(QTcpSocket &socket, quint16 port)
{
    socket.connectToHost(QHostAddress::LocalHost, port);
    TEST_CHECK(spin_until([&]() {
        return socket.state() == QAbstractSocket::ConnectedState;
    }));
}

QByteArray send_and_read(QTcpSocket &socket,
                         const QByteArray &command,
                         int timeout_ms = 2000)
{
    TEST_CHECK(socket.write(command) == command.size());
    TEST_CHECK(socket.flush());
    TEST_CHECK(spin_until([&]() {
        return socket.bytesAvailable() > 0;
    }, timeout_ms));
    return socket.readAll();
}

void test_deferred_owner_aware_ptt()
{
    RemoteControl remote;
    const quint16 port = reserve_port();
    remote.setPort(port);
    remote.setHosts(QStringList() << "127.0.0.1");
    remote.setTxAvailable(true);
    remote.start_server();

    struct request_state {
        bool seen = false;
        bool keyed = false;
        quint64 request_id = 0U;
        quint64 owner_id = 0U;
    } request;

    quint64 disconnected_owner = 0U;
    double changed_mic_gain = -1.0;

    QObject::connect(
        &remote,
        &RemoteControl::pttRequested,
        [&](bool keyed, quint64 request_id, quint64 owner_id) {
            request.seen = true;
            request.keyed = keyed;
            request.request_id = request_id;
            request.owner_id = owner_id;
        });
    QObject::connect(
        &remote,
        &RemoteControl::pttOwnerDisconnected,
        [&](quint64 owner_id) {
            disconnected_owner = owner_id;
        });
    QObject::connect(
        &remote,
        &RemoteControl::txMicGainChanged,
        [&](double value) {
            changed_mic_gain = value;
        });

    QTcpSocket first;
    QTcpSocket second;
    connect_client(first, port);
    connect_client(second, port);

    // MICGAIN is a normalized [0,1] control. RFPOWER remains unsupported
    // because hardware gain is not calibrated RF output power.
    remote.setTxMicGain(0.5);
    TEST_CHECK(send_and_read(first, "l RFPOWER\n") == QByteArray("RPRT 1\n"));
    TEST_CHECK(send_and_read(first, "L RFPOWER 0.700\n") ==
               QByteArray("RPRT 1\n"));
    TEST_CHECK(send_and_read(first, "l MICGAIN\n") == QByteArray("0.500\n"));
    TEST_CHECK(send_and_read(first, "L MICGAIN 0.600\n") ==
               QByteArray("RPRT 0\n"));
    TEST_CHECK(changed_mic_gain == 0.6);
    TEST_CHECK(send_and_read(first, "L MICGAIN -0.1\n") ==
               QByteArray("RPRT 1\n"));

    // A key request is deferred until the hardware transition reports back.
    TEST_CHECK(first.write("T 1\n") == 4);
    TEST_CHECK(first.flush());
    TEST_CHECK(spin_until([&]() { return request.seen; }));
    TEST_CHECK(request.keyed);
    TEST_CHECK(request.request_id != 0U);
    TEST_CHECK(request.owner_id >= 100U);

    for (int i = 0; i < 20; ++i)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::msleep(1);
    }
    TEST_CHECK(first.bytesAvailable() == 0);

    const quint64 first_owner = request.owner_id;
    const quint64 key_request = request.request_id;
    remote.completePtt(key_request, true, true, QString());
    TEST_CHECK(spin_until([&]() { return first.bytesAvailable() > 0; }));
    TEST_CHECK(first.readAll() == QByteArray("RPRT 0\n"));
    TEST_CHECK(send_and_read(first, "t\n") == QByteArray("1\n"));
    TEST_CHECK(send_and_read(first, "L RFPOWER 0.400\n") ==
               QByteArray("RPRT 1\n"));
    TEST_CHECK(send_and_read(first, "L MICGAIN 0.400\n") ==
               QByteArray("RPRT 1\n"));
    TEST_CHECK(send_and_read(first, "l RFPOWER\n") == QByteArray("RPRT 1\n"));
    TEST_CHECK(send_and_read(first, "l MICGAIN\n") == QByteArray("0.600\n"));

    // A different client cannot release another client's TX epoch.
    request = request_state();
    TEST_CHECK(send_and_read(second, "T 0\n") == QByteArray("RPRT 1\n"));
    TEST_CHECK(!request.seen);

    // The owning client can release using the Hamlib function form.
    request = request_state();
    TEST_CHECK(first.write("U PTT 0\n") == 8);
    TEST_CHECK(first.flush());
    TEST_CHECK(spin_until([&]() { return request.seen; }));
    TEST_CHECK(!request.keyed);
    TEST_CHECK(request.owner_id == first_owner);
    TEST_CHECK(first.bytesAvailable() == 0);
    remote.completePtt(request.request_id, true, false, QString());
    TEST_CHECK(spin_until([&]() { return first.bytesAvailable() > 0; }));
    TEST_CHECK(first.readAll() == QByteArray("RPRT 0\n"));
    TEST_CHECK(send_and_read(first, "\\get_ptt\n") == QByteArray("0\n"));

    // During receiver ownership suspension only PTT and connection close are
    // accepted; ordinary tuning cannot race the worker-owned handoff.
    remote.setTxSuspended(true);
    TEST_CHECK(send_and_read(first, "F 145100000\n") == QByteArray("RPRT 1\n"));
    TEST_CHECK(send_and_read(first, "t\n") == QByteArray("0\n"));
    remote.setTxSuspended(false);

    // Key again, then prove disconnect reports the owning identity.
    request = request_state();
    TEST_CHECK(first.write("T 1\n") == 4);
    TEST_CHECK(first.flush());
    TEST_CHECK(spin_until([&]() { return request.seen; }));
    TEST_CHECK(request.owner_id == first_owner);
    remote.completePtt(request.request_id, true, true, QString());
    TEST_CHECK(spin_until([&]() { return first.bytesAvailable() > 0; }));
    TEST_CHECK(first.readAll() == QByteArray("RPRT 0\n"));

    first.disconnectFromHost();
    TEST_CHECK(spin_until([&]() {
        return disconnected_owner == first_owner;
    }));

    second.disconnectFromHost();
    spin_until([&]() {
        return second.state() == QAbstractSocket::UnconnectedState;
    });

    // The rigctl q command must synchronously publish PTT-owner loss.
    remote.setTxState(false, false, 0U);
    disconnected_owner = 0U;
    QTcpSocket third;
    connect_client(third, port);
    request = request_state();
    TEST_CHECK(third.write("T 1\n") == 4);
    TEST_CHECK(third.flush());
    TEST_CHECK(spin_until([&]() { return request.seen; }));
    const quint64 third_owner = request.owner_id;
    remote.completePtt(request.request_id, true, true, QString());
    TEST_CHECK(spin_until([&]() { return third.bytesAvailable() > 0; }));
    TEST_CHECK(third.readAll() == QByteArray("RPRT 0\n"));
    TEST_CHECK(third.write("q\n") == 2);
    TEST_CHECK(third.flush());
    TEST_CHECK(spin_until([&]() {
        return disconnected_owner == third_owner;
    }));

    // Server shutdown must provide the same explicit owner-loss signal.
    remote.setTxState(false, false, 0U);
    disconnected_owner = 0U;
    QTcpSocket fourth;
    connect_client(fourth, port);
    request = request_state();
    TEST_CHECK(fourth.write("T 1\n") == 4);
    TEST_CHECK(fourth.flush());
    TEST_CHECK(spin_until([&]() { return request.seen; }));
    const quint64 fourth_owner = request.owner_id;
    remote.completePtt(request.request_id, true, true, QString());
    TEST_CHECK(spin_until([&]() { return fourth.bytesAvailable() > 0; }));
    TEST_CHECK(fourth.readAll() == QByteArray("RPRT 0\n"));
    remote.stop_server();
    TEST_CHECK(spin_until([&]() {
        return disconnected_owner == fourth_owner;
    }));
}

void test_stop_server_disconnect_is_nonreentrant()
{
    RemoteControl remote;
    const quint16 port = reserve_port();
    remote.setPort(port);
    remote.setHosts(QStringList() << "127.0.0.1");
    remote.start_server();

    int owner_loss_count = 0;
    QObject::connect(
        &remote,
        &RemoteControl::pttOwnerDisconnected,
        [&](quint64 owner) {
            TEST_CHECK(owner != 0U);
            ++owner_loss_count;
        });

    QTcpSocket socket;
    connect_client(socket, port);

    // stop_server() itself owns this teardown. A synchronous disconnected()
    // signal from close() must not re-enter socketDisconnect(), mutate the set
    // being iterated, or publish the same owner loss twice.
    remote.stop_server();
    TEST_CHECK(spin_until([&]() {
        return socket.state() == QAbstractSocket::UnconnectedState;
    }));
    TEST_CHECK(owner_loss_count == 1);
}

void test_disconnect_while_key_pending_reports_owner()
{
    RemoteControl remote;
    const quint16 port = reserve_port();
    remote.setPort(port);
    remote.setHosts(QStringList() << "127.0.0.1");
    remote.setTxAvailable(true);
    remote.start_server();

    quint64 request_id = 0U;
    quint64 owner_id = 0U;
    quint64 disconnected_owner = 0U;

    QObject::connect(
        &remote,
        &RemoteControl::pttRequested,
        [&](bool keyed, quint64 request, quint64 owner) {
            TEST_CHECK(keyed);
            request_id = request;
            owner_id = owner;
        });
    QObject::connect(
        &remote,
        &RemoteControl::pttOwnerDisconnected,
        [&](quint64 owner) {
            disconnected_owner = owner;
        });

    QTcpSocket socket;
    connect_client(socket, port);
    TEST_CHECK(socket.write("T 1\n") == 4);
    TEST_CHECK(socket.flush());
    TEST_CHECK(spin_until([&]() {
        return request_id != 0U && owner_id != 0U;
    }));

    // Vanish before hardware keying reports completion. The application layer
    // relies on this owner-loss signal to latch an automatic unkey behind the
    // in-flight key transition.
    socket.disconnectFromHost();
    TEST_CHECK(spin_until([&]() {
        return disconnected_owner == owner_id;
    }));

    // Late completion must be safe even though the reply socket no longer
    // exists. MainWindow owns the subsequent automatic-dekey policy.
    remote.completePtt(request_id, true, true, QString());
    remote.setTxState(false, false, 0U);
    remote.stop_server();
}

void test_release_queued_behind_key_transition()
{
    RemoteControl remote;
    const quint16 port = reserve_port();
    remote.setPort(port);
    remote.setHosts(QStringList() << "127.0.0.1");
    remote.setTxAvailable(true);
    remote.start_server();

    struct request_state {
        bool seen = false;
        bool keyed = false;
        quint64 request_id = 0U;
        quint64 owner_id = 0U;
    } request;

    QObject::connect(
        &remote,
        &RemoteControl::pttRequested,
        [&](bool keyed, quint64 request_id, quint64 owner_id) {
            request.seen = true;
            request.keyed = keyed;
            request.request_id = request_id;
            request.owner_id = owner_id;
        });

    QTcpSocket socket;
    connect_client(socket, port);

    // Reproduce the safety race: release PTT before the asynchronous key
    // transition has reported completion.
    TEST_CHECK(socket.write("T 1\n") == 4);
    TEST_CHECK(socket.flush());
    TEST_CHECK(spin_until([&]() { return request.seen; }));
    TEST_CHECK(request.keyed);
    const quint64 owner = request.owner_id;
    const quint64 key_request = request.request_id;

    request = request_state();
    TEST_CHECK(socket.write("T 0\n") == 4);
    TEST_CHECK(socket.flush());
    for (int i = 0; i < 20; ++i)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::msleep(1);
    }
    TEST_CHECK(!request.seen);
    TEST_CHECK(socket.bytesAvailable() == 0);

    // Successful key completion must immediately dispatch the preserved
    // release rather than leave the now-unattended epoch transmitting.
    remote.completePtt(key_request, true, true, QString());
    TEST_CHECK(spin_until([&]() { return request.seen; }));
    TEST_CHECK(!request.keyed);
    TEST_CHECK(request.owner_id == owner);
    const quint64 release_request = request.request_id;
    TEST_CHECK(spin_until([&]() { return socket.bytesAvailable() > 0; }));
    TEST_CHECK(socket.readAll() == QByteArray("RPRT 0\n"));

    remote.completePtt(release_request, true, false, QString());
    TEST_CHECK(spin_until([&]() { return socket.bytesAvailable() > 0; }));
    TEST_CHECK(socket.readAll() == QByteArray("RPRT 0\n"));
    TEST_CHECK(send_and_read(socket, "t\n") == QByteArray("0\n"));

    // If keying itself fails, the queued release is already satisfied. Both
    // deferred rigctl commands must still receive a terminal response, but no
    // second hardware transition should be emitted.
    request = request_state();
    TEST_CHECK(socket.write("T 1\n") == 4);
    TEST_CHECK(socket.flush());
    TEST_CHECK(spin_until([&]() { return request.seen; }));
    const quint64 failed_key_request = request.request_id;

    request = request_state();
    TEST_CHECK(socket.write("T 0\n") == 4);
    TEST_CHECK(socket.flush());
    for (int i = 0; i < 20; ++i)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::msleep(1);
    }
    TEST_CHECK(!request.seen);

    remote.completePtt(
        failed_key_request, false, false, QStringLiteral("synthetic key failure"));
    TEST_CHECK(spin_until([&]() { return socket.bytesAvailable() >= 14; }));
    TEST_CHECK(socket.readAll() == QByteArray("RPRT 1\nRPRT 0\n"));
    TEST_CHECK(!request.seen);

    // A sticky ownership fault is not equivalent to an ordinary rejected key:
    // hardware/RF state may be uncertain, so the queued release must fail too.
    request = request_state();
    TEST_CHECK(socket.write("T 1\n") == 4);
    TEST_CHECK(socket.flush());
    TEST_CHECK(spin_until([&]() { return request.seen; }));
    const quint64 faulted_key_request = request.request_id;

    request = request_state();
    TEST_CHECK(socket.write("T 0\n") == 4);
    TEST_CHECK(socket.flush());
    for (int i = 0; i < 20; ++i)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::msleep(1);
    }
    TEST_CHECK(!request.seen);

    remote.setTxFault(true);
    remote.completePtt(
        faulted_key_request, false, false, QStringLiteral("synthetic ownership fault"));
    TEST_CHECK(spin_until([&]() { return socket.bytesAvailable() >= 14; }));
    TEST_CHECK(socket.readAll() == QByteArray("RPRT 1\nRPRT 1\n"));
    TEST_CHECK(!request.seen);

    socket.disconnectFromHost();
    spin_until([&]() {
        return socket.state() == QAbstractSocket::UnconnectedState;
    });
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    test_deferred_owner_aware_ptt();
    test_stop_server_disconnect_is_nonreentrant();
    test_disconnect_while_key_pending_reports_owner();
    test_release_queued_behind_key_transition();
    return 0;
}
