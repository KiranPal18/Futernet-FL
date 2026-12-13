// SPDX-License-Identifier: GPL-2.0-only
#include "fl-transfer-application.h"
#include "ns3/abort.h"
#include "ns3/inet-socket-address.h"
#include "ns3/simulator.h"
#include "ns3/tcp-socket-factory.h"
#include "ns3/udp-socket-factory.h"
#include <algorithm>

namespace ns3
{
NS_OBJECT_ENSURE_REGISTERED(FlWireHeader);
NS_OBJECT_ENSURE_REGISTERED(FlTransferApplication);
TypeId FlWireHeader::GetTypeId()
{
    static TypeId tid = TypeId("ns3::FlWireHeader").SetParent<Header>()
        .SetGroupName("FutureNetFl").AddConstructor<FlWireHeader>();
    return tid;
}
TypeId FlWireHeader::GetInstanceTypeId() const { return GetTypeId(); }
uint32_t FlWireHeader::GetSerializedSize() const { return 36; }
void FlWireHeader::Serialize(Buffer::Iterator i) const
{
    i.WriteHtonU32(magic); i.WriteHtonU32(round); i.WriteHtonU32(client);
    i.WriteHtonU32(kind); i.WriteHtonU64(total); i.WriteHtonU64(offset); i.WriteHtonU32(length);
}
uint32_t FlWireHeader::Deserialize(Buffer::Iterator i)
{
    magic = i.ReadNtohU32(); round = i.ReadNtohU32(); client = i.ReadNtohU32();
    kind = i.ReadNtohU32(); total = i.ReadNtohU64(); offset = i.ReadNtohU64();
    length = i.ReadNtohU32();
    return GetSerializedSize();
}
void FlWireHeader::Print(std::ostream& os) const
{
    os << "round=" << round << " client=" << client << " kind=" << kind
       << " offset=" << offset << " bytes=" << length << "/" << total;
}
TypeId FlTransferApplication::GetTypeId()
{
    static TypeId tid = TypeId("ns3::FlTransferApplication").SetParent<Application>()
        .SetGroupName("FutureNetFl");
    return tid;
}
void FlTransferApplication::ConfigureTransport(const FlWorkloadConfig& config, uint16_t port)
{
    NS_ABORT_MSG_IF(m_running, "Configure transport before starting the application");
    m_transport = config; m_port = port;
}
void FlTransferApplication::StartApplication()
{
    m_running = true;
    bool tcp = m_transport.transportProtocol == "TCP";
    m_listener = Socket::CreateSocket(GetNode(), tcp ? TcpSocketFactory::GetTypeId()
                                                    : UdpSocketFactory::GetTypeId());
    NS_ABORT_MSG_IF(m_listener->Bind(InetSocketAddress(Ipv4Address::GetAny(), m_port)) != 0,
                    "Cannot bind FL listening port " << m_port);
    if (tcp)
    {
        m_listener->Listen();
        m_listener->SetAcceptCallback(MakeCallback(&FlTransferApplication::Accept, this),
                                     MakeCallback(&FlTransferApplication::Accepted, this));
    }
    else { m_listener->SetRecvCallback(MakeCallback(&FlTransferApplication::Read, this)); }
}
void FlTransferApplication::CancelTransfers()
{
    for (auto& entry : m_tx) { Simulator::Cancel(entry.second.event); }
    auto sockets = m_sockets;
    m_sockets.clear(); m_tx.clear(); m_buffers.clear(); m_rx.clear();
    for (auto socket : sockets)
    {
        socket->SetRecvCallback(MakeNullCallback<void, Ptr<Socket>>());
        socket->SetSendCallback(MakeNullCallback<void, Ptr<Socket>, uint32_t>());
        socket->SetConnectCallback(MakeNullCallback<void, Ptr<Socket>>(),
                                   MakeNullCallback<void, Ptr<Socket>>());
        socket->SetCloseCallbacks(MakeNullCallback<void, Ptr<Socket>>(),
                                  MakeNullCallback<void, Ptr<Socket>>());
        socket->Close();
    }
}
void FlTransferApplication::ResetTransfers(uint32_t round)
{
    CancelTransfers(); m_activeRound = round;
}
void FlTransferApplication::StopApplication()
{
    m_running = false; CancelTransfers();
    if (m_listener)
    {
        m_listener->SetRecvCallback(MakeNullCallback<void, Ptr<Socket>>());
        m_listener->Close(); m_listener = nullptr;
    }
}
void FlTransferApplication::DoDispose()
{
    StopApplication(); Application::DoDispose();
}
bool FlTransferApplication::Accept(Ptr<Socket>, const Address&) { return m_running; }
void FlTransferApplication::Accepted(Ptr<Socket> socket, const Address&)
{
    m_sockets.insert(socket); m_buffers[socket] = Create<Packet>();
    socket->SetRecvCallback(MakeCallback(&FlTransferApplication::Read, this));
    socket->SetCloseCallbacks(MakeCallback(&FlTransferApplication::Closed, this),
                              MakeCallback(&FlTransferApplication::Closed, this));
}
void FlTransferApplication::Closed(Ptr<Socket> socket)
{
    auto tx = m_tx.find(socket);
    if (tx != m_tx.end()) { Simulator::Cancel(tx->second.event); m_tx.erase(tx); }
    m_sockets.erase(socket); m_buffers.erase(socket);
    socket->SetRecvCallback(MakeNullCallback<void, Ptr<Socket>>());
    socket->SetSendCallback(MakeNullCallback<void, Ptr<Socket>, uint32_t>());
    socket->SetConnectCallback(MakeNullCallback<void, Ptr<Socket>>(), MakeNullCallback<void, Ptr<Socket>>());
    socket->SetCloseCallbacks(MakeNullCallback<void, Ptr<Socket>>(), MakeNullCallback<void, Ptr<Socket>>());
    socket->Close();
}
void FlTransferApplication::Failed(Ptr<Socket> socket) { Closed(socket); }
void FlTransferApplication::Connected(Ptr<Socket> socket) { Pump(socket); }
void FlTransferApplication::SendReady(Ptr<Socket> socket, uint32_t) { Pump(socket); }
void FlTransferApplication::SendTransfer(Ipv4Address address, uint16_t port, uint32_t round,
                                        uint32_t client, uint32_t kind, uint64_t bytes)
{
    if (!m_running || round != m_activeRound) { return; }
    bool tcp = m_transport.transportProtocol == "TCP";
    auto socket = Socket::CreateSocket(GetNode(), tcp ? TcpSocketFactory::GetTypeId()
                                                     : UdpSocketFactory::GetTypeId());
    NS_ABORT_MSG_IF(socket->Bind() != 0, "Cannot bind transfer socket");
    Tx tx; tx.header.round = round; tx.header.client = client;
    tx.header.kind = kind; tx.header.total = bytes;
    m_tx.emplace(socket, tx); m_sockets.insert(socket);
    socket->SetCloseCallbacks(MakeCallback(&FlTransferApplication::Closed, this),
                              MakeCallback(&FlTransferApplication::Closed, this));
    if (tcp)
    {
        socket->SetConnectCallback(MakeCallback(&FlTransferApplication::Connected, this),
                                   MakeCallback(&FlTransferApplication::Failed, this));
        socket->SetSendCallback(MakeCallback(&FlTransferApplication::SendReady, this));
    }
    if (socket->Connect(InetSocketAddress(address, port)) != 0) { Failed(socket); return; }
    if (!tcp) { Pump(socket); }
}
void FlTransferApplication::Pump(Ptr<Socket> socket)
{
    auto found = m_tx.find(socket);
    if (!m_running || found == m_tx.end()) { return; }
    Tx& tx = found->second;
    bool tcp = m_transport.transportProtocol == "TCP";
    for (uint32_t budget = 0; budget < 256; ++budget)
    {
        if (!tx.frame)
        {
            if (tx.header.offset == tx.header.total)
            {
                Simulator::Cancel(tx.event);
                socket->SetSendCallback(MakeNullCallback<void, Ptr<Socket>, uint32_t>());
                socket->SetConnectCallback(MakeNullCallback<void, Ptr<Socket>>(),
                                           MakeNullCallback<void, Ptr<Socket>>());
                m_tx.erase(found);
                if (!tcp) { m_sockets.erase(socket); }
                socket->Close(); return;
            }
            tx.header.length = std::min<uint64_t>(m_transport.chunkBytes,
                                                  tx.header.total - tx.header.offset);
            tx.frame = Create<Packet>(tx.header.length);
            tx.frame->AddHeader(tx.header); tx.sent = 0;
        }
        uint32_t remaining = tx.frame->GetSize() - tx.sent;
        if (tcp)
        {
            uint32_t amount = std::min(remaining, socket->GetTxAvailable());
            if (amount == 0) { return; }
            int sent = socket->Send(tx.frame->CreateFragment(tx.sent, amount));
            if (sent <= 0) { return; }
            tx.sent += sent;
        }
        else
        {
            int sent = socket->Send(tx.frame);
            if (sent == static_cast<int>(tx.frame->GetSize())) { tx.sent = sent; }
        }
        if (tx.sent == tx.frame->GetSize())
        {
            tx.header.offset += tx.header.length; tx.frame = nullptr;
        }
        if (!tcp)
        {
            tx.event = Simulator::Schedule(m_transport.udpPacketInterval,
                                           &FlTransferApplication::Pump, this, socket);
            return;
        }
    }
    tx.event = Simulator::Schedule(NanoSeconds(1), &FlTransferApplication::Pump, this, socket);
}
void FlTransferApplication::Read(Ptr<Socket> socket)
{
    while (auto packet = socket->Recv())
    {
        if (packet->GetSize() == 0) { break; }
        if (m_transport.transportProtocol == "UDP")
        {
            FlWireHeader header;
            if (packet->GetSize() < header.GetSerializedSize()) { continue; }
            packet->RemoveHeader(header);
            if (packet->GetSize() == header.length) { Process(header); }
            continue;
        }
        auto entry = m_buffers.find(socket);
        if (entry == m_buffers.end()) { return; }
        auto buffer = entry->second;
        buffer->AddAtEnd(packet);
        while (buffer->GetSize() >= 36)
        {
            FlWireHeader header; buffer->PeekHeader(header);
            if (header.magic != 0x464c3031 || header.length > m_transport.chunkBytes)
            {
                Failed(socket); return;
            }
            if (buffer->GetSize() < 36 + header.length) { break; }
            buffer->RemoveAtStart(36 + header.length);
            Process(header);
            // A completion callback can end the round and clear all receive buffers.
            if (!m_running || m_buffers.find(socket) == m_buffers.end()) { return; }
        }
    }
}
void FlTransferApplication::Process(const FlWireHeader& header)
{
    if (header.magic != 0x464c3031 || header.round != m_activeRound ||
        header.total < 1000 || header.total > 1000000000ULL ||
        header.offset >= header.total || header.offset % m_transport.chunkBytes != 0 ||
        header.length != std::min<uint64_t>(m_transport.chunkBytes, header.total - header.offset) ||
        !IsExpected(header)) { return; }
    auto& rx = m_rx[{header.round, header.client, header.kind}];
    if (rx.seen.empty())
    {
        rx.total = header.total;
        rx.seen.resize((header.total + m_transport.chunkBytes - 1) / m_transport.chunkBytes);
    }
    if (rx.total != header.total || rx.complete) { return; }
    size_t index = header.offset / m_transport.chunkBytes;
    if (rx.seen[index]) { return; }
    rx.seen[index] = true; rx.received += header.length;
    bool complete = rx.received == rx.total;
    rx.complete = complete;
    OnPayload(header);
    if (complete) { OnTransferComplete(header); }
}
} // namespace ns3
