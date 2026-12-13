// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2018-2025, The OpenROAD Authors

#include "timingBase.h"

#include <algorithm>
#include <boost/scope_exit.hpp>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include "db_sta/dbNetwork.hh"
#include "db_sta/dbSta.hh"
#include "grt/GlobalRouter.h"
#include "nesterovBase.h"
#include "placerBase.h"
#include "rsz/Resizer.hh"
#include "sta/Clock.hh"
#include "sta/Fuzzy.hh"
#include "sta/Graph.hh"
#include "sta/MinMax.hh"
#include "sta/NetworkClass.hh"
#include "sta/Path.hh"
#include "sta/Sdc.hh"
#include "utl/Logger.h"

namespace gpl {

using utl::GPL;

size_t slackRampAnchorIndex(const size_t net_count, const float nets_percentage)
{
  if (nets_percentage <= 0.0f) {
    return 0;
  }
  // net_count covers nets_percentage % of the constrained nets, so dividing by
  // it expresses the anchor as a percentage of the whole design instead.
  const auto anchor
      = static_cast<size_t>(net_count * kSlackMinPercent / nets_percentage);
  return std::min(net_count - 1, anchor);
}

float computeTimingNetWeight(const float net_slack,
                             const float slack_min,
                             const float slack_max,
                             const float net_weight_max)
{
  if (slack_max <= slack_min) {
    return 1.0f;
  }
  const float criticality = std::clamp(
      (slack_max - net_slack) / (slack_max - slack_min), 0.0f, 1.0f);
  return 1.0f + (net_weight_max - 1.0f) * criticality;
}

// Query only nets in the setup ramp. A net can have several drivers, and
// shortening it must respect the least hold margin seen at any driver.
static float driverHoldSlack(sta::dbSta* sta, odb::dbNet* net)
{
  auto* network = sta->getDbNetwork();
  const sta::PinSet* drivers = network->drivers(network->dbToSta(net));
  float minimum = std::numeric_limits<float>::infinity();
  if (drivers != nullptr) {
    for (const sta::Pin* pin : *drivers) {
      if (auto* vertex = sta->graph()->pinDrvrVertex(pin)) {
        const float slack = sta->slack(vertex, sta::MinMax::min());
        if (std::isfinite(slack) && !sta::fuzzyInf(std::abs(slack))) {
          minimum = std::min(minimum, slack);
        }
      }
    }
  }
  return minimum;
}

// Relax only the data wires on the earliest observed path to a vulnerable
// endpoint. This avoids stretching unrelated branches of a shared cone.
static std::unordered_map<odb::dbNet*, float> earlyPathRisks(
    sta::dbSta* sta, float reserve)
{
  std::unordered_map<odb::dbNet*, float> risk;
  std::vector<std::pair<sta::Path*, float>> early_paths;
  size_t constrained = 0;
  sta->findRequireds();
  for (sta::Vertex* endpoint : sta->endpoints()) {
    auto* path = sta->vertexWorstSlackPath(endpoint, sta::MinMax::min());
    if (!path) {
      continue;
    }
    const float slack = path->slack(sta);
    if (std::isfinite(slack) && !sta::fuzzyInf(std::abs(slack))) {
      ++constrained;
      if (slack < reserve) {
        early_paths.emplace_back(path, slack);
      }
    }
  }
  if (early_paths.empty()) {
    return risk;
  }

  // Preserve more setup freedom when few endpoints need a hold reserve.
  // Use the full reserve once the low-margin tail reaches two percent.
  const float fraction = static_cast<float>(early_paths.size()) / constrained;
  const float guard = reserve * std::min(1.0f, fraction / 0.02f);
  std::unordered_map<const sta::Path*, float> visited;
  for (const auto& [end, slack] : early_paths) {
    if (slack >= guard) {
      continue;
    }
    const float urgency
        = std::clamp(guard / reserve - slack / reserve, 0.0f, 1.0f);
    for (auto* path = end; path && !path->isClock(sta);
         path = path->prevPath()) {
      auto& previous_risk = visited[path];
      if (previous_risk >= urgency) {
        break;
      }
      previous_risk = urgency;
      auto* vertex = path->vertex(sta);
      if (vertex->isDriver(sta->getDbNetwork())) {
        if (auto* net = sta->getDbNetwork()->flatNet(vertex->pin())) {
          auto& net_risk = risk[net];
          net_risk = std::max(net_risk, urgency);
        }
      }
    }
  }
  return risk;
}

namespace {

struct SetupWire
{
  float delay = 0.0f;
  bool previously_weighted = false;
};

using SetupWires = std::unordered_map<const GNet*, SetupWire>;

// Nominate at most one two-pin wire per failing endpoint. Compare arrival
// increments along the same late path so different transitions or timing
// scenarios cannot be mixed into a single wire delay.
SetupWires setupBottlenecks(sta::dbSta* sta, const NesterovBaseCommon& nbc)
{
  size_t constrained = 0;
  std::vector<sta::Path*> failing;
  for (sta::Vertex* endpoint : sta->endpoints()) {
    auto* path = sta->vertexWorstSlackPath(endpoint, sta::MinMax::max());
    if (!path) {
      continue;
    }
    const float slack = path->slack(sta);
    if (!std::isfinite(slack) || sta::fuzzyInf(std::abs(slack))) {
      continue;
    }
    ++constrained;
    if (slack < 0.0f) {
      failing.push_back(path);
    }
  }

  // With widespread violations, wait for a second observation to
  // confirm criticality before adding pull. For a sparse tail the
  // number of endpoints already limits the number of candidates.
  const bool require_persistence = failing.size() > 0.25 * constrained;
  if (require_persistence
      && std::ranges::none_of(nbc.getGNets(), [](const GNet* net) {
           return net->getTimingWeight() > 1.0f;
         })) {
    return {};
  }

  SetupWires wires;
  auto* network = sta->getDbNetwork();
  for (auto* path : failing) {
    const GNet* worst_net = nullptr;
    float peak = 0.0f;
    for (; path && !path->isClock(sta); path = path->prevPath()) {
      const auto* driver = path->prevPath();
      if (!driver || driver->isClock(sta)) {
        break;
      }
      const auto* edge = path->prevEdge(sta);
      if (!edge || !edge->isWire()) {
        continue;
      }
      const float delay = path->arrival().mean() - driver->arrival().mean();
      if (delay <= peak || !std::isfinite(delay) || sta::fuzzyInf(delay)) {
        continue;
      }
      auto* db_net = network->flatNet(driver->pin(sta));
      const auto* net = db_net ? nbc.dbToNb(db_net) : nullptr;
      if (net && net->getGPins().size() == 2
          && (!require_persistence || net->getTimingWeight() > 1.0f)) {
        peak = delay;
        worst_net = net;
      }
    }
    if (worst_net) {
      // Snapshot the previous ramp membership before the weight reset.
      // Multiple endpoints can nominate the same wire. Never sum boosts.
      auto& wire = wires[worst_net];
      wire.delay = std::max(wire.delay, peak);
      wire.previously_weighted = worst_net->getTimingWeight() > 1.0f;
    }
  }
  return wires;
}

// Compare the second percentile against the same reserve as the early
// paths. Shortening a locally safe wire can still displace nearby cells
// when a substantial fraction of endpoints have little hold margin.
float lowerHoldSlack(sta::dbSta* sta)
{
  std::vector<float> slacks;
  for (sta::Vertex* endpoint : sta->endpoints()) {
    auto* path = sta->vertexWorstSlackPath(endpoint, sta::MinMax::min());
    if (path) {
      const float slack = path->slack(sta);
      if (std::isfinite(slack) && !sta::fuzzyInf(std::abs(slack))) {
        slacks.push_back(slack);
      }
    }
  }
  if (slacks.empty()) {
    return 0.0f;
  }
  auto tail = slacks.begin() + (slacks.size() - 1) / 50;
  std::nth_element(slacks.begin(), tail, slacks.end());
  return *tail;
}

// BEGIN SETUP POLICY
constexpr bool exploreMixedAfterInflation() { return false; }

struct SetupPeak
{
  float delay;  // Same-path wire arrival increment in seconds.
  float previous_weight;
  bool reinforce;
};

using ProposalMap = std::unordered_map<const GNet*, SetupPeak>;

// Use the same one-quarter boundary as setupBottlenecks. A broad tail
// already requires persistence, so an unweighted nominee proves that
// the tail is sparse without another endpoint scan.
bool sparseSetupFailures(sta::dbSta* sta, const SetupWires& peaks)
{
  for (const auto& [net, wire] : peaks) {
    if (!wire.previously_weighted) {
      return (true);
    }
  }

  const auto& endpoints = sta->endpoints();
  size_t constrained = 0;
  size_t failing = 0;
  for (auto* endpoint : endpoints) {
    auto* path = sta->vertexWorstSlackPath(endpoint, sta::MinMax::max());
    if (!path) {
      continue;
    }
    const float slack = path->slack(sta);
    if (!std::isfinite(slack) || sta::fuzzyInf(std::abs(slack))) {
      continue;
    }
    ++constrained;
    // Even if every remaining endpoint is constrained, the tail is broad.
    if (slack < 0.0f && ++failing > endpoints.size() / 4) {
      return false;
    }
  }
  return constrained > 0 && failing <= constrained / 4;
}

ProposalMap proposalWires(sta::dbSta* sta,
                          const NesterovBaseCommon& nbc,
                          const SetupWires& original,
                          bool globally_safe,
                          bool late,
                          float reserve)
{
  const bool reinforce = globally_safe && late && !original.empty()
                         && sparseSetupFailures(sta, original);
  ProposalMap proposals;
  proposals.reserve(original.size());
  for (const auto& [net, wire] : original) {
    // Snapshot the previous pressure before the assignment loop resets it.
    proposals.emplace(
        net, SetupPeak{wire.delay, net->getTimingWeight(), reinforce});
  }
  return proposals;
}

float proposeWeight(const SetupPeak& wire,
                    const GNet* net,
                    float raw,
                    float upper,
                    float margin,
                    float delay,
                    float slack,
                    float hold_unit,
                    bool globally_safe,
                    bool late)
{
  const float gain = delay / (delay + 0.05f * hold_unit);
  if (wire.previous_weight <= 1.0f) {
    return raw + std::min(gain, 0.5f) * (upper - raw);
  }
  if (!wire.reinforce) {
    return raw + gain * (upper - raw);
  }

  // Only reinforce peaks in the upper half of both weight ranges. The
  // bonus vanishes for negligible delays and for already saturated gain.
  const float weaker = std::min(wire.previous_weight, raw);
  const float strength = (weaker - 1.0f) / (upper - 1.0f);
  const float agreement = std::max(0.0f, 2.0f * strength - 1.0f);
  const float bonus = agreement * gain * (1.0f - gain);
  return raw + (gain + bonus) * (upper - raw);
}
// END SETUP POLICY

}  // namespace

// TimingBase
TimingBase::TimingBase() = default;

TimingBase::TimingBase(std::shared_ptr<NesterovBaseCommon> nbc,
                       grt::GlobalRouter* grt,
                       rsz::Resizer* rs,
                       utl::Logger* log,
                       sta::dbSta* sta)
    : TimingBase()
{
  grt_ = grt;
  rs_ = rs;
  sta_ = sta;
  nbc_ = std::move(nbc);
  log_ = log;
}

void TimingBase::initTimingOverflowChk()
{
  timingOverflowChk_.clear();
  timingOverflowChk_.resize(timingNetWeightOverflow_.size(), false);
}

bool TimingBase::isTimingNetWeightOverflow(float overflow)
{
  int intOverflow = std::round(overflow * 100);
  // exception case handling
  if (timingNetWeightOverflow_.empty()
      || intOverflow > timingNetWeightOverflow_[0]) {
    return false;
  }

  bool needTdRun = false;
  for (int i = 0; i < timingNetWeightOverflow_.size(); i++) {
    if (timingNetWeightOverflow_[i] > intOverflow) {
      if (!timingOverflowChk_[i]) {
        timingOverflowChk_[i] = true;
        needTdRun = true;
      }
      continue;
    }
    return needTdRun;
  }
  return needTdRun;
}

void TimingBase::addTimingNetWeightOverflow(int overflow)
{
  std::vector<int>::iterator it
      = std::ranges::find(timingNetWeightOverflow_, overflow);

  // only push overflow when the overflow is not in vector.
  if (it == timingNetWeightOverflow_.end()) {
    timingNetWeightOverflow_.push_back(overflow);
  }

  // do sort in reverse order
  std::ranges::sort(timingNetWeightOverflow_, std::greater<int>());
}

void TimingBase::setTimingNetWeightOverflows(const std::vector<int>& overflows)
{
  // sort by decreasing order
  auto sorted = overflows;
  std::ranges::sort(sorted, std::greater<int>());
  for (auto& overflow : sorted) {
    addTimingNetWeightOverflow(overflow);
  }
  initTimingOverflowChk();
}

void TimingBase::deleteTimingNetWeightOverflow(int overflow)
{
  std::vector<int>::iterator it
      = std::ranges::find(timingNetWeightOverflow_, overflow);
  // only erase overflow when the overflow is in vector.
  if (it != timingNetWeightOverflow_.end()) {
    timingNetWeightOverflow_.erase(it);
  }
}

void TimingBase::clearTimingNetWeightOverflow()
{
  timingNetWeightOverflow_.clear();
}

size_t TimingBase::getTimingNetWeightOverflowSize() const
{
  return timingNetWeightOverflow_.size();
}

void TimingBase::setTimingNetWeightMax(float max)
{
  net_weight_max_ = max;
}

void TimingBase::setTimingNetsPercentage(float percentage)
{
  nets_percentage_ = percentage;
}

bool TimingBase::executeTimingDriven(bool run_journal_restore,
                                     bool enable_repair_timing,
                                     bool placement_sta_only)
{
  if (placement_sta_only) {
    // runTimingDriven has synchronized the current coordinates into OpenDB.
    // Refresh every placement parasitic before sampling finite driver slack.
    rs_->estimateParasitics()->estimateParasitics(est::ParasiticsSrc::kPlacement);
    rs_->findResizeSlacks1();
    debugPrint(log_, GPL, "timing", 1,
               "CURRENT_PLACEMENT_STA fresh placement RC and driver slacks");
  } else {
    BOOST_SCOPE_EXIT_ALL(&)
    {
      if (!run_journal_restore) {
        nbc_->fixPointers();
      }
    };

    rs_->findResizeSlacks(run_journal_restore,
                          (enable_repair_timing && repair_timing_),
                          repair_tns_end_percent_,
                          [](const odb::dbNet* net) {
                            return isValidSigType(net->getSigType());
                          });
  }

  // get worst resize nets
  rs_->setWorstSlackNetsPercent(nets_percentage_);
  sta::NetSeq worst_slack_nets = rs_->resizeWorstSlackNets();

  if (worst_slack_nets.empty()) {
    log_->warn(
        GPL,
        105,
        "Timing-driven: no net slacks found. Timing-driven mode disabled.");
    return false;
  }

  // worst_slack_nets is sorted by increasing slack, so the ramp runs from the
  // anchor percentile up to the best slack still in the list.
  const size_t slack_min_index
      = slackRampAnchorIndex(worst_slack_nets.size(), nets_percentage_);
  const auto worst_slack
      = rs_->resizeNetSlack(worst_slack_nets.front()).value();
  const auto slack_min
      = rs_->resizeNetSlack(worst_slack_nets[slack_min_index]).value();
  const auto slack_max = rs_->resizeNetSlack(worst_slack_nets.back()).value();

  if (sta::fuzzyInf(worst_slack)) {
    log_->warn(GPL,
               102,
               "Timing-driven: no slacks found. Timing-driven mode disabled.");
    return false;
  }

  log_->info(GPL, 106, "Timing-driven: worst slack {}", worst_slack);
  debugPrint(log_,
             GPL,
             "timing",
             1,
             "Timing-driven: weight ramp {} to {}, anchored on net {} of {}.",
             slack_min,
             slack_max,
             slack_min_index + 1,
             worst_slack_nets.size());

  // Reserve a small amount of early-path slack for placement and RC error.
  // Use the fastest constrained clock to keep the margin in design units.
  float hold_margin = 0.0f;
  if (placement_sta_only && sta_ != nullptr) {
    float period = std::numeric_limits<float>::infinity();
    for (const sta::Clock* clock : sta_->cmdSdc()->clocks()) {
      const float clock_period = clock->period();
      if (clock_period > 0.0f && !sta::fuzzyInf(clock_period)) {
        period = std::min(period, clock_period);
      }
    }
    if (std::isfinite(period)) {
      hold_margin = 0.02f * period;
    }
  }

  const float early_reserve = 5.0f * hold_margin;
  std::unordered_map<odb::dbNet*, float> early_risks;
  if (early_reserve > 0.0f) {
    early_risks = earlyPathRisks(sta_, early_reserve);
  }

  // Keep the last two-pin weights across the reset in the assignment loop.
  std::unordered_map<const GNet*, float> previous_hold_weights;
  if (placement_sta_only) {
    for (const GNet* net : nbc_->getGNets()) {
      if (net->getTimingWeight() < 1.0f && net->getGPins().size() == 2) {
        previous_hold_weights.emplace(net, net->getTimingWeight());
      }
    }
  }
  // Scale the threshold for changes on the current early paths by
  // the size of the native setup pool.
  const double refresh_threshold = 0.005 * worst_slack_nets.size();
  double hold_change = 0.0;
  hold_weights_changed_ = false;

  SetupWires bottlenecks;
  const bool late = ++observation_index_ >= 2 && inflation_complete_;
  const bool setup_active = placement_sta_only && sta_ && worst_slack < 0.0f;
  const bool gate_one = setup_active && sta_->worstSlack(sta::MinMax::min()) > 0.0f;
  const float hold_tail = gate_one ? lowerHoldSlack(sta_) : 0.0f;
  if (gate_one) {
    bottlenecks = setupBottlenecks(sta_, *nbc_);
  }
  const bool globally_safe = gate_one && hold_tail >= early_reserve;
  const bool permit = setup_active && (globally_safe || (late && exploreMixedAfterInflation()));
  ProposalMap proposed;
  if (permit) {
    proposed = proposalWires(sta_, *nbc_, bottlenecks, globally_safe, late, early_reserve);
  }
  size_t global_skips = 0, local_skips = 0, tested = 0;
  size_t direct_up = 0, direct_down = 0, applied = 0, eligible_pool = 0;

  constexpr bool include_hpwl = false;
  float scale = 1.0f;
  if (placement_sta_only && include_hpwl) {
    std::vector<int64_t> lengths;
    for (const GNet* net : nbc_->getGNets()) {
      if (net->getGPins().size() >= 2
          && net->getPbNet()->getSigType() == odb::dbSigType::SIGNAL
          && net->getHpwl() > 0) {
        lengths.push_back(net->getHpwl());
      }
    }
    if (!lengths.empty()) {
      auto p90 = lengths.begin() + (9 * lengths.size() - 1) / 10;
      std::nth_element(lengths.begin(), p90, lengths.end());
      scale = static_cast<float>(*p90);
    }
  }
  size_t ramp_pool = 0;
  size_t two_pin_ramp = 0;
  size_t two_pin_damped = 0;
  int weighted_net_count = 0;
  for (auto& gNet : nbc_->getGNets()) {
    // default weight
    gNet->setTimingWeight(1.0);
    if (gNet->getGPins().size() > 1) {
      auto net_slack_opt = rs_->resizeNetSlack(gNet->getPbNet()->getDbNet());
      if (!net_slack_opt) {
        continue;
      }
      auto net_slack = net_slack_opt.value();
      if (!std::isfinite(net_slack) || sta::fuzzyInf(std::abs(net_slack))) {
        continue;
      }
      if (net_slack < slack_max) {
        float weight = computeTimingNetWeight(
            net_slack, slack_min, slack_max, net_weight_max_);
        const float proxy_fd_ramp_floor = weight;
        if (early_reserve > 0.0f && setup_active && net_slack < 0.0f
            && gNet->getGPins().size() == 2 && weight < net_weight_max_) {
          ++eligible_pool;
          global_skips += !permit;
          const auto orig = bottlenecks.find(gNet);
          const auto pick = proposed.find(gNet);
          const bool old_hit = globally_safe && orig != bottlenecks.end();
          const bool new_hit = permit && pick != proposed.end();
          if (old_hit || new_hit) {
            const float margin = driverHoldSlack(sta_, gNet->getPbNet()->getDbNet());
            const float raw_before = weight;
            float reference = weight;
            if (old_hit && std::isfinite(margin) && margin > early_reserve + orig->second.delay) {
              const float delay = orig->second.delay;
              const float gain = delay / (delay + 0.05f * hold_margin);
              const float pull = orig->second.previously_weighted ? gain : std::min(gain, 0.5f);
              reference += pull * (net_weight_max_ - reference);
            }
            if (new_hit) {
              ++tested;
              const float delay = pick->second.delay;
              if (std::isfinite(delay) && delay > 0.0f && std::isfinite(margin)
                  && margin > early_reserve + delay) {
                const float proposal = proposeWeight(pick->second, gNet, weight,
                      net_weight_max_, margin, delay, net_slack, hold_margin, globally_safe, late);
                if (std::isfinite(proposal)) {
                  weight = std::clamp(proposal, weight, net_weight_max_);
                }
              } else {
                ++local_skips;
              }
            }
            direct_up += weight > reference;
            direct_down += weight < reference;
            applied += weight > raw_before;
          }
        }
        weight = std::clamp(weight, proxy_fd_ramp_floor, net_weight_max_);
        if (placement_sta_only) {
          const auto* net = gNet;
          const float extra_pins = static_cast<float>(net->getGPins().size() - 2);
          const float relative_span = include_hpwl ? std::max<int64_t>(0, net->getHpwl()) / scale : 0.0f;
          const float gain = 1.0f / (1.0f + relative_span + extra_pins / 8.0f);
          const float adjusted = 1.0f + (weight - 1.0f) * gain;
          ++ramp_pool;
          if (net->getGPins().size() == 2) {
            ++two_pin_ramp;
            two_pin_damped += adjusted < weight;
          }
          weight = adjusted;
        }
        if (hold_margin > 0.0f && weight > 1.0f) {
          const float hold_slack
              = driverHoldSlack(sta_, gNet->getPbNet()->getDbNet());
          if (hold_slack < hold_margin) {
            const float hold_scale = std::max(0.0f, hold_slack / hold_margin);
            weight = 1.0f + (weight - 1.0f) * hold_scale;
          }
        }
        gNet->setTimingWeight(weight);
        weighted_net_count += weight != 1.0f;
      } else if (early_reserve > 0.0f && net_slack > early_reserve
                 && gNet->getGPins().size() == 2) {
        // The one load is on the observed short path. A multi-load tree
        // could spend this wirelength allowance on a different branch.
        const auto found = early_risks.find(gNet->getPbNet()->getDbNet());
        if (found != early_risks.end()) {
          const float s3b_hold_ceiling = 1.0f - 0.5f * found->second;
          float weight = s3b_hold_ceiling;
          const auto prior = previous_hold_weights.find(gNet);
          const float previous
              = prior == previous_hold_weights.end() ? 1.0f : prior->second;

          // On persistently vulnerable data wires, spend extra setup
          // headroom only in the lower half of the hold reserve.
          if (previous < 1.0f) {
            const float margin
                = driverHoldSlack(sta_, gNet->getPbNet()->getDbNet());
            const float target = 2.5f * hold_margin;
            if (std::isfinite(margin) && margin < target) {
              weight -= 0.25f * std::clamp(1.0f - margin / target, 0.0f, 1.0f);
            }
          }
          hold_change += std::abs(weight - previous);
          hold_weights_changed_ = hold_change > refresh_threshold;
          weight = std::clamp(weight, 0.0f, s3b_hold_ceiling);
          gNet->setTimingWeight(std::clamp(weight, 0.0f, 1.0f));
          weighted_net_count += weight != 1.0f;
        }
      }
      debugPrint(log_,
                 GPL,
                 "timing",
                 1,
                 "net:{} slack:{} weight:{}",
                 gNet->getPbNet()->getDbNet()->getConstName(),
                 net_slack,
                 gNet->getTotalWeight());
    }
  }

  debugPrint(log_, GPL, "timing", 1,
             "NR_POLICY callback={} late={} safe={} pool={} global_skips={} "
             "tested={} local_skips={} applied={} direct_up={} direct_down={}",
             observation_index_, int(late), int(globally_safe), eligible_pool,
             global_skips, tested, local_skips, applied, direct_up, direct_down);

  if (placement_sta_only) {
    const auto& nets = nbc_->getGNets();
    const auto above_one = std::count_if(nets.begin(), nets.end(), [](const GNet* net) {
      return net->getTimingWeight() > 1.0f;
    });
    debugPrint(log_, GPL, "timing", 1,
               "SPARSITY_WEIGHTED count={} ramp_pool={} two_pin_ramp={} two_pin_damped={} p90_dbu={}",
               above_one, ramp_pool, two_pin_ramp, two_pin_damped, include_hpwl ? scale : 0.0f);
  }
  debugPrint(log_,
             GPL,
             "timing",
             1,
             "Timing-driven: weighted {} nets.",
             weighted_net_count);
  return true;
}

}  // namespace gpl
