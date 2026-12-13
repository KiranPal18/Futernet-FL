// SPDX-License-Identifier: GPL-2.0-only
#ifndef FL_HELPER_H
#define FL_HELPER_H
#include "ns3/fl-server-application.h"
#include "ns3/node-container.h"
#include <vector>
namespace ns3
{
struct FlClientProfile
{
    double trainingScale{1};
    uint64_t modelBytes{0}; //!< Zero inherits workload value.
    uint64_t updateBytes{0};
};
class FlHelper
{
  public:
    explicit FlHelper(FlWorkloadConfig config = {});
    void SetWorkloadAttribute(const std::string& name, const std::string& value);
    void SetParticipationPolicy(Ptr<ClientParticipationPolicy> policy);
    Ptr<FlServerApplication> InstallServer(Ptr<Node> node, uint16_t port = 9000);
    std::vector<Ptr<FlClientApplication>> InstallClients(const NodeContainer& nodes,
        const std::vector<Ipv4Address>& addresses, Ipv4Address serverAddress,
        const std::vector<FlClientProfile>& profiles = {}, uint16_t serverPort = 9000,
        uint16_t clientPort = 9001);
    void EnableTracing(const std::string& directory);
    int64_t AssignStreams(int64_t stream);
    FlWorkloadConfig GetConfig() const;
  private:
    FlWorkloadConfig m_config;
    Ptr<ClientParticipationPolicy> m_policy;
    Ptr<FlServerApplication> m_server;
};
} // namespace ns3
#endif
