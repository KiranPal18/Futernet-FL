// SPDX-License-Identifier: GPL-2.0-only
#ifndef FL_TRANSFER_APPLICATION_H
#define FL_TRANSFER_APPLICATION_H
#include "fl-workload-config.h"
#include "ns3/application.h"
#include "ns3/event-id.h"
#include "ns3/header.h"
#include "ns3/ipv4-address.h"
#include "ns3/packet.h"
#include "ns3/socket.h"
#include <map>
#include <set>
#include <tuple>
#include <vector>

namespace ns3
{
/** Fixed, endian-safe framing for both TCP byte streams and UDP datagrams. */
class FlWireHeader : public Header
{
  public:
    enum Kind : uint32_t { MODEL = 1, UPDATE = 2 };
    static TypeId GetTypeId();
    TypeId GetInstanceTypeId() const override;
    uint32_t GetSerializedSize() const override;
    void Serialize(Buffer::Iterator start) const override;
    uint32_t Deserialize(Buffer::Iterator start) override;
    void Print(std::ostream& os) const override;
    uint32_t magic{0x464c3031};
    uint32_t round{0};
    uint32_t client{0};
    uint32_t kind{MODEL};
    uint64_t total{0};
    uint64_t offset{0};
    uint32_t length{0};
};

/** Bounded, lazy generation: at most one outgoing frame per socket in memory.
 * TCP handles partial writes and fragmented/coalesced reads. UDP deduplicates
 * chunks; missing datagrams cause incomplete transfers and round timeouts.
 */
class FlTransferApplication : public Application
{
  public:
    static TypeId GetTypeId();
    void ConfigureTransport(const FlWorkloadConfig& config, uint16_t port);
    void ResetTransfers(uint32_t round);
  protected:
    void StartApplication() override;
    void StopApplication() override;
    void DoDispose() override;
    void SendTransfer(Ipv4Address address, uint16_t port, uint32_t round,
                      uint32_t client, uint32_t kind, uint64_t bytes);
    virtual bool IsExpected(const FlWireHeader& header) const = 0;
    virtual void OnPayload(const FlWireHeader& header) = 0;
    virtual void OnTransferComplete(const FlWireHeader& header) = 0;
    bool m_running{false};
  private:
    struct Tx
    {
        FlWireHeader header;
        Ptr<Packet> frame;
        uint32_t sent{0};
        EventId event;
    };
    struct Rx
    {
        uint64_t total{0};
        uint64_t received{0};
        std::vector<bool> seen;
        bool complete{false};
    };
    void Pump(Ptr<Socket> socket);
    void Connected(Ptr<Socket> socket);
    void Failed(Ptr<Socket> socket);
    void SendReady(Ptr<Socket> socket, uint32_t available);
    bool Accept(Ptr<Socket> socket, const Address& from);
    void Accepted(Ptr<Socket> socket, const Address& from);
    void Read(Ptr<Socket> socket);
    void Closed(Ptr<Socket> socket);
    void Process(const FlWireHeader& header);
    void CancelTransfers();
    FlWorkloadConfig m_transport;
    uint16_t m_port{9000};
    uint32_t m_activeRound{0};
    Ptr<Socket> m_listener;
    std::set<Ptr<Socket>> m_sockets;
    std::map<Ptr<Socket>, Tx> m_tx;
    std::map<Ptr<Socket>, Ptr<Packet>> m_buffers;
    std::map<std::tuple<uint32_t, uint32_t, uint32_t>, Rx> m_rx;
};
} // namespace ns3
#endif
