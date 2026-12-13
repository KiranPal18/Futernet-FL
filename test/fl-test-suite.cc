// SPDX-License-Identifier: GPL-2.0-only
#include "ns3/core-module.h"
#include "ns3/fl-helper.h"
#include "ns3/internet-module.h"
#include "ns3/network-module.h"
#include "ns3/test.h"
#include "ns3/ipv4-end-point.h"
#include "ns3/tcp-socket-base.h"
#include "ns3/tcp-tx-buffer.h"
#include <set>

using namespace ns3;
namespace
{
FlWorkloadConfig SmallConfig()
{
    FlWorkloadConfig c; c.numClients = 2; c.numRounds = 3;
    c.globalModelBytes = 4000; c.clientUpdateBytes = 6000;
    c.localTrainingTime = MilliSeconds(50); c.roundTimeout = Seconds(2);
    c.aggregationTime = MilliSeconds(10); c.interRoundGap = MilliSeconds(10);
    return c;
}
std::vector<FlObservation> Simulate(FlWorkloadConfig config,
    const std::vector<FlClientProfile>& profiles = {}, const std::string& rate = "10Mbps",
    bool dropFirstClient = false)
{
    RngSeedManager::ResetNextStreamIndex();
    RngSeedManager::SetSeed(17); RngSeedManager::SetRun(4);
    NodeContainer nodes; nodes.Create(config.numClients + 1);
    InternetStackHelper internet; internet.Install(nodes);
    SimpleNetDeviceHelper net;
    net.SetDeviceAttribute("DataRate", StringValue(rate));
    net.SetChannelAttribute("Delay", TimeValue(MicroSeconds(100)));
    auto devices = net.Install(nodes);
    Ipv4AddressHelper address; address.SetBase("10.0.0.0", "255.255.0.0");
    auto interfaces = address.Assign(devices);
    // These tests measure application bytes/timing on a loss-free test LAN.
    // Cold ARP's default pending queue holds only three packets; a fast UDP
    // burst can overflow it before resolution. Preload neighbors locally in
    // this fixture, without changing ARP or loss behavior in the examples.
    for (uint32_t i = 0; i < nodes.GetN(); ++i)
    {
        auto [ipv4, index] = interfaces.Get(i);
        auto cache = DynamicCast<Ipv4L3Protocol>(ipv4)->GetInterface(index)->GetArpCache();
        for (uint32_t peer = 0; peer < nodes.GetN(); ++peer)
        {
            if (peer == i) { continue; }
            auto entry = cache->Add(interfaces.GetAddress(peer));
            entry->SetMacAddress(devices.Get(peer)->GetAddress());
            entry->MarkPermanent();
        }
    }
    if (dropFirstClient)
    {
        auto error = CreateObject<RateErrorModel>();
        error->SetUnit(RateErrorModel::ERROR_UNIT_PACKET);
        error->SetRate(1.0);
        DynamicCast<SimpleNetDevice>(devices.Get(1))->SetReceiveErrorModel(error);
    }
    NodeContainer clients; std::vector<Ipv4Address> clientAddresses;
    for (uint32_t i=0; i<config.numClients; ++i)
    {
        clients.Add(nodes.Get(i+1)); clientAddresses.push_back(interfaces.GetAddress(i+1));
    }
    FlHelper helper(config); auto server = helper.InstallServer(nodes.Get(0));
    auto apps = helper.InstallClients(clients,clientAddresses,interfaces.GetAddress(0),profiles);
    for (auto app : apps) { app->SetStartTime(Seconds(0)); }
    server->SetStartTime(MilliSeconds(1)); helper.AssignStreams(100);
    Simulator::Stop(Seconds(1) + config.numRounds *
        (config.roundTimeout + config.aggregationTime + config.interRoundGap));
    Simulator::Run(); auto result = server->GetObservations(); Simulator::Destroy(); return result;
}

class FlRequirementsTest : public TestCase
{
  public:
    FlRequirementsTest() : TestCase("T01-T06: rounds, participation, RNG, training, quorum, bytes over TCP and UDP") {}
  private:
    void DoRun() override
    {
        auto config = SmallConfig();
        auto tcp = Simulate(config);
        NS_TEST_ASSERT_MSG_EQ(tcp.size(), config.numRounds, "T01 wrong number of rounds");
        for (const auto& o : tcp)
        {
            NS_TEST_ASSERT_MSG_EQ(o.round.successful, 2, "T05 all-client quorum");
            NS_TEST_ASSERT_MSG_EQ(o.round.quorumMet, true, "Quorum must be met");
            NS_TEST_ASSERT_MSG_EQ(o.round.downlinkBytes, 8000, "T06 model bytes");
            NS_TEST_ASSERT_MSG_EQ(o.round.uplinkBytes, 12000, "T06 update bytes");
            for (const auto& c : o.clients)
            {
                NS_TEST_ASSERT_MSG_EQ((c.uploadStart >= c.trainingEnd), true, "T04 early update");
                NS_TEST_ASSERT_MSG_EQ((c.trainingStart >= c.downloadEnd), true, "Training before model");
                NS_TEST_ASSERT_MSG_EQ_TOL((c.trainingEnd-c.trainingStart).GetSeconds(), 0.05, 1e-8,
                                          "Configured training delay must be separate from network time");
            }
        }
        config.transportProtocol = "UDP";
        auto udp = Simulate(config);
        NS_TEST_ASSERT_MSG_EQ(udp.size(), config.numRounds, "UDP round count");
        for (const auto& o : udp)
        {
            NS_TEST_ASSERT_MSG_EQ(o.round.successful, 2, "UDP transfer did not finish");
            NS_TEST_ASSERT_MSG_EQ(o.round.downlinkBytes, 8000, "UDP byte accounting");
            NS_TEST_ASSERT_MSG_EQ(o.round.uplinkBytes, 12000, "UDP update accounting");
        }
        config = SmallConfig(); config.numClients = 10; config.participationRatio = 0.26;
        auto fractional = Simulate(config);
        for (const auto& o : fractional)
        {
            NS_TEST_ASSERT_MSG_EQ(o.round.selected, 3, "T02 ceil(0.26*10) selects 3");
            NS_TEST_ASSERT_MSG_EQ(o.round.successful, 3, "Selected clients complete");
        }
        config.clientDropoutProbability = 0.5;
        auto first = Simulate(config); auto second = Simulate(config);
        NS_TEST_ASSERT_MSG_EQ(first.size(), second.size(), "T03 repeat round count");
        for (size_t r=0; r<first.size(); ++r)
        {
            for (size_t c=0; c<first[r].clients.size(); ++c)
            {
                NS_TEST_ASSERT_MSG_EQ(first[r].clients[c].selected, second[r].clients[c].selected,
                                      "T03 selected subset reproducibility");
                NS_TEST_ASSERT_MSG_EQ(first[r].clients[c].status, second[r].clients[c].status,
                                      "T03 dropout reproducibility");
            }
        }
        config = SmallConfig(); config.numRounds = 1; config.minimumSuccessFraction = 0.5;
        std::vector<FlClientProfile> profiles(2); profiles[1].trainingScale = 100;
        auto quorum = Simulate(config,profiles);
        NS_TEST_ASSERT_MSG_EQ(quorum[0].round.successful, 1, "T05 first successful client meets quorum");
        NS_TEST_ASSERT_MSG_EQ(quorum[0].round.timeout, false, "Quorum ends before timeout");
        NS_TEST_ASSERT_MSG_EQ(quorum[0].clients[1].status, "cancelled", "Straggler cancelled on quorum");
        config.minimumSuccessFraction = 1; config.localTrainingTime = Seconds(5);
        config.roundTimeout = MilliSeconds(100);
        auto timed = Simulate(config);
        NS_TEST_ASSERT_MSG_EQ(timed[0].round.timeout, true, "T05 deadline ends round");
        NS_TEST_ASSERT_MSG_EQ(timed[0].round.quorumMet, false, "Timeout does not fabricate success");
        NS_TEST_ASSERT_MSG_EQ_TOL(timed[0].round.Duration().GetSeconds(),0.1,1e-8, "Deadline duration");
    }
};
class FlUdpLossTest : public TestCase
{
  public:
    FlUdpLossTest() : TestCase("UDP packet loss prevents incomplete models from training or succeeding") {}
  private:
    void DoRun() override
    {
        auto config = SmallConfig(); config.numRounds = 1; config.transportProtocol = "UDP";
        auto observations = Simulate(config, {}, "10Mbps", true);
        NS_TEST_ASSERT_MSG_EQ(observations.size(), 1, "Loss still generates the configured round");
        const auto& o = observations.at(0);
        NS_TEST_ASSERT_MSG_EQ(o.round.timeout, true, "Missing model must cause an unmet-quorum timeout");
        NS_TEST_ASSERT_MSG_EQ(o.round.quorumMet, false, "Packet loss must not be hidden by the fixture");
        NS_TEST_ASSERT_MSG_EQ(o.round.successful, 1, "Only the loss-free client completes");
        NS_TEST_ASSERT_MSG_EQ(o.round.downlinkBytes, 4000, "Only one complete model is received");
        NS_TEST_ASSERT_MSG_EQ(o.round.uplinkBytes, 6000, "Only one update is received");
        NS_TEST_ASSERT_MSG_EQ(o.clients.at(0).status, "timeout", "Client with lost model times out");
        NS_TEST_ASSERT_MSG_EQ((o.clients.at(0).trainingStart < Seconds(0)), true,
                              "Incomplete model must not start training");
        NS_TEST_ASSERT_MSG_EQ(o.clients.at(1).status, "success", "Other client completes normally");
    }
};
class FlValidationTest : public TestCase
{
  public:
    FlValidationTest() : TestCase("V1-V3: controlled payload, training and participation sensitivity") {}
  private:
    void DoRun() override
    {
        auto c = SmallConfig(); c.numRounds = 1; c.participationRatio = 0.5;
        c.transportProtocol = "UDP"; c.clientUpdateBytes = 4000;
        auto a = Simulate(c,{},"1Mbps"); c.clientUpdateBytes = 12000;
        auto b = Simulate(c,{},"1Mbps");
        auto upload = [](const FlObservation& o) {
            for (const auto& client : o.clients)
            {
                if (client.status == "success") { return (client.uploadEnd-client.uploadStart).GetSeconds(); }
            }
            return -1.0;
        };
        NS_TEST_ASSERT_MSG_EQ((upload(a[0]) >= 0), true, "Baseline upload must complete");
        NS_TEST_ASSERT_MSG_EQ((upload(b[0]) > upload(a[0])), true, "V1 larger payload increases upload time");
        c.localTrainingTime = MilliSeconds(500); auto slow = Simulate(c,{},"1Mbps");
        NS_TEST_ASSERT_MSG_EQ((slow[0].round.Duration() > b[0].round.Duration()), true,
                              "V2 longer training increases required-client round time");
        c.participationRatio = 1; auto full = Simulate(c,{},"1Mbps");
        NS_TEST_ASSERT_MSG_EQ((full[0].round.downlinkBytes > slow[0].round.downlinkBytes), true,
                              "V3 participation controls model transfers");
    }
};
class FlHeaderPolicyTest : public TestCase
{
  public:
    FlHeaderPolicyTest() : TestCase("Wire framing, no-replacement selection, and delay distributions") {}
  private:
    void DoRun() override
    {
        FlWireHeader h; h.round = 10000; h.client = 999; h.kind = FlWireHeader::UPDATE;
        h.total = 1000000000; h.offset = 999999600; h.length = 400;
        auto packet = Create<Packet>(400); packet->AddHeader(h); FlWireHeader decoded;
        packet->RemoveHeader(decoded);
        NS_TEST_ASSERT_MSG_EQ(decoded.total,h.total,"64-bit payload field");
        NS_TEST_ASSERT_MSG_EQ(decoded.offset,h.offset,"64-bit offset");
        NS_TEST_ASSERT_MSG_EQ(decoded.round,h.round,"Round field");
        NS_TEST_ASSERT_MSG_EQ(packet->GetSize(),400,"Header must not count as model data");
        auto policy = CreateObject<RandomFractionPolicy>(); policy->SetFraction(0.01); policy->AssignStreams(7);
        std::vector<FlClientState> states(2,FlClientState::IDLE);
        NS_TEST_ASSERT_MSG_EQ(policy->SelectClients(1,states).size(),1,"Small ratio still selects one");
        policy->SetFraction(1); states.resize(1000);
        auto selected = policy->SelectClients(1,states);
        std::set<uint32_t> unique(selected.begin(),selected.end());
        NS_TEST_ASSERT_MSG_EQ(unique.size(),1000,"Sample without replacement");
        auto delay = CreateObject<TrainingDelayModel>(); delay->AssignStreams(100);
        for (const auto& mode : {"Constant", "Uniform", "Lognormal"})
        {
            delay->Configure(mode,Seconds(2),0.5);
            for (uint32_t i=0; i<100; ++i)
            {
                auto sample = delay->Sample();
                NS_TEST_ASSERT_MSG_EQ((sample >= Seconds(0) && sample <= Seconds(10000)),true,"Delay bounds");
                if (std::string(mode) == "Uniform")
                {
                    NS_TEST_ASSERT_MSG_EQ((sample >= Seconds(1) && sample <= Seconds(3)),true,"Uniform bounds");
                }
            }
        }
        Simulator::Destroy();
    }
};
// Expose only the timer callback and state needed to exercise the saved crash.
// No topology or real socket endpoint is required for these rejected probes.
class TcpPersistGuardProbe : public TcpSocketBase
{
  public:
    bool Expire(TcpStates_t state, uint32_t window, uint32_t queuedBytes,
                bool withEndpoint = true)
    {
        m_state = state; m_rWnd = window;
        m_tcb->m_nextTxSequence = m_txBuffer->HeadSequence();
        if (queuedBytes) { m_txBuffer->Add(Create<Packet>(queuedBytes)); }
        Ipv4EndPoint endpoint(Ipv4Address::GetAny(), 9000);
        m_endPoint = withEndpoint ? &endpoint : nullptr;
        PersistTimeout();
        bool pending = m_persistEvent.IsPending();
        m_endPoint = nullptr; CancelAllTimers(); m_state = CLOSED;
        return pending;
    }
};
class FlTcpPersistRegressionTest : public TestCase
{
  public:
    FlTcpPersistRegressionTest()
        : TestCase("TCP persist timer ignores closed sockets and safely waits for queued data") {}
  private:
    void DoRun() override
    {
        for (auto state : {TcpSocket::CLOSED, TcpSocket::LISTEN, TcpSocket::SYN_SENT,
             TcpSocket::SYN_RCVD, TcpSocket::FIN_WAIT_1, TcpSocket::FIN_WAIT_2,
             TcpSocket::CLOSING, TcpSocket::LAST_ACK, TcpSocket::TIME_WAIT})
        {
            for (uint32_t bytes : {0u, 128u})
            {
                auto probe = CreateObject<TcpPersistGuardProbe>();
                NS_TEST_ASSERT_MSG_EQ(probe->Expire(state, 0, bytes), false,
                                      "Closing or unestablished sockets must not keep probing");
            }
        }
        for (auto state : {TcpSocket::ESTABLISHED, TcpSocket::CLOSE_WAIT})
        {
            auto empty = CreateObject<TcpPersistGuardProbe>();
            NS_TEST_ASSERT_MSG_EQ(empty->Expire(state, 0, 0), true,
                                  "An open zero-window connection can enqueue bytes later");
            auto reopened = CreateObject<TcpPersistGuardProbe>();
            NS_TEST_ASSERT_MSG_EQ(reopened->Expire(state, 1024, 128), false,
                                  "A reopened window must not send a persist probe");
            auto detached = CreateObject<TcpPersistGuardProbe>();
            NS_TEST_ASSERT_MSG_EQ(detached->Expire(state, 0, 128, false), false,
                                  "A detached endpoint must not send a persist probe");
        }
        Simulator::Destroy();
    }
};
class FlTestSuite : public TestSuite
{
  public:
    FlTestSuite() : TestSuite("futurenet-fl",Type::UNIT)
    {
        AddTestCase(new FlRequirementsTest,Duration::QUICK);
        AddTestCase(new FlUdpLossTest,Duration::QUICK);
        AddTestCase(new FlValidationTest,Duration::QUICK);
        AddTestCase(new FlHeaderPolicyTest,Duration::QUICK);
        AddTestCase(new FlTcpPersistRegressionTest,Duration::QUICK);
    }
} g_flTestSuite;
} // namespace
