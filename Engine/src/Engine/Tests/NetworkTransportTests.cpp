//
// Created by Monika on 02.12.2026.
//

#include <Engine/Tests/NetworkTransportTests.h>

#include <Utils/Platform/Platform.h>

#include <Codegen/NetworkTransportTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    static constexpr uint16_t LOOPBACK_TEST_PORT = 27015;

    SR_UTILS_NS::TestExecutionResult LoopbackTransportTest::Run() {
        SR_TRACY_ZONE;

        if (!TestRefused())        { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestReliableOrder())  { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestUnreliableLoss()) { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestLatency())        { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestDisconnect())     { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestShutdown())       { return SR_UTILS_NS::TestExecutionResult::Error; }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    bool LoopbackTransportTest::TestRefused() {
        Setup setup;
        setup.network.SetManualTime(setup.time);

        const auto connection = setup.client.Connect("localhost", LOOPBACK_TEST_PORT);
        AdvanceTime(setup, 1.0);

        SR_UTILS_NS::Vector<SR_NETWORK_NS::TransportEvent> events;
        setup.client.Poll(events);

        if (events.size() != 1 || events[0].type != SR_NETWORK_NS::TransportEventType::Disconnected ||
            events[0].reason != SR_NETWORK_NS::DisconnectReason::Refused || events[0].connection != connection
        ) {
            SR_ERROR("LoopbackTransportTest::TestRefused() : expected a refused connection!");
            return false;
        }

        return true;
    }

    bool LoopbackTransportTest::TestReliableOrder() {
        Setup setup;
        setup.network.SetSeed(1);
        setup.network.SetConditions({ 0.05f, 0.04f, 0.f });

        if (!ConnectSetup(setup)) {
            return false;
        }

        constexpr uint32_t messagesCount = 100;
        for (uint32_t i = 0; i < messagesCount; ++i) {
            if (!SendNumber(setup, SR_NETWORK_NS::NetworkChannel::Reliable, i)) {
                SR_ERROR("LoopbackTransportTest::TestReliableOrder() : failed to send a message!");
                return false;
            }

            /// Разброс задержки больше шага отправки: без упорядочивания сообщения переставлялись бы
            AdvanceTime(setup, 0.001);
        }

        AdvanceTime(setup, 1.0);

        SR_UTILS_NS::Vector<SR_NETWORK_NS::TransportEvent> events;
        setup.server.Poll(events);

        if (events.size() != messagesCount) {
            SR_ERROR("LoopbackTransportTest::TestReliableOrder() : expected {} messages, got {}!", messagesCount, events.size());
            return false;
        }

        for (uint32_t i = 0; i < messagesCount; ++i) {
            auto&& event = events[i];

            uint32_t number = 0;
            if (event.type != SR_NETWORK_NS::TransportEventType::Message || event.data.size() != sizeof(number)) {
                SR_ERROR("LoopbackTransportTest::TestReliableOrder() : unexpected event {}!", i);
                return false;
            }

            memcpy(&number, event.data.data(), sizeof(number));
            if (number != i || event.connection != setup.serverConnection || event.channel != SR_NETWORK_NS::NetworkChannel::Reliable) {
                SR_ERROR("LoopbackTransportTest::TestReliableOrder() : message {} is out of order (got {})!", i, number);
                return false;
            }
        }

        return true;
    }

    bool LoopbackTransportTest::TestUnreliableLoss() {
        Setup setup;
        setup.network.SetSeed(7);

        if (!ConnectSetup(setup)) {
            return false;
        }

        setup.network.SetConditions({ 0.f, 0.f, 1.f });

        constexpr uint32_t messagesCount = 50;
        for (uint32_t i = 0; i < messagesCount; ++i) {
            SendNumber(setup, SR_NETWORK_NS::NetworkChannel::Unreliable, i);
        }
        SendNumber(setup, SR_NETWORK_NS::NetworkChannel::Reliable, messagesCount);

        AdvanceTime(setup, 1.0);

        SR_UTILS_NS::Vector<SR_NETWORK_NS::TransportEvent> events;
        setup.server.Poll(events);

        if (events.size() != 1 || events[0].channel != SR_NETWORK_NS::NetworkChannel::Reliable) {
            SR_ERROR("LoopbackTransportTest::TestUnreliableLoss() : with full loss only the reliable message must arrive, got {} events!", events.size());
            return false;
        }

        setup.network.SetConditions({ 0.f, 0.f, 0.5f });

        for (uint32_t i = 0; i < messagesCount; ++i) {
            SendNumber(setup, SR_NETWORK_NS::NetworkChannel::Unreliable, i);
        }

        AdvanceTime(setup, 1.0);

        events.clear();
        setup.server.Poll(events);

        if (events.empty() || events.size() >= messagesCount) {
            SR_ERROR("LoopbackTransportTest::TestUnreliableLoss() : with half loss got {} of {} messages!", events.size(), messagesCount);
            return false;
        }

        return true;
    }

    bool LoopbackTransportTest::TestLatency() {
        Setup setup;
        setup.network.SetConditions({ 0.1f, 0.f, 0.f });

        if (!ConnectSetup(setup)) {
            return false;
        }

        SendNumber(setup, SR_NETWORK_NS::NetworkChannel::Reliable, 42);

        SR_UTILS_NS::Vector<SR_NETWORK_NS::TransportEvent> events;

        AdvanceTime(setup, 0.05);
        setup.server.Poll(events);

        if (!events.empty()) {
            SR_ERROR("LoopbackTransportTest::TestLatency() : the message arrived before the latency passed!");
            return false;
        }

        AdvanceTime(setup, 0.06);
        setup.server.Poll(events);

        if (events.size() != 1) {
            SR_ERROR("LoopbackTransportTest::TestLatency() : the message did not arrive after the latency!");
            return false;
        }

        return true;
    }

    bool LoopbackTransportTest::TestDisconnect() {
        Setup setup;

        if (!ConnectSetup(setup)) {
            return false;
        }

        setup.client.Disconnect(setup.clientConnection);

        if (SendNumber(setup, SR_NETWORK_NS::NetworkChannel::Reliable, 1)) {
            SR_ERROR("LoopbackTransportTest::TestDisconnect() : sending after a local disconnect must fail!");
            return false;
        }

        /// Сервер еще не знает об отключении: отправка проходит, но сообщение теряется
        const uint32_t number = 2;
        if (!setup.server.Send(setup.serverConnection, SR_NETWORK_NS::NetworkChannel::Reliable, &number, sizeof(number))) {
            SR_ERROR("LoopbackTransportTest::TestDisconnect() : sending to a closing connection must not fail!");
            return false;
        }

        AdvanceTime(setup, 1.0);

        SR_UTILS_NS::Vector<SR_NETWORK_NS::TransportEvent> events;
        setup.server.Poll(events);

        if (events.size() != 1 || events[0].type != SR_NETWORK_NS::TransportEventType::Disconnected ||
            events[0].reason != SR_NETWORK_NS::DisconnectReason::Remote || events[0].connection != setup.serverConnection
        ) {
            SR_ERROR("LoopbackTransportTest::TestDisconnect() : the server did not receive the disconnect!");
            return false;
        }

        if (setup.server.Send(setup.serverConnection, SR_NETWORK_NS::NetworkChannel::Reliable, &number, sizeof(number))) {
            SR_ERROR("LoopbackTransportTest::TestDisconnect() : sending to a closed connection must fail!");
            return false;
        }

        events.clear();
        setup.client.Poll(events);

        if (!events.empty()) {
            SR_ERROR("LoopbackTransportTest::TestDisconnect() : the client received events after disconnecting!");
            return false;
        }

        return true;
    }

    bool LoopbackTransportTest::TestShutdown() {
        Setup setup;

        if (!ConnectSetup(setup)) {
            return false;
        }

        setup.server.Shutdown();
        AdvanceTime(setup, 1.0);

        SR_UTILS_NS::Vector<SR_NETWORK_NS::TransportEvent> events;
        setup.client.Poll(events);

        if (events.size() != 1 || events[0].type != SR_NETWORK_NS::TransportEventType::Disconnected) {
            SR_ERROR("LoopbackTransportTest::TestShutdown() : the client did not receive the disconnect!");
            return false;
        }

        const auto connection = setup.client.Connect("localhost", LOOPBACK_TEST_PORT);
        AdvanceTime(setup, 1.0);

        events.clear();
        setup.client.Poll(events);

        if (events.size() != 1 || events[0].reason != SR_NETWORK_NS::DisconnectReason::Refused || events[0].connection != connection) {
            SR_ERROR("LoopbackTransportTest::TestShutdown() : connecting to a stopped server must be refused!");
            return false;
        }

        return true;
    }

    bool LoopbackTransportTest::ConnectSetup(Setup& setup) {
        setup.network.SetManualTime(setup.time);

        if (!setup.server.Listen(LOOPBACK_TEST_PORT)) {
            SR_ERROR("LoopbackTransportTest::ConnectSetup() : failed to listen!");
            return false;
        }

        setup.clientConnection = setup.client.Connect("localhost", LOOPBACK_TEST_PORT);
        AdvanceTime(setup, 1.0);

        SR_UTILS_NS::Vector<SR_NETWORK_NS::TransportEvent> events;
        setup.server.Poll(events);

        if (events.size() != 1 || events[0].type != SR_NETWORK_NS::TransportEventType::Connected) {
            SR_ERROR("LoopbackTransportTest::ConnectSetup() : the server did not receive the connection!");
            return false;
        }

        setup.serverConnection = events[0].connection;

        events.clear();
        setup.client.Poll(events);

        if (events.size() != 1 || events[0].type != SR_NETWORK_NS::TransportEventType::Connected || events[0].connection != setup.clientConnection) {
            SR_ERROR("LoopbackTransportTest::ConnectSetup() : the client did not receive the connection!");
            return false;
        }

        return true;
    }

    void LoopbackTransportTest::AdvanceTime(Setup& setup, double_t seconds) {
        setup.time += seconds;
        setup.network.SetManualTime(setup.time);
    }

    bool LoopbackTransportTest::SendNumber(Setup& setup, SR_NETWORK_NS::NetworkChannel channel, uint32_t number) {
        return setup.client.Send(setup.clientConnection, channel, &number, sizeof(number));
    }

    SR_UTILS_NS::TestExecutionResult CompositeTransportTest::Run() {
        SR_TRACY_ZONE;

        /// Две независимые сети: ID соединений в них совпадают, составной транспорт должен их развести
        SR_NETWORK_NS::LoopbackNetwork firstNetwork;
        SR_NETWORK_NS::LoopbackNetwork secondNetwork;
        firstNetwork.SetManualTime(0.0);
        secondNetwork.SetManualTime(0.0);

        SR_NETWORK_NS::CompositeTransport server;
        server.AddTransport(new SR_NETWORK_NS::LoopbackTransport(&firstNetwork));
        server.AddTransport(new SR_NETWORK_NS::LoopbackTransport(&secondNetwork));

        SR_NETWORK_NS::LoopbackTransport firstClient(&firstNetwork);
        SR_NETWORK_NS::LoopbackTransport secondClient(&secondNetwork);

        if (!server.Listen(LOOPBACK_TEST_PORT)) {
            SR_ERROR("CompositeTransportTest::Run() : failed to listen!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        const auto firstConnection = firstClient.Connect("", LOOPBACK_TEST_PORT);
        const auto secondConnection = secondClient.Connect("", LOOPBACK_TEST_PORT);

        SR_UTILS_NS::Vector<SR_NETWORK_NS::TransportEvent> events;
        server.Poll(events);

        if (events.size() != 2 || events[0].type != SR_NETWORK_NS::TransportEventType::Connected ||
            events[1].type != SR_NETWORK_NS::TransportEventType::Connected || events[0].connection == events[1].connection
        ) {
            SR_ERROR("CompositeTransportTest::Run() : expected two connections with different ids!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        const auto serverFirst = events[0].connection;
        const auto serverSecond = events[1].connection;

        const uint32_t firstNumber = 1;
        const uint32_t secondNumber = 2;
        firstClient.Send(firstConnection, SR_NETWORK_NS::NetworkChannel::Reliable, &firstNumber, sizeof(firstNumber));
        secondClient.Send(secondConnection, SR_NETWORK_NS::NetworkChannel::Reliable, &secondNumber, sizeof(secondNumber));

        events.clear();
        server.Poll(events);

        for (auto&& event : events) {
            uint32_t number = 0;
            if (event.type == SR_NETWORK_NS::TransportEventType::Message && event.data.size() == sizeof(number)) {
                memcpy(&number, event.data.data(), sizeof(number));
            }

            const auto expectedConnection = number == firstNumber ? serverFirst : serverSecond;
            if (number == 0 || event.connection != expectedConnection) {
                SR_ERROR("CompositeTransportTest::Run() : the message came from the wrong connection!");
                return SR_UTILS_NS::TestExecutionResult::Error;
            }
        }

        if (events.size() != 2) {
            SR_ERROR("CompositeTransportTest::Run() : expected two messages, got {}!", events.size());
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!server.Send(serverSecond, SR_NETWORK_NS::NetworkChannel::Reliable, &secondNumber, sizeof(secondNumber))) {
            SR_ERROR("CompositeTransportTest::Run() : failed to send to the second client!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        events.clear();
        firstClient.Poll(events);
        const bool isFirstClientEmpty = events.size() == 1 && events[0].type == SR_NETWORK_NS::TransportEventType::Connected;

        events.clear();
        secondClient.Poll(events);
        const bool isSecondClientReceived = events.size() == 2 && events[1].type == SR_NETWORK_NS::TransportEventType::Message;

        if (!isFirstClientEmpty || !isSecondClientReceived) {
            SR_ERROR("CompositeTransportTest::Run() : the message was routed to the wrong client!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        firstClient.Disconnect(firstConnection);

        events.clear();
        server.Poll(events);

        if (events.size() != 1 || events[0].type != SR_NETWORK_NS::TransportEventType::Disconnected || events[0].connection != serverFirst) {
            SR_ERROR("CompositeTransportTest::Run() : the server did not receive the disconnect!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (server.Send(serverFirst, SR_NETWORK_NS::NetworkChannel::Reliable, &firstNumber, sizeof(firstNumber))) {
            SR_ERROR("CompositeTransportTest::Run() : sending to a disconnected client must fail!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    SocketTransportTest::Peer::Peer(uint64_t applicationVersion)
        : transport([applicationVersion]() {
            SR_NETWORK_NS::SocketTransportSettings settings;
            settings.applicationVersion = applicationVersion;
            return settings;
        }())
    { }

    SR_UTILS_NS::TestExecutionResult SocketTransportTest::Run() {
        SR_TRACY_ZONE;

    #ifndef SR_COMMON_ASIO
        return SR_UTILS_NS::TestExecutionResult::Skipped;
    #else
        if (!TestMessages()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestDatagrams()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestVersionMismatch()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestDisconnect()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestRefused()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        return SR_UTILS_NS::TestExecutionResult::Success;
    #endif
    }

    bool SocketTransportTest::TestMessages() {
        Peer server(1);
        Peer client(1);

        if (!ConnectPeers(server, client)) {
            return false;
        }

        /// Последнее сообщение больше буфера чтения и приходит по частям
        constexpr uint32_t messagesCount = 200;
        constexpr uint32_t largeMessageSize = 1024 * 1024;

        SR_UTILS_NS::Vector<uint8_t> message;
        for (uint32_t i = 0; i < messagesCount; ++i) {
            const uint32_t size = i + 1 == messagesCount ? largeMessageSize : (i * 37) % 5000 + sizeof(uint32_t);
            message.resize(size);
            memcpy(message.data(), &i, sizeof(i));

            for (uint32_t j = sizeof(i); j < size; ++j) {
                message[j] = static_cast<uint8_t>(i + j);
            }

            const auto channel = i % 2 == 0 ? SR_NETWORK_NS::NetworkChannel::Reliable : SR_NETWORK_NS::NetworkChannel::Unreliable;
            if (!client.transport.Send(client.connection, channel, message.data(), size)) {
                SR_ERROR("SocketTransportTest::TestMessages() : failed to send message {}!", i);
                return false;
            }
        }

        if (!PollUntil(server, client, [&server]() { return server.events.size() >= messagesCount; })) {
            SR_ERROR("SocketTransportTest::TestMessages() : received {} of {} messages!", server.events.size(), messagesCount);
            return false;
        }

        for (uint32_t i = 0; i < messagesCount; ++i) {
            auto&& event = server.events[i];

            const uint32_t size = i + 1 == messagesCount ? largeMessageSize : (i * 37) % 5000 + sizeof(uint32_t);
            const auto channel = i % 2 == 0 ? SR_NETWORK_NS::NetworkChannel::Reliable : SR_NETWORK_NS::NetworkChannel::Unreliable;

            if (event.type != SR_NETWORK_NS::TransportEventType::Message || event.connection != server.connection ||
                event.channel != channel || event.data.size() != size
            ) {
                SR_ERROR("SocketTransportTest::TestMessages() : unexpected event {}!", i);
                return false;
            }

            uint32_t number = 0;
            memcpy(&number, event.data.data(), sizeof(number));

            bool isValid = number == i;
            for (uint32_t j = sizeof(i); isValid && j < size; ++j) {
                isValid = event.data[j] == static_cast<uint8_t>(i + j);
            }

            if (!isValid) {
                SR_ERROR("SocketTransportTest::TestMessages() : message {} is corrupted or out of order!", i);
                return false;
            }
        }

        const uint32_t answer = 42;
        if (!server.transport.Send(server.connection, SR_NETWORK_NS::NetworkChannel::Reliable, &answer, sizeof(answer))) {
            SR_ERROR("SocketTransportTest::TestMessages() : failed to send the answer!");
            return false;
        }

        if (!PollUntil(server, client, [this, &client]() { return FindEvent(client, SR_NETWORK_NS::TransportEventType::Message); })) {
            SR_ERROR("SocketTransportTest::TestMessages() : the client did not receive the answer!");
            return false;
        }

        const bool isRoundTripMeasured = PollUntil(server, client, [&server, &client]() {
            return server.transport.GetRoundTripTime(server.connection) > 0.f && client.transport.GetRoundTripTime(client.connection) > 0.f;
        });

        if (!isRoundTripMeasured) {
            SR_ERROR("SocketTransportTest::TestMessages() : round trip time is not measured!");
            return false;
        }

        return true;
    }

    bool SocketTransportTest::TestDatagrams() {
        Peer server(1);
        Peer client(1);

        if (!ConnectPeers(server, client)) {
            return false;
        }

        const bool isBound = PollUntil(server, client, [&server, &client]() {
            return server.transport.IsDatagramActive(server.connection) && client.transport.IsDatagramActive(client.connection);
        });

        if (!isBound) {
            SR_ERROR("SocketTransportTest::TestDatagrams() : UDP is not bound!");
            return false;
        }

        /// Последнее не помещается в датаграмму и идет по TCP, поэтому порядок не проверяется
        constexpr uint32_t messagesCount = 20;
        constexpr uint32_t largeMessageSize = 4096;

        SR_UTILS_NS::Vector<uint8_t> message;
        for (uint32_t i = 0; i < messagesCount; ++i) {
            const uint32_t size = i + 1 == messagesCount ? largeMessageSize : static_cast<uint32_t>(sizeof(uint32_t)) + i;
            message.resize(size);
            memcpy(message.data(), &i, sizeof(i));

            for (uint32_t j = sizeof(i); j < size; ++j) {
                message[j] = static_cast<uint8_t>(i + j);
            }

            const bool isSent = client.transport.Send(client.connection, SR_NETWORK_NS::NetworkChannel::Unreliable, message.data(), size)
                && server.transport.Send(server.connection, SR_NETWORK_NS::NetworkChannel::Unreliable, message.data(), size);

            if (!isSent) {
                SR_ERROR("SocketTransportTest::TestDatagrams() : failed to send message {}!", i);
                return false;
            }
        }

        if (!PollUntil(server, client, [&server, &client]() { return server.events.size() >= messagesCount && client.events.size() >= messagesCount; })) {
            SR_ERROR("SocketTransportTest::TestDatagrams() : received {} and {} of {} messages!", server.events.size(), client.events.size(), messagesCount);
            return false;
        }

        const std::array<Peer*, 2> peers = { &server, &client };
        for (auto&& pPeer : peers) {
            std::array<bool, messagesCount> isReceived { };

            for (auto&& event : pPeer->events) {
                if (event.type != SR_NETWORK_NS::TransportEventType::Message || event.connection != pPeer->connection ||
                    event.channel != SR_NETWORK_NS::NetworkChannel::Unreliable || event.data.size() < sizeof(uint32_t)
                ) {
                    SR_ERROR("SocketTransportTest::TestDatagrams() : unexpected event!");
                    return false;
                }

                uint32_t number = 0;
                memcpy(&number, event.data.data(), sizeof(number));

                const uint32_t size = number + 1 == messagesCount ? largeMessageSize : static_cast<uint32_t>(sizeof(uint32_t)) + number;
                bool isValid = number < messagesCount && !isReceived[number] && event.data.size() == size;
                for (uint32_t j = sizeof(number); isValid && j < size; ++j) {
                    isValid = event.data[j] == static_cast<uint8_t>(number + j);
                }

                if (!isValid) {
                    SR_ERROR("SocketTransportTest::TestDatagrams() : message {} is corrupted or repeated!", number);
                    return false;
                }

                isReceived[number] = true;
            }
        }

        return true;
    }

    bool SocketTransportTest::TestVersionMismatch() {
        Peer server(1);
        Peer client(2);

        if (!server.transport.Listen(0)) {
            return false;
        }

        client.connection = client.transport.Connect("127.0.0.1", server.transport.GetListenPort());

        if (!PollUntil(server, client, [this, &client]() { return FindEvent(client, SR_NETWORK_NS::TransportEventType::Disconnected); })) {
            SR_ERROR("SocketTransportTest::TestVersionMismatch() : the client was not rejected!");
            return false;
        }

        auto&& event = client.events[0];
        if (client.events.size() != 1 || event.reason != SR_NETWORK_NS::DisconnectReason::VersionMismatch || event.connection != client.connection) {
            SR_ERROR("SocketTransportTest::TestVersionMismatch() : expected a version mismatch!");
            return false;
        }

        if (!server.events.empty()) {
            SR_ERROR("SocketTransportTest::TestVersionMismatch() : the server must not report a rejected connection!");
            return false;
        }

        return true;
    }

    bool SocketTransportTest::TestDisconnect() {
        Peer server(1);
        Peer client(1);

        if (!ConnectPeers(server, client)) {
            return false;
        }

        /// Отправленное до Disconnect должно дойти раньше отключения
        const uint32_t number = 7;
        client.transport.Send(client.connection, SR_NETWORK_NS::NetworkChannel::Reliable, &number, sizeof(number));
        client.transport.Disconnect(client.connection);

        if (client.transport.Send(client.connection, SR_NETWORK_NS::NetworkChannel::Reliable, &number, sizeof(number))) {
            SR_ERROR("SocketTransportTest::TestDisconnect() : sending after a local disconnect must fail!");
            return false;
        }

        if (!PollUntil(server, client, [this, &server]() { return FindEvent(server, SR_NETWORK_NS::TransportEventType::Disconnected); })) {
            SR_ERROR("SocketTransportTest::TestDisconnect() : the server did not receive the disconnect!");
            return false;
        }

        if (server.events.size() != 2 || server.events[0].type != SR_NETWORK_NS::TransportEventType::Message ||
            server.events[1].reason != SR_NETWORK_NS::DisconnectReason::Remote || server.events[1].connection != server.connection
        ) {
            SR_ERROR("SocketTransportTest::TestDisconnect() : expected the message and then the disconnect!");
            return false;
        }

        if (!client.events.empty()) {
            SR_ERROR("SocketTransportTest::TestDisconnect() : the client received events after disconnecting!");
            return false;
        }

        return true;
    }

    bool SocketTransportTest::TestRefused() {
        Peer server(1);
        Peer client(1);

        /// Порт, который точно никто не слушает
        if (!server.transport.Listen(0)) {
            return false;
        }

        const uint16_t port = server.transport.GetListenPort();
        server.transport.Shutdown();

        client.connection = client.transport.Connect("127.0.0.1", port);

        if (!PollUntil(server, client, [this, &client]() { return FindEvent(client, SR_NETWORK_NS::TransportEventType::Disconnected); })) {
            SR_ERROR("SocketTransportTest::TestRefused() : the connection was not refused!");
            return false;
        }

        if (client.events.size() != 1 || client.events[0].reason != SR_NETWORK_NS::DisconnectReason::Refused) {
            SR_ERROR("SocketTransportTest::TestRefused() : expected a refused connection!");
            return false;
        }

        return true;
    }

    bool SocketTransportTest::ConnectPeers(Peer& server, Peer& client) {
        if (!server.transport.Listen(0)) {
            SR_ERROR("SocketTransportTest::ConnectPeers() : failed to listen!");
            return false;
        }

        client.connection = client.transport.Connect("127.0.0.1", server.transport.GetListenPort());

        const bool isConnected = PollUntil(server, client, [this, &server, &client]() {
            return FindEvent(server, SR_NETWORK_NS::TransportEventType::Connected) && FindEvent(client, SR_NETWORK_NS::TransportEventType::Connected);
        });

        if (!isConnected || server.events.size() != 1 || client.events.size() != 1 || client.events[0].connection != client.connection) {
            SR_ERROR("SocketTransportTest::ConnectPeers() : failed to connect!");
            return false;
        }

        server.connection = server.events[0].connection;

        server.events.clear();
        client.events.clear();

        return true;
    }

    bool SocketTransportTest::PollUntil(Peer& server, Peer& client, const SR_HTYPES_NS::Function<bool()>& condition) {
        /// С запасом на отказ в подключении: в Windows он приходит примерно через 2 секунды
        constexpr double_t timeout = 10.0;
        const auto start = SR_HTYPES_NS::Time::ClockT::now();

        while (!condition()) {
            if (std::chrono::duration<double_t>(SR_HTYPES_NS::Time::ClockT::now() - start).count() > timeout) {
                return false;
            }

            server.transport.Poll(server.events);
            client.transport.Poll(client.events);

            SR_PLATFORM_NS::Sleep(1);
        }

        return true;
    }

    const SR_NETWORK_NS::TransportEvent* SocketTransportTest::FindEvent(const Peer& peer, SR_NETWORK_NS::TransportEventType type) const {
        for (auto&& event : peer.events) {
            if (event.type == type) {
                return &event;
            }
        }

        return nullptr;
    }
}
