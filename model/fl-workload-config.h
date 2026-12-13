// SPDX-License-Identifier: GPL-2.0-only
#ifndef FL_WORKLOAD_CONFIG_H
#define FL_WORKLOAD_CONFIG_H

#include "ns3/nstime.h"
#include <cstdint>
#include <string>

namespace ns3
{
/** Workload values use decimal bytes (MB = 1,000,000 bytes). No ML dependency. */
struct FlWorkloadConfig
{
    uint32_t numClients{10};
    uint32_t numRounds{20};
    double participationRatio{1.0};
    uint64_t globalModelBytes{10000000};
    uint64_t clientUpdateBytes{10000000};
    Time localTrainingTime{Seconds(2)};
    std::string trainingDelayMode{"Constant"};
    double trainingSpread{0.5}; //!< Uniform relative half-width; Lognormal log sigma.
    Time aggregationTime{MilliSeconds(100)};
    Time roundTimeout{Seconds(30)};
    double clientDropoutProbability{0.0};
    double minimumSuccessFraction{1.0};
    std::string transportProtocol{"TCP"};
    Time interRoundGap{MilliSeconds(100)};
    uint32_t chunkBytes{1200};
    Time udpPacketInterval{MicroSeconds(100)};

    void Validate() const;
    uint32_t SelectedCount(uint32_t available) const;
    uint32_t RequiredCount(uint32_t selected) const;
};
} // namespace ns3
#endif
