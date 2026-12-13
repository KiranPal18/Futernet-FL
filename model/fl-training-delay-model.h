// SPDX-License-Identifier: GPL-2.0-only
#ifndef FL_TRAINING_DELAY_MODEL_H
#define FL_TRAINING_DELAY_MODEL_H
#include "ns3/nstime.h"
#include "ns3/object.h"
#include "ns3/random-variable-stream.h"
#include <string>
namespace ns3
{
/** Lognormal has the configured (unclipped) mean, sigma in log space; capped at 10,000s. */
class TrainingDelayModel : public Object
{
  public:
    static TypeId GetTypeId();
    TrainingDelayModel();
    void Configure(std::string mode, Time mean, double spread);
    virtual Time Sample();
    int64_t AssignStreams(int64_t stream);
  private:
    std::string m_mode{"Constant"};
    Time m_mean{Seconds(2)};
    double m_spread{0.5};
    Ptr<UniformRandomVariable> m_uniform;
    Ptr<LogNormalRandomVariable> m_lognormal;
};
} // namespace ns3
#endif
