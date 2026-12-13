// SPDX-License-Identifier: GPL-2.0-only
#include "fl-helper.h"
#include "ns3/abort.h"
#include <cmath>
#include <limits>
#include <sstream>
namespace ns3
{
FlHelper::FlHelper(FlWorkloadConfig config) : m_config(config) { config.Validate(); }
void FlHelper::SetWorkloadAttribute(const std::string& name, const std::string& value)
{
    NS_ABORT_MSG_IF(m_server, "Set workload attributes before installation");
    auto integer = [&value]() -> uint64_t {
        NS_ABORT_MSG_IF(value.empty() || value.front() == '-', "Expected unsigned integer");
        size_t count = 0; uint64_t n = std::stoull(value, &count);
        NS_ABORT_MSG_IF(count != value.size(), "Trailing characters in integer value"); return n;
    };
    auto real = [&value]() -> double {
        size_t count = 0; double n = std::stod(value, &count);
        NS_ABORT_MSG_IF(count != value.size() || !std::isfinite(n), "Invalid numeric value"); return n;
    };
    auto uint32 = [&integer]() -> uint32_t {
        auto n = integer(); NS_ABORT_MSG_IF(n > std::numeric_limits<uint32_t>::max(), "Integer overflow");
        return n;
    };
    if (name == "NumClients") { m_config.numClients = uint32(); }
    else if (name == "NumRounds") { m_config.numRounds = uint32(); }
    else if (name == "ParticipationRatio") { m_config.participationRatio = real(); }
    else if (name == "GlobalModelBytes") { m_config.globalModelBytes = integer(); }
    else if (name == "ClientUpdateBytes") { m_config.clientUpdateBytes = integer(); }
    else if (name == "LocalTrainingTime") { m_config.localTrainingTime = Time(value); }
    else if (name == "TrainingDelayMode") { m_config.trainingDelayMode = value; }
    else if (name == "TrainingSpread") { m_config.trainingSpread = real(); }
    else if (name == "AggregationTime") { m_config.aggregationTime = Time(value); }
    else if (name == "RoundTimeout") { m_config.roundTimeout = Time(value); }
    else if (name == "ClientDropoutProbability") { m_config.clientDropoutProbability = real(); }
    else if (name == "MinimumSuccessFraction") { m_config.minimumSuccessFraction = real(); }
    else if (name == "TransportProtocol") { m_config.transportProtocol = value; }
    else if (name == "InterRoundGap") { m_config.interRoundGap = Time(value); }
    else if (name == "ChunkBytes") { m_config.chunkBytes = uint32(); }
    else if (name == "UdpPacketInterval") { m_config.udpPacketInterval = Time(value); }
    else if (name == "DownlinkMode") { NS_ABORT_MSG_IF(value != "Unicast", "Only Unicast is supported"); }
    else { NS_ABORT_MSG("Unknown FL workload attribute: " << name); }
    m_config.Validate();
}
void FlHelper::SetParticipationPolicy(Ptr<ClientParticipationPolicy> policy)
{
    m_policy = policy; if (m_server) { m_server->SetParticipationPolicy(policy); }
}
Ptr<FlServerApplication> FlHelper::InstallServer(Ptr<Node> node, uint16_t port)
{
    NS_ABORT_MSG_IF(m_server, "Use one FlHelper per FL server");
    m_server = CreateObject<FlServerApplication>(); m_server->Configure(m_config, port);
    if (m_policy) { m_server->SetParticipationPolicy(m_policy); }
    node->AddApplication(m_server); return m_server;
}
std::vector<Ptr<FlClientApplication>> FlHelper::InstallClients(const NodeContainer& nodes,
    const std::vector<Ipv4Address>& addresses, Ipv4Address serverAddress,
    const std::vector<FlClientProfile>& profiles, uint16_t serverPort, uint16_t clientPort)
{
    NS_ABORT_MSG_IF(!m_server || nodes.GetN() != m_config.numClients || addresses.size() != nodes.GetN(),
                    "Install server first and provide NumClients nodes and addresses");
    NS_ABORT_MSG_IF(!profiles.empty() && profiles.size() != nodes.GetN(), "Profile count mismatch");
    std::vector<Ptr<FlClientApplication>> result;
    for (uint32_t i = 0; i < nodes.GetN(); ++i)
    {
        auto config = m_config;
        if (!profiles.empty())
        {
            const auto& p = profiles[i];
            NS_ABORT_MSG_IF(!std::isfinite(p.trainingScale) || p.trainingScale < 0, "Invalid training scale");
            config.localTrainingTime = Seconds(config.localTrainingTime.GetSeconds() * p.trainingScale);
            if (p.modelBytes) { config.globalModelBytes = p.modelBytes; }
            if (p.updateBytes) { config.clientUpdateBytes = p.updateBytes; }
        }
        auto app = CreateObject<FlClientApplication>();
        app->Configure(i, config, serverAddress, serverPort, clientPort);
        nodes.Get(i)->AddApplication(app); m_server->RegisterClient(app, addresses[i], clientPort);
        result.push_back(app);
    }
    return result;
}
void FlHelper::EnableTracing(const std::string& directory)
{
    NS_ABORT_MSG_IF(!m_server, "Install server before enabling traces"); m_server->EnableTracing(directory);
}
int64_t FlHelper::AssignStreams(int64_t stream)
{
    NS_ABORT_MSG_IF(!m_server, "Install applications before assigning streams");
    return m_server->AssignStreams(stream);
}
FlWorkloadConfig FlHelper::GetConfig() const { return m_config; }
} // namespace ns3
