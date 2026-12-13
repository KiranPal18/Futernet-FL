// SPDX-License-Identifier: GPL-2.0-only
#ifndef FL_ROUND_METRICS_H
#define FL_ROUND_METRICS_H
#include "ns3/nstime.h"
#include <cstdint>
#include <string>
#include <vector>

namespace ns3
{
enum class FlClientState : uint8_t
{
    IDLE, DOWNLOADING, TRAINING, UPLOADING, SUCCESS, DROPPED, TIMEOUT, CANCELLED
};

struct FlClientMetrics
{
    uint32_t round{0};
    uint32_t clientId{0};
    bool selected{false};
    Time start{Seconds(0)};
    Time downloadEnd{Seconds(-1)};
    Time trainingStart{Seconds(-1)};
    Time trainingEnd{Seconds(-1)};
    Time uploadStart{Seconds(-1)};
    Time uploadEnd{Seconds(-1)};
    Time end{Seconds(-1)};
    uint64_t downlinkBytes{0};
    uint64_t uplinkBytes{0};
    std::string status{"not_selected"};
};

struct FlRoundMetrics
{
    uint32_t round{0};
    Time start{Seconds(0)};
    Time end{Seconds(0)};
    uint32_t selected{0};
    uint32_t successful{0};
    uint32_t dropped{0}; //!< Explicit stochastic/hook dropout; excludes timeout/cancel.
    uint32_t required{0};
    uint64_t downlinkBytes{0}; //!< Unique payload received, including partial transfers.
    uint64_t uplinkBytes{0};
    bool timeout{false};
    bool aborted{false}; //!< Parent cancelled an edge round before its own deadline.
    bool quorumMet{false};
    Time Duration() const { return end - start; }
};

/** C++ integration boundary: observations after each round; actions before the next. */
struct FlObservation
{
    FlRoundMetrics round;
    std::vector<FlClientMetrics> clients;
};
struct FlAction
{
    double participationRatio{1.0};
    double minimumSuccessFraction{1.0};
    Time roundTimeout{Seconds(30)};
};
} // namespace ns3
#endif
