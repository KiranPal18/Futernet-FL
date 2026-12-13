#include "ns3/core-module.h"
#include "ns3/csma-module.h"
#include "ns3/futurenet-fl-module.h"
#include "ns3/internet-module.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <cmath>

using namespace ns3;

/** Communication hierarchy: cloud -> edge model -> leaf models -> leaf updates
 * -> edge aggregation delay -> one fixed-size edge update -> cloud aggregation.
 * Root quorum counts edges; leaf quorum is evaluated independently in each group.
 */
int main(int argc, char** argv)
{
    uint32_t numClients = 50, edges = 5, rounds = 20, seed = 1;
    uint64_t run = 1, modelBytes = 10000000, updateBytes = 10000000;
    double training = 2, participation = 1, dropout = 0, quorum = 1;
    double edgeTimeout = 30, rootTimeout = 60, aggregation = 0.1;
    double lanDelayUs = 1.0;
    std::string transport = "TCP", output = "results/hierarchical";
    std::string backboneRate = "1Gbps", accessRate = "1Gbps", delayMode = "Constant";
    CommandLine cmd(__FILE__);
    cmd.AddValue("numClients", "Total leaf clients; at least two per edge", numClients);
    cmd.AddValue("numEdges", "Intermediate aggregators (2..500)", edges);
    cmd.AddValue("numRounds", "Cloud rounds", rounds);
    cmd.AddValue("globalModelBytes", "Cloud/edge global model payload", modelBytes);
    cmd.AddValue("clientUpdateBytes", "Leaf/aggregate update payload", updateBytes);
    cmd.AddValue("trainingTime", "Leaf training seconds", training);
    cmd.AddValue("trainingDelayMode", "Constant, Uniform, Lognormal", delayMode);
    cmd.AddValue("participationRatio", "Selected fraction within each edge group", participation);
    cmd.AddValue("dropoutProbability", "Leaf dropout probability", dropout);
    cmd.AddValue("minimumSuccessFraction", "Leaf quorum fraction; cloud requires all edges", quorum);
    cmd.AddValue("edgeTimeout", "Per-edge collection timeout seconds", edgeTimeout);
    cmd.AddValue("roundTimeout", "Cloud collection timeout seconds", rootTimeout);
    cmd.AddValue("aggregationTime", "Delay at each aggregation level, seconds", aggregation);
    cmd.AddValue("transport", "TCP or UDP", transport);
    cmd.AddValue("backboneRate", "Shared cloud-edge CSMA rate", backboneRate);
    cmd.AddValue("accessRate", "Each independent edge LAN rate", accessRate);
    cmd.AddValue("lanDelayUs", "Propagation delay for cloud and edge LANs, microseconds", lanDelayUs);
    cmd.AddValue("seed", "RNG seed", seed); cmd.AddValue("run", "RNG run", run);
    cmd.AddValue("outputDir", "Output directory", output); cmd.Parse(argc, argv);
    NS_ABORT_MSG_IF(edges < 2 || edges > 500 || numClients < 2*edges || numClients > 1000,
                    "Use 2..500 edges and 2..1000 leaves, at least two leaves per edge");
    NS_ABORT_MSG_IF(!std::isfinite(lanDelayUs) || lanDelayUs < 0, "Invalid LAN propagation delay");
    FlWorkloadConfig rootConfig; rootConfig.numClients = edges; rootConfig.numRounds = rounds;
    rootConfig.globalModelBytes = modelBytes; rootConfig.clientUpdateBytes = updateBytes;
    rootConfig.roundTimeout = Seconds(rootTimeout); rootConfig.aggregationTime = Seconds(aggregation);
    rootConfig.transportProtocol = transport; rootConfig.Validate();
    RngSeedManager::SetSeed(seed); RngSeedManager::SetRun(run);
    std::filesystem::create_directories(output);
    NodeContainer cloud; cloud.Create(1); NodeContainer edgeNodes; edgeNodes.Create(edges);
    InternetStackHelper internet; internet.Install(cloud); internet.Install(edgeNodes);
    CsmaHelper csma; csma.SetChannelAttribute("DataRate", StringValue(backboneRate));
    csma.SetChannelAttribute("Delay", TimeValue(Seconds(lanDelayUs / 1e6)));
    auto backbone = csma.Install(NodeContainer(cloud, edgeNodes));
    Ipv4AddressHelper address; address.SetBase("10.1.0.0", "255.255.0.0");
    auto backInterfaces = address.Assign(backbone);
    std::vector<Ipv4Address> edgeAddresses;
    for (uint32_t i=0; i<edges; ++i) { edgeAddresses.push_back(backInterfaces.GetAddress(i+1)); }
    FlHelper rootHelper(rootConfig); auto root = rootHelper.InstallServer(cloud.Get(0),9000);
    auto upstream = rootHelper.InstallClients(edgeNodes,edgeAddresses,backInterfaces.GetAddress(0),{},9000,9001);
    rootHelper.EnableTracing(output + "/cloud"); int64_t stream = 10;
    stream += rootHelper.AssignStreams(stream);
    auto writeLevelConfig = [](const FlWorkloadConfig& c, const std::string& directory, bool manual) {
        std::ofstream file(directory + "/config.json");
        file << "{\"numClients\":" << c.numClients << ",\"numRounds\":" << c.numRounds
            << ",\"participationRatio\":" << c.participationRatio
            << ",\"minimumSuccessFraction\":" << c.minimumSuccessFraction
            << ",\"roundTimeout\":" << c.roundTimeout.GetSeconds()
            << ",\"aggregationTime\":" << c.aggregationTime.GetSeconds()
            << ",\"globalModelBytes\":" << c.globalModelBytes
            << ",\"clientUpdateBytes\":" << c.clientUpdateBytes
            << ",\"externallyTriggered\":" << (manual ? "true" : "false") << "}\n";
    };
    writeLevelConfig(rootConfig,output + "/cloud",false);
    auto roundMap = std::make_shared<std::ofstream>(output + "/edge-round-map.csv");
    *roundMap << "edge_id,cloud_round,edge_round\n";
    std::vector<Ptr<FlServerApplication>> edgeServers;
    for (uint32_t i=0; i<edges; ++i)
    {
        FlWorkloadConfig local = rootConfig;
        local.numClients = numClients / edges + (i < numClients % edges ? 1 : 0);
        local.localTrainingTime = Seconds(training); local.trainingDelayMode = delayMode;
        local.participationRatio = participation; local.clientDropoutProbability = dropout;
        local.minimumSuccessFraction = quorum; local.roundTimeout = Seconds(edgeTimeout); local.Validate();
        NodeContainer leaves; leaves.Create(local.numClients); internet.Install(leaves);
        csma.SetChannelAttribute("DataRate", StringValue(accessRate));
        auto devices = csma.Install(NodeContainer(NodeContainer(edgeNodes.Get(i)), leaves));
        // Separate /16 per edge, enough addresses for the supported total population.
        std::string network = "10." + std::to_string(i+2) + ".0.0";
        // More than 253 groups use 172.16/12 /24 subnets instead.
        if (edges > 253)
        {
            network = "172." + std::to_string(16 + i / 256) + "." + std::to_string(i % 256) + ".0";
            address.SetBase(network.c_str(), "255.255.255.0");
        }
        else { address.SetBase(network.c_str(), "255.255.0.0"); }
        auto interfaces = address.Assign(devices);
        std::vector<Ipv4Address> leafAddresses;
        for (uint32_t j=0; j<local.numClients; ++j) { leafAddresses.push_back(interfaces.GetAddress(j+1)); }
        FlHelper edgeHelper(local); auto edge = edgeHelper.InstallServer(edgeNodes.Get(i),9100);
        edge->SetAutomaticRounds(false); edge->SetStartTime(Seconds(0.01));
        auto apps = edgeHelper.InstallClients(leaves,leafAddresses,interfaces.GetAddress(0),{},9100,9101);
        for (auto app : apps) { app->SetStartTime(Seconds(0)); }
        auto edgeDirectory = output + "/edge-" + std::to_string(i);
        edgeHelper.EnableTracing(edgeDirectory); writeLevelConfig(local,edgeDirectory,true);
        stream += edgeHelper.AssignStreams(stream);
        upstream[i]->SetStartTime(Seconds(0));
        upstream[i]->SetTrainingHook([edge, i, roundMap](uint32_t cloudRound, std::function<void(bool)> done) {
            *roundMap << i << ',' << cloudRound << ',' << edge->GetCurrentRound()+1 << '\n'; roundMap->flush();
            edge->SetRoundFinishedCallback([done](const FlObservation& observation) { done(observation.round.quorumMet); });
            edge->StartRound();
        }, [edge]() { edge->AbortRound(); });
        edgeServers.push_back(edge);
    }
    root->SetStartTime(Seconds(0.1));
    root->SetRoundFinishedCallback([rounds](const FlObservation& observation) {
        if (observation.round.round == rounds) { Simulator::Stop(Seconds(1)); }
    });
    std::ofstream manifest(output + "/config.json");
    manifest << "{\"scenario\":\"hierarchical\",\"ns3_version\":\"" << FUTURENET_NS3_VERSION << "\",\"numClients\":" << numClients
        << ",\"numEdges\":" << edges << ",\"numRounds\":" << rounds << ",\"seed\":" << seed << ",\"run\":" << run
        << ",\"globalModelBytes\":" << modelBytes << ",\"clientUpdateBytes\":" << updateBytes
        << ",\"trainingTime\":" << training << ",\"trainingDelayMode\":\"" << delayMode
        << "\",\"participationRatio\":" << participation << ",\"dropoutProbability\":" << dropout
        << ",\"minimumSuccessFraction\":" << quorum << ",\"edgeTimeout\":" << edgeTimeout
        << ",\"roundTimeout\":" << rootTimeout << ",\"aggregationTime\":" << aggregation
        << ",\"transport\":\"" << transport << "\",\"backboneRate\":\"" << backboneRate
        << "\",\"accessRate\":\"" << accessRate << "\",\"lanDelayUs\":" << lanDelayUs << "}\n"; manifest.close();
    Simulator::Run(); bool complete = root->GetObservations().size() == rounds;
    uint32_t quorumRounds = 0, timeoutRounds = 0;
    for (const auto& observation : root->GetObservations())
    {
        quorumRounds += observation.round.quorumMet;
        timeoutRounds += observation.round.timeout;
    }
    std::cout << "Cloud rounds: " << root->GetObservations().size() << "; " << quorumRounds
              << " met quorum, " << timeoutRounds << " timed out; output: " << output << '\n';
    Simulator::Destroy(); return complete ? 0 : 2;
}
