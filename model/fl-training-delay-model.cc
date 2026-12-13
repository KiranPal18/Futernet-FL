// SPDX-License-Identifier: GPL-2.0-only
#include "fl-training-delay-model.h"
#include "ns3/abort.h"
#include <algorithm>
#include <cmath>
namespace ns3
{
NS_OBJECT_ENSURE_REGISTERED(TrainingDelayModel);
TypeId TrainingDelayModel::GetTypeId()
{
    static TypeId tid = TypeId("ns3::TrainingDelayModel").SetParent<Object>()
        .SetGroupName("FutureNetFl").AddConstructor<TrainingDelayModel>();
    return tid;
}
TrainingDelayModel::TrainingDelayModel()
    : m_uniform(CreateObject<UniformRandomVariable>()),
      m_lognormal(CreateObject<LogNormalRandomVariable>()) {}
void TrainingDelayModel::Configure(std::string mode, Time mean, double spread)
{
    NS_ABORT_MSG_IF(mode != "Constant" && mode != "Uniform" && mode != "Lognormal",
                    "Unknown delay distribution");
    NS_ABORT_MSG_IF(mean < Seconds(0) || mean > Seconds(10000) || !std::isfinite(spread) ||
                        spread < 0 || spread > 1, "Invalid training distribution parameters");
    m_mode = mode; m_mean = mean; m_spread = spread;
}
Time TrainingDelayModel::Sample()
{
    double mean = m_mean.GetSeconds();
    if (mean == 0 || m_mode == "Constant" || m_spread == 0) { return m_mean; }
    double value = m_mode == "Uniform"
        ? m_uniform->GetValue(mean * (1 - m_spread), mean * (1 + m_spread))
        : m_lognormal->GetValue(std::log(mean) - m_spread * m_spread / 2, m_spread);
    return Seconds(std::clamp(value, 0.0, 10000.0));
}
int64_t TrainingDelayModel::AssignStreams(int64_t stream)
{
    m_uniform->SetStream(stream);
    m_lognormal->SetStream(stream + 1);
    return 2;
}
} // namespace ns3
