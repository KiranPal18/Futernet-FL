// SPDX-License-Identifier: GPL-2.0-only
#ifndef FL_SERVER_APPLICATION_H
#define FL_SERVER_APPLICATION_H
#include "fl-client-application.h"
#include "fl-participation-policy.h"
#include "ns3/traced-callback.h"
#include <fstream>
#include <functional>
namespace ns3
{
class FlServerApplication : public FlTransferApplication
{
  public:
    static TypeId GetTypeId();
    void Configure(const FlWorkloadConfig& config, uint16_t port = 9000);
    void RegisterClient(Ptr<FlClientApplication> client, Ipv4Address address,
                        uint16_t port = 9001);
    void SetParticipationPolicy(Ptr<ClientParticipationPolicy> policy);
    int64_t AssignStreams(int64_t stream);
    void EnableTracing(const std::string& directory);
    void SetAutomaticRounds(bool automatic);
    void SetRoundFinishedCallback(std::function<void(const FlObservation&)> callback);
    void StartRound();
    void EndRound(bool timeout);
    void AbortRound();
    void ApplyAction(const FlAction& action);
    uint32_t GetCurrentRound() const;
    FlRoundMetrics GetRoundMetrics(uint32_t round) const;
    const std::vector<FlObservation>& GetObservations() const;
  protected:
    void StartApplication() override;
    void StopApplication() override;
    void DoDispose() override;
    bool IsExpected(const FlWireHeader& header) const override;
    void OnPayload(const FlWireHeader& header) override;
    void OnTransferComplete(const FlWireHeader& header) override;
  private:
    struct Client { Ptr<FlClientApplication> app; Ipv4Address address; uint16_t port; };
    void ClientEvent(uint32_t round, uint32_t client, const std::string& event);
    void FinishAggregation();
    void WriteObservation(const FlObservation& observation);
    FlWorkloadConfig m_config;
    std::vector<Client> m_clients;
    Ptr<ClientParticipationPolicy> m_policy;
    std::vector<bool> m_selected;
    std::vector<uint64_t> m_uplink;
    bool m_automatic{true};
    bool m_busy{false};
    bool m_collecting{false};
    uint32_t m_round{0};
    FlRoundMetrics m_current;
    std::vector<FlObservation> m_observations;
    EventId m_timeoutEvent;
    EventId m_nextEvent;
    EventId m_finishEvent;
    std::ofstream m_roundCsv;
    std::ofstream m_clientCsv;
    std::ofstream m_eventCsv;
    std::ofstream m_observationJson;
    std::function<void(const FlObservation&)> m_finished;
    TracedCallback<uint32_t, uint32_t> m_roundStart;
    TracedCallback<uint32_t, uint32_t> m_modelReceived;
    TracedCallback<uint32_t, uint32_t> m_trainingStart;
    TracedCallback<uint32_t, uint32_t> m_trainingComplete;
    TracedCallback<uint32_t, uint32_t, uint64_t> m_updateReceived;
    TracedCallback<uint32_t, uint32_t, std::string> m_clientDropped;
    TracedCallback<uint32_t, uint32_t, Time> m_roundComplete;
};
} // namespace ns3
#endif
