#pragma once
#include <stdint.h>
#include "eink_layout.h"

namespace eink {

constexpr Profile kPanelProfile = Profile::Mono;
constexpr bool kMono = true;
inline UpdateOpts panelOpts() {
  UpdateOpts o;
  o.fullEverySec = kMonoFullEverySec;
  o.maxPartials = kMonoMaxPartials;
  o.needRetained = true;
  return o;
}

enum RenderFlags : uint32_t {
  kRenderDefault = 0,
  kRenderKeepPowered = 1u << 0,
  kRenderQuietLog = 1u << 1,
};

void setBusyHook(void (*hook)());
bool begin();
void render(const mc::ScreenModel& m, uint32_t flags = kRenderDefault);

struct DrawInfo {
  bool partial = false;
  bool nothing = false;
  const char* region = "full";
  const char* why = "";
  Rect win;
  uint32_t ms = 0;
};
DrawInfo update(const mc::ScreenModel& m, Ledger& ledger, const UpdateOpts& opts, uint32_t flags = kRenderDefault);

struct DeepTimes { uint32_t initMs = 0, writeMs = 0, refreshMs = 0, sleepMs = 0, rasterMs = 0; };
DrawInfo updateAfterDeepSleep(const mc::ScreenModel& m, const mc::ScreenModel& previous, Ledger& ledger,
                              const UpdateOpts& opts, bool rebase, DeepTimes* t = nullptr);
void powerDown(Ledger& ledger);
void renderWifiSetup(const WifiSetupView& v, uint32_t flags = kRenderDefault);
void renderClockSettings(const ClockSettingsView& v, uint32_t flags = kRenderDefault);

}  // namespace eink
