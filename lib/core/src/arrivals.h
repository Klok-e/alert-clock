#pragma once

#include <cstddef>
#include <cstdint>

#include <etl/vector.h>

#include "wire.h"

namespace core {

// Threat groups that each have their own target sound, least dangerous first.
enum class NearGroup : uint8_t { None, Drone, Kab, Missile, Ballistic };
NearGroup near_group(ThreatKind kind);

// Remembers which near tracks have been announced. A track is new when its id has not been near
// within the last kForgetS seconds, so a clock that has just started announces every near track.
class ArrivalTracker {
 public:
  static constexpr size_t kCapacity = 16;
  static constexpr uint16_t kForgetS = 600;

  // Records the near list of a snapshot with fresh threats at `now_s` (seconds on any
  // monotonic clock) and returns the most dangerous group among the new tracks.
  NearGroup update(const etl::ivector<NearTrack>& near, uint32_t now_s);
  // Forgets tracks away for longer than kForgetS. Call it at least every 18 hours: ages are
  // kept in 16 bits.
  void forget(uint32_t now_s);
  size_t size() const { return seen_.size(); }

 private:
  struct Seen {
    uint16_t id;
    uint16_t near_s;  // low 16 bits of the last time it was near
  };
  etl::vector<Seen, kCapacity> seen_;
};

}  // namespace core
