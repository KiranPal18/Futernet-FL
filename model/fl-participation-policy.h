// SPDX-License-Identifier: GPL-2.0-only
#ifndef FL_PARTICIPATION_POLICY_H
#define FL_PARTICIPATION_POLICY_H
#include "fl-round-metrics.h"
#include "ns3/object.h"
#include "ns3/random-variable-stream.h"
#include <vector>
namespace ns3
{
class ClientParticipationPolicy : public Object
{
  public:
    static TypeId GetTypeId();
    virtual std::vector<uint32_t> SelectClients(uint32_t round,
        const std::vector<FlClientState>& states) const = 0;
    virtual int64_t AssignStreams(int64_t stream) = 0;
};
class AllClientsPolicy : public ClientParticipationPolicy
{
  public:
    static TypeId GetTypeId();
    std::vector<uint32_t> SelectClients(uint32_t, const std::vector<FlClientState>&) const override;
    int64_t AssignStreams(int64_t) override { return 0; }
};
/** Uniform subset without replacement; count = max(1, ceil(ratio * N)). */
class RandomFractionPolicy : public ClientParticipationPolicy
{
  public:
    static TypeId GetTypeId();
    RandomFractionPolicy();
    void SetFraction(double ratio);
    std::vector<uint32_t> SelectClients(uint32_t, const std::vector<FlClientState>&) const override;
    int64_t AssignStreams(int64_t stream) override;
  private:
    double m_fraction{1};
    Ptr<UniformRandomVariable> m_rng;
};
} // namespace ns3
#endif
