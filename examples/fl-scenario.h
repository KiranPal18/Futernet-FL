#ifndef FL_SCENARIO_H
#define FL_SCENARIO_H
#include "ns3/core-module.h"
#include "ns3/csma-module.h"
#include "ns3/flow-monitor-module.h"
#include "ns3/futurenet-fl-module.h"
#include "ns3/internet-module.h"
#include "ns3/network-module.h"
#include "ns3/point-to-point-module.h"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>

inline int RunFlScenario(int argc, char** argv, bool stragglers, uint32_t defaultClients)
{
    using namespace ns3;
    FlWorkloadConfig cfg; cfg.numClients = defaultClients;
    if (stragglers)
    {
        cfg.globalModelBytes = 1000000; cfg.clientUpdateBytes = 1000000;
        cfg.trainingDelayMode = "Lognormal"; cfg.roundTimeout = Seconds(10);
        cfg.minimumSuccessFraction = 0.8;
    }
    double training = cfg.localTrainingTime.GetSeconds();
    double timeout = cfg.roundTimeout.GetSeconds();
    double aggregation = cfg.aggregationTime.GetSeconds(), gap = cfg.interRoundGap.GetSeconds();
    double udpIntervalUs = cfg.udpPacketInterval.GetSeconds() * 1e6;
    // CsmaChannel stays busy for its propagation delay after every frame.
    // Use a LAN-scale 1 us default, rather than serializing every frame with
    // a 1 ms channel hold. The routed straggler preset retains 1 ms per hop.
    double delayMs = stragglers ? 1.0 : 0.001;
    double slowScale = 5.0, drainSeconds = 1.0;
    std::string rate = "1Gbps", slowRate = "1Mbps", accessRate = "50Mbps";
    std::string topology = stragglers ? "star" : "lan";
    std::string output = "results/basic", actionsFile;
    uint32_t seed = 1; uint64_t run = 1; uint32_t slowEvery = stragglers ? 5 : 0;
    bool flowMonitor = false, pcap = false, heterogeneousBytes = false;
    CommandLine cmd(__FILE__);
    cmd.AddValue("numClients", "Clients (2..1000)", cfg.numClients);
    cmd.AddValue("numRounds", "Rounds (1..10000)", cfg.numRounds);
    cmd.AddValue("participationRatio", "Fraction; ceil(ratio*N), without replacement", cfg.participationRatio);
    cmd.AddValue("globalModelBytes", "Global model payload, decimal bytes", cfg.globalModelBytes);
    cmd.AddValue("clientUpdateBytes", "Independent update payload, decimal bytes", cfg.clientUpdateBytes);
    cmd.AddValue("trainingTime", "Mean/constant local training seconds", training);
    cmd.AddValue("trainingDelayMode", "Constant, Uniform, Lognormal", cfg.trainingDelayMode);
    cmd.AddValue("trainingSpread", "Uniform relative width or lognormal sigma", cfg.trainingSpread);
    cmd.AddValue("aggregationTime", "Aggregation seconds", aggregation);
    cmd.AddValue("roundTimeout", "Collection deadline seconds", timeout);
    cmd.AddValue("minimumSuccessFraction", "Required fraction of selected clients", cfg.minimumSuccessFraction);
    cmd.AddValue("dropoutProbability", "Dropout after download, before training", cfg.clientDropoutProbability);
    cmd.AddValue("transport", "TCP or UDP", cfg.transportProtocol);
    cmd.AddValue("interRoundGap", "Gap between rounds, seconds", gap);
    cmd.AddValue("chunkBytes", "Application payload bytes per frame", cfg.chunkBytes);
    cmd.AddValue("udpIntervalUs", "UDP frame pacing microseconds", udpIntervalUs);
    cmd.AddValue("topology", "lan (CSMA) or star (routed independent access links)", topology);
    cmd.AddValue("linkRate", "LAN or server-backbone data rate", rate);
    cmd.AddValue("linkDelayMs", "One-hop delay milliseconds", delayMs);
    cmd.AddValue("accessRate", "Normal client access rate in star", accessRate);
    cmd.AddValue("slowRate", "Slow client access rate in star", slowRate);
    cmd.AddValue("slowEvery", "Every kth client is slow; zero disables", slowEvery);
    cmd.AddValue("slowTrainingScale", "Training multiplier for slow clients", slowScale);
    cmd.AddValue("heterogeneousBytes", "Every third client uses double payload sizes", heterogeneousBytes);
    cmd.AddValue("outputDir", "Output directory (overwrites CSVs)", output);
    cmd.AddValue("actionsFile", "Optional precomputed CSV: after_round,participation_ratio,minimum_success_fraction,round_timeout_s", actionsFile);
    cmd.AddValue("seed", "ns-3 RNG seed", seed); cmd.AddValue("run", "ns-3 RNG run/substream", run);
    cmd.AddValue("flowMonitor", "Export optional IP flow XML", flowMonitor);
    cmd.AddValue("pcap", "Export optional packet capture", pcap);
    cmd.AddValue("drainSeconds", "Network cleanup time after final round", drainSeconds);
    cmd.Parse(argc, argv);
    cfg.localTrainingTime = Seconds(training); cfg.roundTimeout = Seconds(timeout);
    cfg.aggregationTime = Seconds(aggregation); cfg.interRoundGap = Seconds(gap);
    cfg.udpPacketInterval = Seconds(udpIntervalUs / 1e6); cfg.Validate();
    NS_ABORT_MSG_IF(topology != "lan" && topology != "star", "Use lan or star");
    NS_ABORT_MSG_IF(!std::isfinite(delayMs) || delayMs < 0 || !std::isfinite(drainSeconds) || drainSeconds < 0,
                    "Invalid link delay or drain time");
    RngSeedManager::SetSeed(seed); RngSeedManager::SetRun(run);
    Config::SetDefault("ns3::TcpSocket::SegmentSize", UintegerValue(1448));
    std::filesystem::create_directories(output);
    NodeContainer serverNode; serverNode.Create(1);
    NodeContainer clients; clients.Create(cfg.numClients);
    InternetStackHelper internet; internet.Install(serverNode); internet.Install(clients);
    std::vector<Ipv4Address> clientAddresses; Ipv4Address serverAddress;
    CsmaHelper csma; PointToPointHelper p2p;
    if (topology == "lan")
    {
        NodeContainer lan(serverNode, clients);
        csma.SetChannelAttribute("DataRate", DataRateValue(DataRate(rate)));
        csma.SetChannelAttribute("Delay", TimeValue(Seconds(delayMs / 1000)));
        auto devices = csma.Install(lan);
        Ipv4AddressHelper address; address.SetBase("10.1.0.0", "255.255.0.0");
        auto interfaces = address.Assign(devices); serverAddress = interfaces.GetAddress(0);
        for (uint32_t i=0; i<cfg.numClients; ++i) { clientAddresses.push_back(interfaces.GetAddress(i+1)); }
        if (pcap) { csma.EnablePcapAll(output + "/lan", true); }
    }
    else
    {
        NodeContainer router; router.Create(1); internet.Install(router);
        p2p.SetDeviceAttribute("DataRate", StringValue(rate));
        p2p.SetChannelAttribute("Delay", TimeValue(Seconds(delayMs / 1000)));
        auto backbone = p2p.Install(NodeContainer(serverNode.Get(0), router.Get(0)));
        Ipv4AddressHelper address; address.SetBase("10.0.0.0", "255.255.255.252");
        auto backInterfaces = address.Assign(backbone); serverAddress = backInterfaces.GetAddress(0);
        address.SetBase("10.2.0.0", "255.255.255.252");
        for (uint32_t i = 0; i < cfg.numClients; ++i)
        {
            bool slow = slowEvery != 0 && (i+1) % slowEvery == 0;
            p2p.SetDeviceAttribute("DataRate", StringValue(slow ? slowRate : accessRate));
            auto devices = p2p.Install(NodeContainer(router.Get(0), clients.Get(i)));
            auto interfaces = address.Assign(devices); clientAddresses.push_back(interfaces.GetAddress(1));
            address.NewNetwork();
        }
        Ipv4GlobalRoutingHelper::PopulateRoutingTables();
        if (pcap) { p2p.EnablePcapAll(output + "/star", true); }
    }
    std::vector<FlClientProfile> profiles(cfg.numClients);
    for (uint32_t i=0; i<cfg.numClients; ++i)
    {
        if (slowEvery && (i+1) % slowEvery == 0) { profiles[i].trainingScale = slowScale; }
        if (heterogeneousBytes && i % 3 == 0)
        {
            profiles[i].modelBytes = cfg.globalModelBytes * 2;
            profiles[i].updateBytes = cfg.clientUpdateBytes * 2;
        }
    }
    FlHelper helper(cfg); auto server = helper.InstallServer(serverNode.Get(0));
    auto apps = helper.InstallClients(clients, clientAddresses, serverAddress, profiles);
    for (auto app : apps) { app->SetStartTime(Seconds(0)); }
    server->SetStartTime(Seconds(0.1)); helper.EnableTracing(output); helper.AssignStreams(10);
    std::map<uint32_t, FlAction> actions;
    if (!actionsFile.empty())
    {
        std::ifstream input(actionsFile); NS_ABORT_MSG_IF(!input, "Cannot open actionsFile");
        std::string line; std::getline(input, line);
        NS_ABORT_MSG_IF(line != "after_round,participation_ratio,minimum_success_fraction,round_timeout_s",
                        "Unexpected action CSV header");
        while (std::getline(input, line))
        {
            if (line.empty()) { continue; }
            std::replace(line.begin(), line.end(), ',', ' '); std::istringstream row(line);
            uint32_t after; double p, q, t; std::string extra;
            NS_ABORT_MSG_IF(!(row >> after >> p >> q >> t) || (row >> extra), "Invalid action row");
            auto next = cfg; next.participationRatio = p; next.minimumSuccessFraction = q;
            next.roundTimeout = Seconds(t); next.Validate();
            NS_ABORT_MSG_IF(after == 0 || after >= cfg.numRounds || actions.count(after), "Invalid/duplicate after_round");
            actions[after] = {p, q, Seconds(t)};
        }
    }
    server->SetRoundFinishedCallback([&](const FlObservation& observation) {
        uint32_t round = observation.round.round;
        auto action = actions.find(round);
        if (action != actions.end()) { server->ApplyAction(action->second); }
        if (round == cfg.numRounds) { Simulator::Stop(Seconds(drainSeconds)); }
    });
    // Persist all effective CLI inputs without inventing experimental results.
    std::ofstream manifest(output + "/config.json");
    manifest << std::setprecision(12) << "{\n  \"schema\": 1, \"ns3_version\": \"" << FUTURENET_NS3_VERSION << "\",\n"
        << "  \"seed\": " << seed << ", \"run\": " << run << ", \"numClients\": " << cfg.numClients
        << ", \"numRounds\": " << cfg.numRounds << ",\n  \"participationRatio\": " << cfg.participationRatio
        << ", \"globalModelBytes\": " << cfg.globalModelBytes << ", \"clientUpdateBytes\": " << cfg.clientUpdateBytes
        << ",\n  \"trainingTime\": " << training << ", \"trainingDelayMode\": \"" << cfg.trainingDelayMode
        << "\", \"trainingSpread\": " << cfg.trainingSpread << ",\n  \"aggregationTime\": " << aggregation
        << ", \"roundTimeout\": " << timeout << ", \"minimumSuccessFraction\": " << cfg.minimumSuccessFraction
        << ",\n  \"dropoutProbability\": " << cfg.clientDropoutProbability << ", \"transport\": \"" << cfg.transportProtocol
        << "\", \"interRoundGap\": " << gap << ",\n  \"chunkBytes\": " << cfg.chunkBytes << ", \"udpIntervalUs\": " << udpIntervalUs
        << ", \"topology\": \"" << topology << "\", \"linkRate\": \"" << rate
        << "\", \"linkDelayMs\": " << delayMs << ",\n  \"accessRate\": \"" << accessRate << "\", \"slowRate\": \"" << slowRate
        << "\", \"slowEvery\": " << slowEvery << ", \"slowTrainingScale\": " << slowScale
        << ", \"heterogeneousBytes\": " << (heterogeneousBytes ? "true" : "false")
        << ",\n  \"flowMonitor\": " << (flowMonitor ? "true" : "false") << ", \"pcap\": " << (pcap ? "true" : "false")
        << ", \"drainSeconds\": " << drainSeconds << "\n}\n"; manifest.close();
    if (!actionsFile.empty())
    {
        std::filesystem::copy_file(actionsFile, output + "/actions.csv", std::filesystem::copy_options::overwrite_existing);
    }
    FlowMonitorHelper flows; Ptr<FlowMonitor> monitor;
    if (flowMonitor) { monitor = flows.InstallAll(); }
    Simulator::Run();
    if (monitor)
    {
        monitor->CheckForLostPackets(); monitor->SerializeToXmlFile(output + "/flow-monitor.xml", true, true);
    }
    bool complete = server->GetObservations().size() == cfg.numRounds;
    uint32_t quorumRounds = 0, timeoutRounds = 0;
    for (const auto& observation : server->GetObservations())
    {
        quorumRounds += observation.round.quorumMet;
        timeoutRounds += observation.round.timeout;
    }
    std::cout << "Finished " << server->GetObservations().size() << " rounds: " << quorumRounds
              << " met quorum, " << timeoutRounds << " timed out; output: " << output << '\n';
    Simulator::Destroy(); return complete ? 0 : 2;
}
#endif
