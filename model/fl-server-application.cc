// SPDX-License-Identifier: GPL-2.0-only
#include "fl-server-application.h"
#include "ns3/abort.h"
#include "ns3/simulator.h"
#include <algorithm>
#include <filesystem>
#include <iomanip>
#include <set>
namespace ns3
{
NS_OBJECT_ENSURE_REGISTERED(FlServerApplication);
TypeId FlServerApplication::GetTypeId()
{
    static TypeId tid = TypeId("ns3::FlServerApplication").SetParent<FlTransferApplication>()
        .SetGroupName("FutureNetFl").AddConstructor<FlServerApplication>()
        .AddTraceSource("RoundStart", "Round id and selected client count",
            MakeTraceSourceAccessor(&FlServerApplication::m_roundStart), "ns3::TracedCallback::Uint32Uint32")
        .AddTraceSource("GlobalModelReceived", "Model completely received at a client",
            MakeTraceSourceAccessor(&FlServerApplication::m_modelReceived), "ns3::TracedCallback::Uint32Uint32")
        .AddTraceSource("LocalTrainingStart", "Training begins after complete download",
            MakeTraceSourceAccessor(&FlServerApplication::m_trainingStart), "ns3::TracedCallback::Uint32Uint32")
        .AddTraceSource("LocalTrainingComplete", "Training or downstream aggregation ends",
            MakeTraceSourceAccessor(&FlServerApplication::m_trainingComplete), "ns3::TracedCallback::Uint32Uint32")
        .AddTraceSource("ClientUpdateReceived", "Complete update payload received",
            MakeTraceSourceAccessor(&FlServerApplication::m_updateReceived), "ns3::FlServerApplication::UpdateCallback")
        .AddTraceSource("ClientDropped", "Explicit dropout, timeout or cancellation with reason",
            MakeTraceSourceAccessor(&FlServerApplication::m_clientDropped), "ns3::FlServerApplication::DropCallback")
        .AddTraceSource("RoundComplete", "Round, successful client count and duration including aggregation",
            MakeTraceSourceAccessor(&FlServerApplication::m_roundComplete), "ns3::FlServerApplication::RoundCallback");
    return tid;
}
void FlServerApplication::Configure(const FlWorkloadConfig& config, uint16_t port)
{
    config.Validate(); m_config = config; ConfigureTransport(config, port);
    auto policy = CreateObject<RandomFractionPolicy>();
    policy->SetFraction(config.participationRatio); m_policy = policy;
}
void FlServerApplication::RegisterClient(Ptr<FlClientApplication> client, Ipv4Address address,
                                        uint16_t port)
{
    NS_ABORT_MSG_IF(m_running, "Register clients before starting the server");
    uint32_t id = m_clients.size();
    client->SetEventSink([this](uint32_t r, uint32_t c, const std::string& e) { ClientEvent(r,c,e); });
    NS_ABORT_MSG_IF(id >= m_config.numClients, "More clients registered than configured");
    m_clients.push_back({client, address, port});
}
void FlServerApplication::SetParticipationPolicy(Ptr<ClientParticipationPolicy> policy)
{
    NS_ABORT_MSG_IF(!policy || m_busy, "Set a valid policy between rounds"); m_policy = policy;
}
int64_t FlServerApplication::AssignStreams(int64_t stream)
{
    int64_t used = m_policy->AssignStreams(stream);
    for (auto& client : m_clients) { used += client.app->AssignStreams(stream + used); }
    return used;
}
void FlServerApplication::EnableTracing(const std::string& directory)
{
    NS_ABORT_MSG_IF(m_running, "Enable tracing before starting applications");
    std::filesystem::create_directories(directory);
    m_roundCsv.open(directory + "/rounds.csv", std::ios::trunc);
    m_clientCsv.open(directory + "/clients.csv", std::ios::trunc);
    m_eventCsv.open(directory + "/events.csv", std::ios::trunc);
    m_observationJson.open(directory + "/observations.jsonl", std::ios::trunc);
    NS_ABORT_MSG_IF(!m_roundCsv || !m_clientCsv || !m_eventCsv || !m_observationJson,
                    "Cannot open output files in " << directory);
    m_roundCsv << "round,start_s,end_s,duration_s,selected,successful,dropped,downlink_bytes,uplink_bytes,timeout,required,quorum_met,aborted\n";
    m_clientCsv << "round,client_id,selected,download_ms,training_ms,upload_ms,total_ms,status,downlink_bytes,uplink_bytes\n";
    m_eventCsv << "time_s,round,client_id,event\n";
    m_roundCsv << std::setprecision(12); m_clientCsv << std::setprecision(12);
    m_eventCsv << std::setprecision(12); m_observationJson << std::setprecision(12);
}
void FlServerApplication::SetAutomaticRounds(bool automatic) { m_automatic = automatic; }
void FlServerApplication::SetRoundFinishedCallback(std::function<void(const FlObservation&)> callback)
{
    m_finished = std::move(callback);
}
void FlServerApplication::StartApplication()
{
    NS_ABORT_MSG_IF(m_clients.size() != m_config.numClients, "Register exactly NumClients clients");
    FlTransferApplication::StartApplication();
    if (m_automatic) { m_nextEvent = Simulator::ScheduleNow(&FlServerApplication::StartRound, this); }
}
void FlServerApplication::StartRound()
{
    NS_ABORT_MSG_IF(!m_running || m_busy || m_round >= m_config.numRounds, "Invalid StartRound transition");
    m_busy = true; m_collecting = true; ++m_round; ResetTransfers(m_round);
    m_current = FlRoundMetrics(); m_current.round = m_round; m_current.start = Simulator::Now();
    std::vector<FlClientState> states;
    for (const auto& client : m_clients) { states.push_back(client.app->GetState()); }
    auto ids = m_policy->SelectClients(m_round, states);
    NS_ABORT_MSG_IF(ids.empty(), "Participation policy must select at least one client");
    std::set<uint32_t> unique(ids.begin(), ids.end());
    NS_ABORT_MSG_IF(unique.size() != ids.size(), "Policy returned duplicate client ids");
    m_selected.assign(m_clients.size(), false); m_uplink.assign(m_clients.size(), 0);
    for (auto id : ids)
    {
        NS_ABORT_MSG_IF(id >= m_clients.size(), "Policy returned out-of-range id"); m_selected[id] = true;
    }
    m_current.selected = ids.size(); m_current.required = m_config.RequiredCount(ids.size());
    m_roundStart(m_round, ids.size());
    if (m_eventCsv) { m_eventCsv << Simulator::Now().GetSeconds() << ',' << m_round << ",-1,round_start\n"; }
    for (uint32_t id = 0; id < m_clients.size(); ++id)
    {
        m_clients[id].app->PrepareRound(m_round, m_selected[id]);
    }
    // Timeout is inserted before sends, so a receive exactly at the deadline is late.
    m_timeoutEvent = Simulator::Schedule(m_config.roundTimeout,
                                         &FlServerApplication::EndRound, this, true);
    for (auto id : ids)
    {
        const auto& client = m_clients[id];
        SendTransfer(client.address, client.port, m_round, id, FlWireHeader::MODEL,
                     client.app->GetModelBytes());
    }
}
bool FlServerApplication::IsExpected(const FlWireHeader& header) const
{
    return m_collecting && header.round == m_round && header.kind == FlWireHeader::UPDATE &&
        header.client < m_clients.size() && m_selected[header.client] &&
        m_clients[header.client].app->GetState() == FlClientState::UPLOADING &&
        header.total == m_clients[header.client].app->GetUpdateBytes();
}
void FlServerApplication::OnPayload(const FlWireHeader& header)
{
    m_uplink[header.client] += header.length;
}
void FlServerApplication::OnTransferComplete(const FlWireHeader& header)
{
    m_clients[header.client].app->MarkSuccess(); ++m_current.successful;
    if (m_current.successful >= m_current.required) { EndRound(false); }
}
void FlServerApplication::ClientEvent(uint32_t round, uint32_t client, const std::string& event)
{
    if (round != m_round) { return; }
    if (m_eventCsv) { m_eventCsv << Simulator::Now().GetSeconds() << ',' << round << ',' << client << ',' << event << '\n'; }
    if (event == "global_model_received") { m_modelReceived(round, client); }
    else if (event == "local_training_start") { m_trainingStart(round, client); }
    else if (event == "local_training_complete") { m_trainingComplete(round, client); }
    else if (event == "client_update_received")
    {
        m_updateReceived(round, client, m_clients[client].app->GetUpdateBytes());
    }
    else if (event == "dropout" || event == "hook_failed" || event == "timeout" || event == "cancelled")
    {
        m_clientDropped(round, client, event);
    }
}
void FlServerApplication::EndRound(bool timeout)
{
    if (!m_collecting) { return; }
    m_collecting = false; Simulator::Cancel(m_timeoutEvent);
    m_current.timeout = timeout;
    m_current.quorumMet = m_current.successful >= m_current.required;
    ResetTransfers(0);
    for (auto& client : m_clients) { client.app->FinishRound(timeout); }
    m_finishEvent = Simulator::Schedule(m_current.quorumMet ? m_config.aggregationTime : Seconds(0),
                                        &FlServerApplication::FinishAggregation, this);
}
void FlServerApplication::AbortRound()
{
    if (!m_busy) { return; }
    EndRound(true);
    m_current.aborted = true;
    Simulator::Cancel(m_finishEvent);
    FinishAggregation();
}
void FlServerApplication::FinishAggregation()
{
    if (!m_busy) { return; }
    m_current.end = Simulator::Now();
    FlObservation observation; observation.round = m_current;
    for (uint32_t id = 0; id < m_clients.size(); ++id)
    {
        auto metrics = m_clients[id].app->GetMetrics(); metrics.uplinkBytes = m_uplink[id];
        observation.round.downlinkBytes += metrics.downlinkBytes;
        observation.round.uplinkBytes += metrics.uplinkBytes;
        if (metrics.status == "dropout" || metrics.status == "hook_failed") { ++observation.round.dropped; }
        observation.clients.push_back(metrics);
    }
    m_current = observation.round; m_observations.push_back(observation);
    WriteObservation(observation); m_busy = false;
    m_roundComplete(m_round, m_current.successful, m_current.Duration());
    if (m_finished) { m_finished(observation); }
    if (m_automatic && m_running && m_round < m_config.numRounds)
    {
        m_nextEvent = Simulator::Schedule(m_config.interRoundGap, &FlServerApplication::StartRound, this);
    }
}
void FlServerApplication::ApplyAction(const FlAction& action)
{
    NS_ABORT_MSG_IF(m_busy, "Apply actions only after a completed round");
    auto next = m_config; next.participationRatio = action.participationRatio;
    next.minimumSuccessFraction = action.minimumSuccessFraction; next.roundTimeout = action.roundTimeout;
    next.Validate(); m_config = next;
    auto policy = DynamicCast<RandomFractionPolicy>(m_policy);
    NS_ABORT_MSG_IF(!policy, "ApplyAction requires RandomFractionPolicy");
    policy->SetFraction(action.participationRatio);
}
void FlServerApplication::WriteObservation(const FlObservation& o)
{
    const auto& r = o.round;
    if (m_eventCsv) { m_eventCsv << r.end.GetSeconds() << ',' << r.round << ",-1,round_complete\n"; }
    if (m_roundCsv)
    {
        m_roundCsv << r.round << ',' << r.start.GetSeconds() << ',' << r.end.GetSeconds() << ','
            << r.Duration().GetSeconds() << ',' << r.selected << ',' << r.successful << ',' << r.dropped
            << ',' << r.downlinkBytes << ',' << r.uplinkBytes << ',' << r.timeout << ',' << r.required
            << ',' << r.quorumMet << ',' << r.aborted << '\n'; m_roundCsv.flush();
    }
    auto duration = [](Time a, Time b) -> double {
        return a < Seconds(0) || b < Seconds(0) ? -1.0 : (b-a).GetSeconds() * 1000;
    };
    for (const auto& c : o.clients)
    {
        if (m_clientCsv)
        {
            m_clientCsv << c.round << ',' << c.clientId << ',' << c.selected << ','
                << duration(c.start, c.downloadEnd) << ',' << duration(c.trainingStart,c.trainingEnd)
                << ',' << duration(c.uploadStart,c.uploadEnd) << ',' << duration(c.start,c.end)
                << ',' << c.status << ',' << c.downlinkBytes << ',' << c.uplinkBytes << '\n';
        }
    }
    if (m_observationJson)
    {
        m_observationJson << "{\"round\":" << r.round << ",\"duration_s\":" << r.Duration().GetSeconds()
            << ",\"selected\":" << r.selected << ",\"successful\":" << r.successful
            << ",\"required\":" << r.required << ",\"quorum_met\":" << (r.quorumMet ? "true" : "false")
            << ",\"timeout\":" << (r.timeout ? "true" : "false")
            << ",\"downlink_bytes\":" << r.downlinkBytes << ",\"uplink_bytes\":" << r.uplinkBytes
            << ",\"clients\":[";
        for (size_t i = 0; i < o.clients.size(); ++i)
        {
            const auto& c = o.clients[i];
            if (i) { m_observationJson << ','; }
            m_observationJson << "{\"client_id\":" << c.clientId << ",\"selected\":"
                << (c.selected ? "true" : "false") << ",\"status\":\"" << c.status << "\"}";
        }
        m_observationJson << "]}\n"; m_observationJson.flush();
    }
    m_clientCsv.flush(); m_eventCsv.flush();
}
uint32_t FlServerApplication::GetCurrentRound() const { return m_round; }
FlRoundMetrics FlServerApplication::GetRoundMetrics(uint32_t round) const
{
    NS_ABORT_MSG_IF(round == 0 || round > m_observations.size(), "Round is not complete");
    return m_observations[round-1].round;
}
const std::vector<FlObservation>& FlServerApplication::GetObservations() const { return m_observations; }
void FlServerApplication::StopApplication()
{
    Simulator::Cancel(m_timeoutEvent); Simulator::Cancel(m_nextEvent); Simulator::Cancel(m_finishEvent);
    for (auto& client : m_clients) { client.app->SetEventSink({}); }
    m_collecting = false; m_busy = false; FlTransferApplication::StopApplication();
}
void FlServerApplication::DoDispose()
{
    StopApplication(); m_finished = {}; m_clients.clear(); m_policy = nullptr;
    m_roundCsv.close(); m_clientCsv.close(); m_eventCsv.close(); m_observationJson.close();
    FlTransferApplication::DoDispose();
}
} // namespace ns3
