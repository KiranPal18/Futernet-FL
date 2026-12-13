// SPDX-License-Identifier: GPL-2.0-only
#include "fl-participation-policy.h"
#include "ns3/abort.h"
#include <algorithm>
#include <cmath>
#include <numeric>
namespace ns3
{
NS_OBJECT_ENSURE_REGISTERED(ClientParticipationPolicy);
NS_OBJECT_ENSURE_REGISTERED(AllClientsPolicy);
NS_OBJECT_ENSURE_REGISTERED(RandomFractionPolicy);
TypeId ClientParticipationPolicy::GetTypeId()
{
    static TypeId tid = TypeId("ns3::ClientParticipationPolicy").SetParent<Object>()
        .SetGroupName("FutureNetFl");
    return tid;
}
TypeId AllClientsPolicy::GetTypeId()
{
    static TypeId tid = TypeId("ns3::AllClientsPolicy").SetParent<ClientParticipationPolicy>()
        .SetGroupName("FutureNetFl").AddConstructor<AllClientsPolicy>();
    return tid;
}
TypeId RandomFractionPolicy::GetTypeId()
{
    static TypeId tid = TypeId("ns3::RandomFractionPolicy").SetParent<ClientParticipationPolicy>()
        .SetGroupName("FutureNetFl").AddConstructor<RandomFractionPolicy>();
    return tid;
}
std::vector<uint32_t> AllClientsPolicy::SelectClients(uint32_t,
    const std::vector<FlClientState>& states) const
{
    std::vector<uint32_t> ids(states.size());
    std::iota(ids.begin(), ids.end(), 0);
    return ids;
}
RandomFractionPolicy::RandomFractionPolicy() : m_rng(CreateObject<UniformRandomVariable>()) {}
void RandomFractionPolicy::SetFraction(double ratio)
{
    NS_ABORT_MSG_IF(!std::isfinite(ratio) || ratio < 0.01 || ratio > 1, "Invalid fraction");
    m_fraction = ratio;
}
int64_t RandomFractionPolicy::AssignStreams(int64_t stream)
{
    m_rng->SetStream(stream);
    return 1;
}
std::vector<uint32_t> RandomFractionPolicy::SelectClients(uint32_t,
    const std::vector<FlClientState>& states) const
{
    std::vector<uint32_t> ids(states.size());
    std::iota(ids.begin(), ids.end(), 0);
    if (ids.empty()) { return ids; }
    auto count = std::min(ids.size(), static_cast<size_t>(std::ceil(m_fraction * ids.size())));
    for (size_t i = 0; i < count; ++i)
    {
        auto j = m_rng->GetInteger(i, ids.size() - 1);
        std::swap(ids[i], ids[j]);
    }
    ids.resize(count);
    std::sort(ids.begin(), ids.end());
    return ids;
}
} // namespace ns3
