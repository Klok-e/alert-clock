#include <unity.h>

#include "arrivals.h"

using namespace core;

namespace {

etl::vector<NearTrack, kMaxNear> near(std::initializer_list<NearTrack> tracks) {
  etl::vector<NearTrack, kMaxNear> out;
  for (const NearTrack& t : tracks) out.push_back(t);
  return out;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_groups_rank_threats_by_danger() {
  TEST_ASSERT_EQUAL(int(NearGroup::Drone), int(near_group(ThreatKind::Uav)));
  TEST_ASSERT_EQUAL(int(NearGroup::Drone), int(near_group(ThreatKind::Fpv)));
  TEST_ASSERT_EQUAL(int(NearGroup::Drone), int(near_group(ThreatKind::Recon)));
  TEST_ASSERT_EQUAL(int(NearGroup::Drone), int(near_group(ThreatKind::Unknown)));
  TEST_ASSERT_EQUAL(int(NearGroup::Kab), int(near_group(ThreatKind::Kab)));
  TEST_ASSERT_EQUAL(int(NearGroup::Kab), int(near_group(ThreatKind::Aircraft)));
  TEST_ASSERT_EQUAL(int(NearGroup::Missile), int(near_group(ThreatKind::Missile)));
  TEST_ASSERT_EQUAL(int(NearGroup::Ballistic), int(near_group(ThreatKind::Ballistic)));
}

// A clock that has just started knows no tracks, so everything near is announced once; the most
// dangerous new track decides the sound.
void test_each_track_is_announced_once_and_the_most_dangerous_new_one_wins() {
  ArrivalTracker arrivals;
  TEST_ASSERT_EQUAL(int(NearGroup::Missile),
                    int(arrivals.update(near({{1, ThreatKind::Uav}, {2, ThreatKind::Missile}}), 100)));
  TEST_ASSERT_EQUAL(int(NearGroup::None),
                    int(arrivals.update(near({{2, ThreatKind::Missile}, {1, ThreatKind::Uav}}), 102)));
  TEST_ASSERT_EQUAL(int(NearGroup::Kab),
                    int(arrivals.update(near({{1, ThreatKind::Uav}, {3, ThreatKind::Aircraft}}), 104)));
  TEST_ASSERT_EQUAL(int(NearGroup::None), int(arrivals.update(near({}), 106)));
  TEST_ASSERT_EQUAL_UINT(3, arrivals.size());
}

// A track circling the edge of the watch radius stays quiet until it has been away 10 minutes.
void test_a_returning_track_is_new_only_after_ten_minutes_away() {
  ArrivalTracker arrivals;
  const uint32_t start = 65000;  // ages are kept in 16 bits; this run crosses the wrap
  TEST_ASSERT_EQUAL(int(NearGroup::Drone), int(arrivals.update(near({{7, ThreatKind::Fpv}}), start)));
  arrivals.forget(start + 600);
  TEST_ASSERT_EQUAL(int(NearGroup::None), int(arrivals.update(near({{7, ThreatKind::Fpv}}), start + 600)));
  arrivals.forget(start + 1200);
  TEST_ASSERT_EQUAL_UINT(1, arrivals.size());
  arrivals.forget(start + 1201);
  TEST_ASSERT_EQUAL_UINT(0, arrivals.size());
  TEST_ASSERT_EQUAL(int(NearGroup::Drone), int(arrivals.update(near({{7, ThreatKind::Fpv}}), start + 1202)));
}

// More tracks than the memory holds: the one longest away is forgotten first, never a track
// that is near now.
void test_a_full_memory_forgets_the_track_longest_away() {
  ArrivalTracker arrivals;
  for (uint16_t id = 0; id < ArrivalTracker::kCapacity; ++id) {
    arrivals.update(near({{id, ThreatKind::Uav}}), 10 + id);
  }
  TEST_ASSERT_EQUAL_UINT(ArrivalTracker::kCapacity, arrivals.size());
  TEST_ASSERT_EQUAL(int(NearGroup::Drone), int(arrivals.update(near({{100, ThreatKind::Uav}}), 40)));
  TEST_ASSERT_EQUAL_UINT(ArrivalTracker::kCapacity, arrivals.size());
  TEST_ASSERT_EQUAL(int(NearGroup::None), int(arrivals.update(near({{1, ThreatKind::Uav}}), 41)));
  TEST_ASSERT_EQUAL(int(NearGroup::Drone), int(arrivals.update(near({{0, ThreatKind::Uav}}), 42)));
  // A new track listed before the known track longest away must not push that one out.
  TEST_ASSERT_EQUAL(int(NearGroup::Drone),
                    int(arrivals.update(near({{200, ThreatKind::Uav}, {3, ThreatKind::Ballistic}}), 43)));
  TEST_ASSERT_EQUAL(int(NearGroup::None), int(arrivals.update(near({{3, ThreatKind::Ballistic}}), 44)));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_groups_rank_threats_by_danger);
  RUN_TEST(test_each_track_is_announced_once_and_the_most_dangerous_new_one_wins);
  RUN_TEST(test_a_returning_track_is_new_only_after_ten_minutes_away);
  RUN_TEST(test_a_full_memory_forgets_the_track_longest_away);
  return UNITY_END();
}
