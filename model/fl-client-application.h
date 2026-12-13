// SPDX-License-Identifier: GPL-2.0-only
#ifndef FL_CLIENT_APPLICATION_H
#define FL_CLIENT_APPLICATION_H
#include "fl-round-metrics.h"
#include "fl-training-delay-model.h"
#include "fl-transfer-application.h"
#include <functional>
namespace ns3
{
class FlClientApplication : public FlTransferApplication
{
  public:
    using EventSink = std::function<void(uint32_t, uint32_t, const std::string&)>;
    using TrainingHook = std::function<void(uint32_t, std::function<void(bool)>)>;
    static TypeId GetTypeId();
    FlClientApplication();
    void Configure(uint32_t id, const FlWorkloadConfig& config, Ipv4Address server,
                   uint16_t serverPort, uint16_t clientPort = 9001);
    void SetTrainingDelayModel(Ptr<TrainingDelayModel> model);
    void SetEventSink(EventSink sink);
    /** Optional async edge/compute integration. Completion must run in simulator thread. */
    void SetTrainingHook(TrainingHook hook, std::function<void()> cancel = {});
    int64_t AssignStreams(int64_t stream);
    void PrepareRound(uint32_t round, bool selected);
    void ReceiveGlobalModel(uint32_t round);
    void StartLocalTraining();
    void SendUpdate();
    void MarkSuccess();
    void FinishRound(bool timeout);
    FlClientState GetState() const;
    FlClientMetrics GetMetrics() const;
    uint64_t GetModelBytes() const;
    uint64_t GetUpdateBytes() const;
  protected:
    void StopApplication() override;
    void DoDispose() override;
    bool IsExpected(const FlWireHeader& header) const override;
    void OnPayload(const FlWireHeader& header) override;
    void OnTransferComplete(const FlWireHeader& header) override;
  private:
    void Notify(const std::string& event);
    void CompleteTraining(uint32_t round, bool success);
    uint32_t m_id{0};
    uint32_t m_round{0};
    FlWorkloadConfig m_config;
    Ipv4Address m_server;
    uint16_t m_serverPort{9000};
    Ptr<TrainingDelayModel> m_training;
    Ptr<UniformRandomVariable> m_dropout;
    FlClientState m_state{FlClientState::IDLE};
    FlClientMetrics m_metrics;
    EventId m_trainingEvent;
    EventSink m_sink;
    TrainingHook m_hook;
    std::function<void()> m_cancelHook;
};
} // namespace ns3
#endif
