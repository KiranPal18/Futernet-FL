// SPDX-License-Identifier: GPL-2.0-only
#include "fl-client-application.h"
#include "ns3/abort.h"
#include "ns3/simulator.h"
namespace ns3
{
NS_OBJECT_ENSURE_REGISTERED(FlClientApplication);
TypeId FlClientApplication::GetTypeId()
{
    static TypeId tid = TypeId("ns3::FlClientApplication").SetParent<FlTransferApplication>()
        .SetGroupName("FutureNetFl").AddConstructor<FlClientApplication>();
    return tid;
}
FlClientApplication::FlClientApplication()
    : m_training(CreateObject<TrainingDelayModel>()),
      m_dropout(CreateObject<UniformRandomVariable>()) {}
void FlClientApplication::Configure(uint32_t id, const FlWorkloadConfig& config,
    Ipv4Address server, uint16_t serverPort, uint16_t clientPort)
{
    config.Validate(); m_id = id; m_config = config; m_server = server;
    m_serverPort = serverPort;
    m_training->Configure(config.trainingDelayMode, config.localTrainingTime, config.trainingSpread);
    ConfigureTransport(config, clientPort);
}
void FlClientApplication::SetTrainingDelayModel(Ptr<TrainingDelayModel> model)
{
    NS_ABORT_MSG_IF(!model, "Training model cannot be null"); m_training = model;
}
void FlClientApplication::SetEventSink(EventSink sink) { m_sink = std::move(sink); }
void FlClientApplication::SetTrainingHook(TrainingHook hook, std::function<void()> cancel)
{
    m_hook = std::move(hook); m_cancelHook = std::move(cancel);
}
int64_t FlClientApplication::AssignStreams(int64_t stream)
{
    m_dropout->SetStream(stream); return 1 + m_training->AssignStreams(stream + 1);
}
void FlClientApplication::Notify(const std::string& event)
{
    if (m_sink) { m_sink(m_round, m_id, event); }
}
void FlClientApplication::PrepareRound(uint32_t round, bool selected)
{
    Simulator::Cancel(m_trainingEvent); ResetTransfers(round);
    m_round = round; m_metrics = FlClientMetrics();
    m_metrics.round = round; m_metrics.clientId = m_id;
    m_metrics.selected = selected; m_metrics.start = Simulator::Now();
    m_metrics.status = selected ? "downloading" : "not_selected";
    m_state = selected ? FlClientState::DOWNLOADING : FlClientState::IDLE;
    if (selected) { Notify("selected"); }
}
bool FlClientApplication::IsExpected(const FlWireHeader& header) const
{
    return m_state == FlClientState::DOWNLOADING && header.round == m_round &&
        header.client == m_id && header.kind == FlWireHeader::MODEL &&
        header.total == m_config.globalModelBytes;
}
void FlClientApplication::OnPayload(const FlWireHeader& header)
{
    m_metrics.downlinkBytes += header.length;
}
void FlClientApplication::OnTransferComplete(const FlWireHeader& header)
{
    ReceiveGlobalModel(header.round);
}
void FlClientApplication::ReceiveGlobalModel(uint32_t round)
{
    // Only the transport completion path may trigger training.
    if (round != m_round || m_state != FlClientState::DOWNLOADING ||
        m_metrics.downlinkBytes != m_config.globalModelBytes) { return; }
    m_metrics.downloadEnd = Simulator::Now(); Notify("global_model_received");
    // One draw per fully downloaded model; no draws are made for unselected clients.
    if (m_dropout->GetValue() < m_config.clientDropoutProbability)
    {
        m_state = FlClientState::DROPPED; m_metrics.status = "dropout";
        m_metrics.end = Simulator::Now(); Notify("dropout"); return;
    }
    StartLocalTraining();
}
void FlClientApplication::StartLocalTraining()
{
    if (m_state != FlClientState::DOWNLOADING || m_metrics.downloadEnd < Seconds(0)) { return; }
    m_state = FlClientState::TRAINING; m_metrics.status = "training";
    m_metrics.trainingStart = Simulator::Now(); Notify("local_training_start");
    if (m_hook)
    {
        const auto round = m_round;
        m_hook(round, [this, round](bool success) { CompleteTraining(round, success); });
    }
    else
    {
        m_trainingEvent = Simulator::Schedule(m_training->Sample(),
            &FlClientApplication::CompleteTraining, this, m_round, true);
    }
}
void FlClientApplication::CompleteTraining(uint32_t round, bool success)
{
    if (!m_running || m_round != round || m_state != FlClientState::TRAINING) { return; }
    m_metrics.trainingEnd = Simulator::Now(); Notify("local_training_complete");
    if (!success)
    {
        m_state = FlClientState::DROPPED; m_metrics.status = "hook_failed";
        m_metrics.end = Simulator::Now(); Notify("hook_failed"); return;
    }
    SendUpdate();
}
void FlClientApplication::SendUpdate()
{
    if (m_state != FlClientState::TRAINING || m_metrics.trainingEnd < Seconds(0)) { return; }
    m_state = FlClientState::UPLOADING; m_metrics.status = "uploading";
    m_metrics.uploadStart = Simulator::Now(); Notify("upload_start");
    SendTransfer(m_server, m_serverPort, m_round, m_id, FlWireHeader::UPDATE,
                 m_config.clientUpdateBytes);
}
void FlClientApplication::MarkSuccess()
{
    if (m_state != FlClientState::UPLOADING) { return; }
    m_state = FlClientState::SUCCESS; m_metrics.status = "success";
    m_metrics.uploadEnd = Simulator::Now(); m_metrics.end = Simulator::Now();
    Notify("client_update_received");
}
void FlClientApplication::FinishRound(bool timeout)
{
    bool cancelHook = m_state == FlClientState::TRAINING && static_cast<bool>(m_cancelHook);
    Simulator::Cancel(m_trainingEvent);
    if (m_metrics.selected && m_state != FlClientState::SUCCESS && m_state != FlClientState::DROPPED)
    {
        m_state = timeout ? FlClientState::TIMEOUT : FlClientState::CANCELLED;
        m_metrics.status = timeout ? "timeout" : "cancelled";
        m_metrics.end = Simulator::Now(); Notify(m_metrics.status);
    }
    ResetTransfers(0);
    if (cancelHook) { m_cancelHook(); }
}
FlClientState FlClientApplication::GetState() const { return m_state; }
FlClientMetrics FlClientApplication::GetMetrics() const { return m_metrics; }
uint64_t FlClientApplication::GetModelBytes() const { return m_config.globalModelBytes; }
uint64_t FlClientApplication::GetUpdateBytes() const { return m_config.clientUpdateBytes; }
void FlClientApplication::StopApplication()
{
    Simulator::Cancel(m_trainingEvent); FlTransferApplication::StopApplication();
}
void FlClientApplication::DoDispose()
{
    m_sink = {}; m_hook = {}; m_cancelHook = {};
    m_training = nullptr; m_dropout = nullptr;
    FlTransferApplication::DoDispose();
}
} // namespace ns3
