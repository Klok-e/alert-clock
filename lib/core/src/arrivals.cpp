#include "arrivals.h"

namespace core {

NearGroup near_group(ThreatKind kind) {
  switch (kind) {
    case ThreatKind::Ballistic: return NearGroup::Ballistic;
    case ThreatKind::Missile: return NearGroup::Missile;
    case ThreatKind::Kab:
    case ThreatKind::Aircraft: return NearGroup::Kab;
    case ThreatKind::Uav:
    case ThreatKind::Recon:
    case ThreatKind::Fpv:
    case ThreatKind::Unknown: return NearGroup::Drone;
  }
  return NearGroup::Drone;
}

void ArrivalTracker::forget(uint32_t now_s) {
  const uint16_t now = static_cast<uint16_t>(now_s);
  for (size_t i = seen_.size(); i-- > 0;) {
    if (static_cast<uint16_t>(now - seen_[i].near_s) > kForgetS) seen_.erase(seen_.begin() + i);
  }
}

NearGroup ArrivalTracker::update(const etl::ivector<NearTrack>& near, uint32_t now_s) {
  forget(now_s);
  const uint16_t now = static_cast<uint16_t>(now_s);
  // Refresh every known track first, so making room for a new one never forgets a track near now.
  for (const NearTrack& track : near) {
    for (Seen& seen : seen_) {
      if (seen.id == track.id) seen.near_s = now;
    }
  }
  NearGroup loudest = NearGroup::None;
  for (const NearTrack& track : near) {
    bool known = false;
    for (const Seen& seen : seen_) {
      if (seen.id == track.id) known = true;
    }
    if (known) continue;
    if (seen_.full()) {
      size_t oldest = 0;
      for (size_t i = 1; i < seen_.size(); ++i) {
        if (static_cast<uint16_t>(now - seen_[i].near_s) > static_cast<uint16_t>(now - seen_[oldest].near_s)) {
          oldest = i;
        }
      }
      seen_.erase(seen_.begin() + oldest);
    }
    seen_.push_back(Seen{track.id, now});
    const NearGroup group = near_group(track.kind);
    if (group > loudest) loudest = group;
  }
  return loudest;
}

}  // namespace core
