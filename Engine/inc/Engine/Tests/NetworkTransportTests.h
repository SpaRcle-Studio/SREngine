//
// Created by Monika on 02.12.2026.
//

#ifndef SR_ENGINE_CORE_NETWORK_TRANSPORT_TESTS_H
#define SR_ENGINE_CORE_NETWORK_TRANSPORT_TESTS_H

#include <Engine/stdInclude.h>

#include <Utils/Tests/TestManager.h>
#include <Utils/Network/CompositeTransport.h>
#include <Utils/Network/LoopbackTransport.h>
#include <Utils/Network/SocketTransport.h>
#include <Utils/Types/Function.h>

namespace SR_CORE_NS::Tests {
    class LoopbackTransportTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        struct Setup {
            SR_NETWORK_NS::LoopbackNetwork network;
            SR_NETWORK_NS::LoopbackTransport server { &network };
            SR_NETWORK_NS::LoopbackTransport client { &network };
            SR_NETWORK_NS::ConnectionId serverConnection = SR_NETWORK_NS::INVALID_CONNECTION_ID;
            SR_NETWORK_NS::ConnectionId clientConnection = SR_NETWORK_NS::INVALID_CONNECTION_ID;
            double_t time = 0.0;
        };

    private:
        bool TestRefused();
        bool TestReliableOrder();
        bool TestUnreliableLoss();
        bool TestLatency();
        bool TestDisconnect();
        bool TestShutdown();

        bool ConnectSetup(Setup& setup);
        void AdvanceTime(Setup& setup, double_t seconds);
        bool SendNumber(Setup& setup, SR_NETWORK_NS::NetworkChannel channel, uint32_t number);

    };

    class CompositeTransportTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    };

    /// Настоящие сокеты через 127.0.0.1
    class SocketTransportTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        struct Peer {
            explicit Peer(uint64_t applicationVersion);

            SR_NETWORK_NS::SocketTransport transport;
            SR_UTILS_NS::Vector<SR_NETWORK_NS::TransportEvent> events;
            SR_NETWORK_NS::ConnectionId connection = SR_NETWORK_NS::INVALID_CONNECTION_ID;
        };

    private:
        bool TestMessages();
        bool TestDatagrams();
        bool TestVersionMismatch();
        bool TestDisconnect();
        bool TestRefused();

        bool ConnectPeers(Peer& server, Peer& client);
        bool PollUntil(Peer& server, Peer& client, const SR_HTYPES_NS::Function<bool()>& condition);
        SR_NODISCARD const SR_NETWORK_NS::TransportEvent* FindEvent(const Peer& peer, SR_NETWORK_NS::TransportEventType type) const;

    };
}

#endif //SR_ENGINE_CORE_NETWORK_TRANSPORT_TESTS_H
