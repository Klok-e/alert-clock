#include <unity.h>
#include "output_policy.h"
using namespace core;
struct Sink final : OutputSink {
  uint8_t screen = 0;
  uint16_t hz = 0;
  uint8_t volume = 0;
  uint32_t rgb = 0;
  void backlight(uint8_t value) override { screen = value; }
  void buzzer(uint16_t value, uint8_t percent) override { hz = value; volume = percent; }
  void led(uint8_t r, uint8_t g, uint8_t b) override { rgb = uint32_t(r)<<16 | uint32_t(g)<<8 | b; }
};
void setUp() {}
void tearDown() {}
void test_profiles_apply_at_boundaries_and_stop_automatic_sound() {
  Sink sink; OutputController out(sink); OutputSettings settings;
  out.configure(settings, 0);
  TEST_ASSERT_EQUAL_UINT8(5, sink.screen);
  out.observe(true, 600, Banner::Red, false, Sound::AlertRaised, 1);
  TEST_ASSERT_EQUAL_UINT8(80, sink.screen);
  TEST_ASSERT_EQUAL_UINT16(2730, sink.hz);
  out.observe(true, 1380, Banner::Red, false, Sound::None, 2);
  TEST_ASSERT_EQUAL_UINT8(5, sink.screen);
  TEST_ASSERT_EQUAL_UINT16(0, sink.hz);
  out.observe(true, 599, Banner::Red, false, Sound::None, 3);
  TEST_ASSERT_TRUE(out.night());
  out.observe(false, 900, Banner::Red, false, Sound::None, 4);
  TEST_ASSERT_TRUE(out.night());
  settings.night_start = 600; settings.night_end = 660;
  out.configure(settings, 5);
  out.observe(true, 600, Banner::Red, false, Sound::None, 6);
  TEST_ASSERT_TRUE(out.night());
  out.observe(true, 660, Banner::Red, false, Sound::None, 7);
  TEST_ASSERT_FALSE(out.night());
}
void test_preview_finishes_and_replays_only_latest_permitted_live_event() {
  Sink sink; OutputController out(sink);
  out.observe(false, 0, Banner::None, false, Sound::None, 0);
  TEST_ASSERT_TRUE(out.preview(OutputProfile{}, PreviewTarget::Raised, 10));
  TEST_ASSERT_EQUAL_UINT16(2730, sink.hz);
  out.configure(OutputSettings{}, 15);
  TEST_ASSERT_EQUAL_UINT16(2730, sink.hz);
  out.observe(false, 0, Banner::Red, false, Sound::AlertRaised, 20);
  out.update(1310);
  TEST_ASSERT_FALSE(out.sound_busy());
  TEST_ASSERT_EQUAL_UINT16(0, sink.hz);
  TEST_ASSERT_FALSE(out.preview(OutputProfile{}, PreviewTarget::Screen, 1311));
  out.gateway_advanced();
  out.observe(true, 720, Banner::Red, false, Sound::None, 1312);
  TEST_ASSERT_TRUE(out.preview(OutputProfile{}, PreviewTarget::Screen, 1400));
  out.observe(true, 720, Banner::Red, false, Sound::AlertEscalated, 1500);
  out.observe(true, 720, Banner::Yellow, false, Sound::None, 1600);
  out.update(4400);
  TEST_ASSERT_FALSE(out.sound_busy());
  TEST_ASSERT_EQUAL_HEX32(0x302000, sink.rgb);
  out.gateway_advanced();
  TEST_ASSERT_TRUE(out.preview(OutputProfile{}, PreviewTarget::Screen, 4500));
  out.observe(true, 720, Banner::Red, false, Sound::AlertRaised, 4600);
  out.observe(true, 720, Banner::None, false, Sound::AlertCleared, 4700);
  out.update(7500);
  TEST_ASSERT_EQUAL_INT(int(Sound::AlertCleared), int(out.active_sound()));
  TEST_ASSERT_EQUAL_UINT16(1400, sink.hz);
  out.update(7580);
  TEST_ASSERT_FALSE(out.sound_busy());
}
void test_led_preview_fades_into_its_start_colour_replaces_and_fades_back() {
  Sink sink; OutputController out(sink);
  out.observe(true, 720, Banner::Red, false, Sound::None, 0);
  TEST_ASSERT_EQUAL_HEX32(0x400000, sink.rgb);
  // The alert preview starts from off: the live red fades out over 300 ms, then holds.
  TEST_ASSERT_TRUE(out.preview(OutputProfile{}, PreviewTarget::LedRed, 100));
  out.update(250); TEST_ASSERT_EQUAL_HEX32(0x200000, sink.rgb);
  out.update(500); TEST_ASSERT_EQUAL_HEX32(0, sink.rgb);
  // A new preview replaces it at once; the clear preview starts from alert red.
  TEST_ASSERT_TRUE(out.preview(OutputProfile{}, PreviewTarget::LedClear, 600));
  out.update(750); TEST_ASSERT_EQUAL_HEX32(0x200000, sink.rgb);
  out.update(1500); TEST_ASSERT_EQUAL_HEX32(0x400000, sink.rgb);
  out.update(1800); TEST_ASSERT_EQUAL_HEX32(0x200000, sink.rgb);  // 1 s lead-in, then the fade
  out.update(4000);
  TEST_ASSERT_TRUE(out.preview_busy());
  TEST_ASSERT_EQUAL_HEX32(0, sink.rgb);
  // 3.5 s after the replacing preview began, the LED fades back to the live colour.
  out.update(4100); TEST_ASSERT_FALSE(out.preview_busy());
  out.update(4250); TEST_ASSERT_EQUAL_HEX32(0x200000, sink.rgb);
  out.update(4400); TEST_ASSERT_EQUAL_HEX32(0x400000, sink.rgb);
  // A screen preview replacing an LED preview fades the LED back too.
  out.gateway_advanced();
  TEST_ASSERT_TRUE(out.preview(OutputProfile{}, PreviewTarget::LedYellow, 5000));
  out.update(5500); TEST_ASSERT_EQUAL_HEX32(0, sink.rgb);
  TEST_ASSERT_TRUE(out.preview(OutputProfile{}, PreviewTarget::Screen, 5600));
  out.update(5750); TEST_ASSERT_EQUAL_HEX32(0x200000, sink.rgb);
  out.update(5900); TEST_ASSERT_EQUAL_HEX32(0x400000, sink.rgb);
}
void test_muted_new_event_and_settings_save_do_not_resurrect_old_alerts() {
  Sink sink; OutputController out(sink); OutputSettings settings;
  out.observe(true, 720, Banner::None, false, Sound::None, 0);
  TEST_ASSERT_TRUE(out.preview(OutputProfile{19, 37, 0}, PreviewTarget::Screen, 1));
  TEST_ASSERT_EQUAL_UINT8(19, sink.screen);
  out.observe(true, 720, Banner::Red, false, Sound::AlertRaised, 2);
  settings.day.sound_mask = 1;
  settings.day.screen_percent = 44;
  out.configure(settings, 3);
  TEST_ASSERT_EQUAL_UINT8(19, sink.screen);
  out.observe(true, 720, Banner::Red, false, Sound::AlertEscalated, 4);
  out.update(3001);
  TEST_ASSERT_EQUAL_UINT8(44, sink.screen);
  TEST_ASSERT_FALSE(out.sound_busy());
  out.gateway_advanced();
  TEST_ASSERT_TRUE(out.preview(OutputProfile{}, PreviewTarget::Screen, 4000));
  out.observe(true, 720, Banner::Red, false, Sound::AlertRaised, 4001);
  out.observe(true, 720, Banner::NoData, false, Sound::None, 4002);
  out.update(7000);
  TEST_ASSERT_FALSE(out.sound_busy());
}
void test_animations_and_sound_deadlines_survive_wrap_and_late_updates() {
  Sink sink; OutputController out(sink);
  const uint32_t start = UINT32_MAX - 200;
  out.observe(true, 720, Banner::Red, false, Sound::AlertRaised, start);
  out.update(start + 250);
  TEST_ASSERT_EQUAL_HEX32(0x400000, sink.rgb);
  out.update(start + 500);
  TEST_ASSERT_EQUAL_HEX32(0, sink.rgb);
  out.update(start + 1800);
  TEST_ASSERT_EQUAL_HEX32(0x400000, sink.rgb);
  TEST_ASSERT_EQUAL_UINT16(0, sink.hz);
  out.observe(true, 720, Banner::None, false, Sound::AlertCleared, start + 1801);
  TEST_ASSERT_EQUAL_UINT16(1400, sink.hz);
  out.update(start + 1881);
  TEST_ASSERT_EQUAL_UINT16(0, sink.hz);
  out.update(start + 2001);
  TEST_ASSERT_EQUAL_HEX32(0x200000, sink.rgb);
  out.update(start + 2201);
  TEST_ASSERT_EQUAL_HEX32(0, sink.rgb);
  out.observe(true, 720, Banner::NoData, false, Sound::None, 3000);
  out.update(3100); TEST_ASSERT_EQUAL_HEX32(0x180800, sink.rgb);
  out.update(3200); TEST_ASSERT_EQUAL_HEX32(0, sink.rgb);
  out.update(3450); TEST_ASSERT_EQUAL_HEX32(0x180800, sink.rgb);
  out.update(3550); TEST_ASSERT_EQUAL_HEX32(0, sink.rgb);
  out.update(8100); TEST_ASSERT_EQUAL_HEX32(0x180800, sink.rgb);
}
void test_automatic_sound_stops_when_live_state_invalidates_it() {
  for (int kind = 0; kind < 3; ++kind) {
    Sink sink; OutputController out(sink); OutputSettings settings;
    if (kind == 2) settings.day.sound_mask = 1;
    out.configure(settings, 0);
    out.observe(true, 720, Banner::Red, false,
                kind == 0 ? Sound::AlertEscalated : Sound::AlertRaised, 100);
    TEST_ASSERT_EQUAL_UINT16(2730, sink.hz);
    out.observe(true, 720, kind == 0 ? Banner::Yellow : kind == 1 ? Banner::NoData : Banner::None, false,
                kind == 2 ? Sound::AlertCleared : Sound::None, 110);
    TEST_ASSERT_EQUAL_UINT16(0, sink.hz);
    settings.day.sound_mask = 7;
    out.configure(settings, 120);
    TEST_ASSERT_FALSE(out.sound_busy());
  }
}
void test_sound_switch_mutes_live_sounds_and_volume_follows_profile_or_preview() {
  Sink sink; OutputController out(sink); OutputSettings settings;
  settings.day.volume_percent = 40;
  settings.sound_on = false;
  out.configure(settings, 0);
  out.observe(true, 720, Banner::Red, false, Sound::AlertRaised, 10);
  TEST_ASSERT_FALSE(out.sound_busy());
  TEST_ASSERT_EQUAL_UINT16(0, sink.hz);
  // A preview still plays, at the draft volume.
  TEST_ASSERT_TRUE(out.preview(OutputProfile{80, 100, 7, 15}, PreviewTarget::Raised, 20));
  TEST_ASSERT_EQUAL_UINT16(2730, sink.hz);
  TEST_ASSERT_EQUAL_UINT8(15, sink.volume);
  out.update(2000);
  out.gateway_advanced();
  settings.sound_on = true;
  out.configure(settings, 2001);
  out.observe(true, 720, Banner::Red, false, Sound::AlertEscalated, 2002);
  TEST_ASSERT_EQUAL_UINT16(2730, sink.hz);
  TEST_ASSERT_EQUAL_UINT8(40, sink.volume);
  // Switching sound off stops a sound already playing.
  settings.sound_on = false;
  out.configure(settings, 2010);
  TEST_ASSERT_FALSE(out.sound_busy());
  TEST_ASSERT_EQUAL_UINT16(0, sink.hz);
}
// Each threat group has its own pattern; previews play them whatever the toggles say.
void test_target_previews_play_each_group_pattern() {
  Sink sink; OutputController out(sink); OutputSettings settings;
  settings.sound_on = false;
  out.configure(settings, 0);
  out.observe(true, 720, Banner::None, false, Sound::None, 0);
  struct Probe { PreviewTarget target; uint32_t at; uint16_t hz; };
  const Probe probes[] = {
      {PreviewTarget::NearDrone, 0, 2200}, {PreviewTarget::NearDrone, 150, 0}, {PreviewTarget::NearDrone, 250, 2200},
      {PreviewTarget::NearDrone, 300, 0},
      {PreviewTarget::NearKab, 0, 1800}, {PreviewTarget::NearKab, 130, 0}, {PreviewTarget::NearKab, 519, 1800},
      {PreviewTarget::NearKab, 520, 0},
      {PreviewTarget::NearMissile, 0, 1500}, {PreviewTarget::NearMissile, 199, 2200},
      {PreviewTarget::NearMissile, 399, 3000}, {PreviewTarget::NearMissile, 420, 0},
      {PreviewTarget::NearMissile, 450, 1500}, {PreviewTarget::NearMissile, 850, 0},
      {PreviewTarget::NearBallistic, 0, 3000}, {PreviewTarget::NearBallistic, 60, 0},
      {PreviewTarget::NearBallistic, 900, 3000}, {PreviewTarget::NearBallistic, 950, 0},
  };
  uint32_t start = 1000;
  for (const Probe& probe : probes) {
    out.gateway_advanced();
    TEST_ASSERT_TRUE(out.preview(OutputProfile{80, 100, 0, 100}, probe.target, start));
    out.update(start + probe.at);
    TEST_ASSERT_EQUAL_UINT16(probe.hz, sink.hz);
    start += 5000;
    out.update(start - 1);
  }
}
void test_target_sounds_yield_to_alerts_and_to_more_dangerous_targets() {
  Sink sink; OutputController out(sink);
  out.configure(OutputSettings{}, 0);
  out.observe(true, 720, Banner::None, true, Sound::NearDrone, 10);
  TEST_ASSERT_EQUAL_UINT16(2200, sink.hz);
  out.observe(true, 720, Banner::None, true, Sound::NearBallistic, 50);  // cuts in
  TEST_ASSERT_EQUAL_INT(int(Sound::NearBallistic), int(out.active_sound()));
  TEST_ASSERT_EQUAL_UINT16(3000, sink.hz);
  out.observe(true, 720, Banner::None, true, Sound::NearMissile, 60);  // less dangerous: dropped
  TEST_ASSERT_EQUAL_INT(int(Sound::NearBallistic), int(out.active_sound()));
  out.observe(true, 720, Banner::Red, true, Sound::AlertRaised, 70);  // an alert replaces it
  TEST_ASSERT_EQUAL_INT(int(Sound::AlertRaised), int(out.active_sound()));
  out.observe(true, 720, Banner::Red, true, Sound::NearBallistic, 80);  // and is never interrupted
  TEST_ASSERT_EQUAL_INT(int(Sound::AlertRaised), int(out.active_sound()));
  out.update(2000);
  TEST_ASSERT_FALSE(out.sound_busy());

  out.observe(true, 720, Banner::Red, false, Sound::NearKab, 2100);  // nothing near any more
  TEST_ASSERT_FALSE(out.sound_busy());
  out.observe(true, 720, Banner::Red, true, Sound::NearKab, 2200);
  TEST_ASSERT_EQUAL_UINT16(1800, sink.hz);
  out.observe(true, 720, Banner::Red, false, Sound::None, 2300);  // the area emptied: it stops
  TEST_ASSERT_FALSE(out.sound_busy());
  TEST_ASSERT_EQUAL_UINT16(0, sink.hz);

  out.observe(true, 1380, Banner::Red, true, Sound::NearBallistic, 3000);  // night: off by default
  TEST_ASSERT_FALSE(out.sound_busy());
  OutputSettings settings;
  settings.day.sound_mask = 7;
  out.configure(settings, 3100);
  out.observe(true, 720, Banner::Red, true, Sound::NearBallistic, 3200);
  TEST_ASSERT_FALSE(out.sound_busy());
}
void test_a_target_waiting_for_a_preview_never_displaces_a_waiting_alert() {
  Sink sink; OutputController out(sink);
  out.configure(OutputSettings{}, 0);
  out.observe(true, 720, Banner::None, true, Sound::None, 0);
  TEST_ASSERT_TRUE(out.preview(OutputProfile{}, PreviewTarget::Screen, 10));
  out.observe(true, 720, Banner::None, true, Sound::NearDrone, 20);
  out.observe(true, 720, Banner::None, true, Sound::NearMissile, 30);
  out.observe(true, 720, Banner::None, true, Sound::NearKab, 40);
  out.update(3010);
  TEST_ASSERT_EQUAL_INT(int(Sound::NearMissile), int(out.active_sound()));
  out.update(4000);
  out.gateway_advanced();
  TEST_ASSERT_TRUE(out.preview(OutputProfile{}, PreviewTarget::Screen, 4010));
  out.observe(true, 720, Banner::Yellow, true, Sound::AlertRaised, 4020);
  out.observe(true, 720, Banner::Yellow, true, Sound::NearBallistic, 4030);
  out.update(7010);
  TEST_ASSERT_EQUAL_INT(int(Sound::AlertRaised), int(out.active_sound()));
  // A muted alert neither plays nor waits, so it leaves a waiting target sound alone.
  out.update(9000);
  out.gateway_advanced();
  OutputSettings settings;
  settings.day.sound_mask = 8;
  out.configure(settings, 9000);
  TEST_ASSERT_TRUE(out.preview(OutputProfile{}, PreviewTarget::Screen, 9010));
  out.observe(true, 720, Banner::None, true, Sound::NearDrone, 9020);
  out.observe(true, 720, Banner::Red, true, Sound::AlertRaised, 9030);
  out.update(12010);
  TEST_ASSERT_EQUAL_INT(int(Sound::NearDrone), int(out.active_sound()));
}
int main() {
  UNITY_BEGIN();
  RUN_TEST(test_target_previews_play_each_group_pattern);
  RUN_TEST(test_target_sounds_yield_to_alerts_and_to_more_dangerous_targets);
  RUN_TEST(test_a_target_waiting_for_a_preview_never_displaces_a_waiting_alert);
  RUN_TEST(test_automatic_sound_stops_when_live_state_invalidates_it);
  RUN_TEST(test_profiles_apply_at_boundaries_and_stop_automatic_sound);
  RUN_TEST(test_preview_finishes_and_replays_only_latest_permitted_live_event);
  RUN_TEST(test_led_preview_fades_into_its_start_colour_replaces_and_fades_back);
  RUN_TEST(test_muted_new_event_and_settings_save_do_not_resurrect_old_alerts);
  RUN_TEST(test_animations_and_sound_deadlines_survive_wrap_and_late_updates);
  RUN_TEST(test_sound_switch_mutes_live_sounds_and_volume_follows_profile_or_preview);
  return UNITY_END();
}
