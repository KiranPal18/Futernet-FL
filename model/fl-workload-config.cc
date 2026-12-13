// SPDX-License-Identifier: GPL-2.0-only
#include "fl-workload-config.h"
#include "ns3/abort.h"
#include <algorithm>
#include <cmath>

namespace ns3
{
void
FlWorkloadConfig::Validate() const
{
    NS_ABORT_MSG_IF(numClients < 2 || numClients > 1000, "NumClients must be 2..1000");
    NS_ABORT_MSG_IF(numRounds < 1 || numRounds > 10000, "NumRounds must be 1..10000");
    auto fraction = [](double x, double lo) { return std::isfinite(x) && x >= lo && x <= 1; };
    NS_ABORT_MSG_IF(!fraction(participationRatio, 0.01), "Invalid ParticipationRatio");
    NS_ABORT_MSG_IF(!fraction(minimumSuccessFraction, 0.01), "Invalid MinimumSuccessFraction");
    NS_ABORT_MSG_IF(!fraction(clientDropoutProbability, 0), "Invalid dropout probability");
    NS_ABORT_MSG_IF(globalModelBytes < 1000 || globalModelBytes > 1000000000ULL ||
                        clientUpdateBytes < 1000 || clientUpdateBytes > 1000000000ULL,
                    "Payload sizes must be 1000..1,000,000,000 bytes");
    NS_ABORT_MSG_IF(localTrainingTime < Seconds(0) || localTrainingTime > Seconds(10000),
                    "Invalid training time");
    NS_ABORT_MSG_IF(aggregationTime < Seconds(0) || aggregationTime > Seconds(1000) ||
                        interRoundGap < Seconds(0) || interRoundGap > Seconds(1000),
                    "Invalid aggregation time or inter-round gap");
    NS_ABORT_MSG_IF(roundTimeout < MilliSeconds(100) || roundTimeout > Seconds(100000),
                    "Invalid round timeout");
    NS_ABORT_MSG_IF(transportProtocol != "TCP" && transportProtocol != "UDP", "Use TCP or UDP");
    NS_ABORT_MSG_IF(trainingDelayMode != "Constant" && trainingDelayMode != "Uniform" &&
                        trainingDelayMode != "Lognormal", "Unknown training mode");
    NS_ABORT_MSG_IF(!std::isfinite(trainingSpread) || trainingSpread < 0 ||
                        trainingSpread > 1, "TrainingSpread must be 0..1");
    NS_ABORT_MSG_IF(chunkBytes < 128 || chunkBytes > 60000, "ChunkBytes must be 128..60000");
    NS_ABORT_MSG_IF(udpPacketInterval < NanoSeconds(1), "UDP interval must be positive");
}

uint32_t
FlWorkloadConfig::SelectedCount(uint32_t available) const
{
    return available == 0 ? 0 : std::min(available, std::max(1u,
        static_cast<uint32_t>(std::ceil(participationRatio * available))));
}

uint32_t
FlWorkloadConfig::RequiredCount(uint32_t selected) const
{
    return selected == 0 ? 0 : std::min(selected, std::max(1u,
        static_cast<uint32_t>(std::ceil(minimumSuccessFraction * selected))));
}
} // namespace ns3
