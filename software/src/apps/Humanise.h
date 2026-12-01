// Copyright (c) 2026, Ed
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

/*
 * Humanise - 4-channel trigger humaniser (swing + human feel)
 *
 * Trigger inputs 1-4 -> outputs A-D, each with its own:
 *   Sw   Swing 50% (straight) .. 75% (hard). 66% = triplet feel.
 *        The grid is learned from the shortest recent gap between incoming
 *        hits, so gaps in a pattern keep the on/off-beat count right.
 *        2 seconds of silence resets the channel to a down-beat.
 *   Hum  Random timing drift 0..30 ms (always late - can't play early).
 *   Lag  Fixed lay-back 0..30 ms.
 *   Drp  Chance 0..50% of skipping an off-beat hit.
 *
 * CV inputs 1-4 are freely assignable (CV page):
 *   Param  Off / Swing / Drift / Lag / Drop
 *   Dest   A, B, C, D, AB, CD or All channels
 *   Depth  -100..+100%  (5V x 100% = the parameter's full range)
 *   Several CVs may hit the same parameter; they add up.
 *
 * Controls:
 *   Left encoder   move cursor        Right encoder  change value
 *   Up / Down      switch page        Right button   reset value to 0
 *
 * Integer maths only, so it is light enough for the Teensy 3.2.
 */

#include "../HSApplication.h"

OC_APP_CLASS(AppHumanise, TWOCCS("HU"), "Humanise", "Humaniser"),
  public HSApplication {
public:
  OC_APP_INTERFACE_DECLARE(AppHumanise, 4 * 4 + 4 * 3);

  static constexpr int CHANNELS = 4;
  enum Param : uint8_t { SWING, DRIFT, LAG, DROP, PARAM_COUNT };
  enum Dest : uint8_t { D_A, D_B, D_C, D_D, D_AB, D_CD, D_ALL, DEST_COUNT };
  enum Page : uint8_t { PAGE_CH, PAGE_CV };

  static constexpr int QUEUE_LEN = 4;
  static constexpr uint32_t TIMEOUT_TICKS = HEMISPHERE_CLOCK_TICKS * 2000; // 2s

  struct CVAssign {
    int8_t param;  // 0 = off, 1..4 = SWING+1 .. DROP+1
    int8_t dest;   // Dest
    int8_t depth;  // -100..100 %
  };

  void Start() {
    for (int ch = 0; ch < CHANNELS; ++ch) {
      for (int p = 0; p < PARAM_COUNT; ++p) param[ch][p] = 0;
      ResetChannel(ch);
    }
    for (int i = 0; i < 4; ++i) cv[i] = {0, D_ALL, 100};
    page = PAGE_CH;
    cursor = 0;
  }

  void Resume() { }

  void Controller() {
    const uint32_t now = HS::get_tick();
    ApplyModulation();

    for (int ch = 0; ch < CHANNELS; ++ch) {
      if (Clock(ch)) OnTrigger(ch, now);

      for (int i = 0; i < queued[ch];) {
        if ((int32_t)(now - due[ch][i]) >= 0) {
          Fire(ch, now);
          due[ch][i] = due[ch][--queued[ch]];
        } else {
          ++i;
        }
      }
    }
  }

  void View() const {
    gfxHeader("Humanise");
    gfxPrint(page == PAGE_CH ? 92 : 98, 1, page == PAGE_CH ? "Chans" : "CV");
    if (page == PAGE_CH) DrawChannels();
    else DrawCV();
  }

  // --- controls ---
  void MoveCursor(int dir) {
    const int max = (page == PAGE_CH) ? CHANNELS * PARAM_COUNT - 1 : 4 * 3 - 1;
    cursor = constrain(cursor + dir, 0, max);
  }

  void ChangeValue(int dir) {
    if (page == PAGE_CH) {
      const int p = cursor / CHANNELS, ch = cursor % CHANNELS;
      param[ch][p] = constrain(param[ch][p] + dir, 0, MaxOf(p));
    } else {
      CVAssign &a = cv[cursor / 3];
      switch (cursor % 3) {
        case 0: a.param = constrain(a.param + dir, 0, PARAM_COUNT); break;
        case 1: a.dest  = constrain(a.dest + dir, 0, DEST_COUNT - 1); break;
        case 2: a.depth = constrain(a.depth + dir * 5, -100, 100); break;
      }
    }
  }

  void ResetValue() {
    if (page == PAGE_CH) {
      param[cursor % CHANNELS][cursor / CHANNELS] = 0;
    } else {
      CVAssign &a = cv[cursor / 3];
      switch (cursor % 3) {
        case 0: a.param = 0; break;
        case 1: a.dest = D_ALL; break;
        case 2: a.depth = 100; break;
      }
    }
  }

  void SwitchPage() {
    page = (page == PAGE_CH) ? PAGE_CV : PAGE_CH;
    cursor = 0;
  }

  // --- storage ---
  void Save(util::StreamBufferWriter &s) const {
    for (int ch = 0; ch < CHANNELS; ++ch)
      for (int p = 0; p < PARAM_COUNT; ++p) s.Write(param[ch][p]);
    for (int i = 0; i < 4; ++i) {
      s.Write(cv[i].param); s.Write(cv[i].dest); s.Write(cv[i].depth);
    }
  }
  void Restore(util::StreamBufferReader &s) {
    for (int ch = 0; ch < CHANNELS; ++ch)
      for (int p = 0; p < PARAM_COUNT; ++p)
        param[ch][p] = constrain(s.Read<int8_t>(), 0, MaxOf(p));
    for (int i = 0; i < 4; ++i) {
      cv[i].param = constrain(s.Read<int8_t>(), 0, PARAM_COUNT);
      cv[i].dest  = constrain(s.Read<int8_t>(), 0, DEST_COUNT - 1);
      cv[i].depth = constrain(s.Read<int8_t>(), -100, 100);
    }
  }

private:
  int8_t param[CHANNELS][PARAM_COUNT]; // user settings
  int16_t live[CHANNELS][PARAM_COUNT]; // after CV modulation
  CVAssign cv[4];
  Page page;
  int cursor;

  // timing state
  uint32_t last_in[CHANNELS];
  uint32_t period[CHANNELS];
  bool offbeat[CHANNELS];
  uint32_t last_fire[CHANNELS];
  uint32_t due[CHANNELS][QUEUE_LEN];
  int queued[CHANNELS];

  static int MaxOf(int p) {
    static const int8_t maxes[PARAM_COUNT] = {25, 30, 30, 50};
    return maxes[p];
  }

  static bool DestHas(int dest, int ch) {
    switch (dest) {
      case D_AB:  return ch < 2;
      case D_CD:  return ch >= 2;
      case D_ALL: return true;
      default:    return dest == ch;
    }
  }

  void ApplyModulation() {
    for (int ch = 0; ch < CHANNELS; ++ch)
      for (int p = 0; p < PARAM_COUNT; ++p) live[ch][p] = param[ch][p];

    for (int i = 0; i < 4; ++i) {
      if (cv[i].param == 0 || cv[i].depth == 0) continue;
      const int p = cv[i].param - 1;
      // 5V x 100% depth = full range of the parameter
      const int32_t num = (int32_t)DetentedIn(i) * cv[i].depth * MaxOf(p);
      const int32_t den = HSAPPLICATION_5V * 100;
      const int32_t delta = (num + (num < 0 ? -den : den) / 2) / den; // rounded
      for (int ch = 0; ch < CHANNELS; ++ch)
        if (DestHas(cv[i].dest, ch)) live[ch][p] += delta;
    }

    for (int ch = 0; ch < CHANNELS; ++ch)
      for (int p = 0; p < PARAM_COUNT; ++p)
        live[ch][p] = constrain(live[ch][p], 0, MaxOf(p));
  }

  void ResetChannel(int ch) {
    last_in[ch] = 0;
    period[ch] = 0;
    offbeat[ch] = 1;
    queued[ch] = 0;
    last_fire[ch] = 0;
  }

  void Fire(int ch, uint32_t now) {
    ClockOut(ch, HEMISPHERE_CLOCK_TICKS * HS::trig_length);
    last_fire[ch] = now;
  }

  void OnTrigger(int ch, uint32_t now) {
    // where does this hit sit on the grid?
    const uint32_t iv = now - last_in[ch];
    if (last_in[ch] == 0 || iv > TIMEOUT_TICKS) {
      period[ch] = 0;
      offbeat[ch] = 0;
    } else if (period[ch] == 0) {
      period[ch] = iv;
      offbeat[ch] = !offbeat[ch];
    } else {
      if (iv * 4 < period[ch] * 3) period[ch] = iv; // finer grid than we thought
      uint32_t steps = (iv + period[ch] / 2) / period[ch];
      if (steps == 0) steps = 1;
      if (steps == 1) period[ch] = (period[ch] * 3 + iv) / 4; // follow tempo drift
      if (steps & 1) offbeat[ch] = !offbeat[ch];
    }
    last_in[ch] = now;

    const int16_t *v = live[ch];

    // random drops on off-beats only, keeps the groove anchored
    if (offbeat[ch] && v[DROP] > 0 && random(100) < v[DROP]) return;

    uint32_t delay = 0;
    if (offbeat[ch] && period[ch]) delay += (period[ch] * 2 * v[SWING]) / 100;
    delay += v[LAG] * HEMISPHERE_CLOCK_TICKS;
    if (v[DRIFT] > 0) delay += random(v[DRIFT] * HEMISPHERE_CLOCK_TICKS + 1);

    if (delay == 0) Fire(ch, now);
    else if (queued[ch] < QUEUE_LEN) due[ch][queued[ch]++] = now + delay;
  }

  // --- drawing ---
  void DrawChannels() const {
    static const char *const labels[PARAM_COUNT] = {"Sw", "Hum", "Lag", "Drp"};
    for (int ch = 0; ch < CHANNELS; ++ch) {
      static const char *const names[CHANNELS] = {"A", "B", "C", "D"};
      gfxPrint(36 + ch * 24, 12, names[ch]);
    }
    for (int p = 0; p < PARAM_COUNT; ++p) {
      const int y = 22 + p * 9;
      gfxPrint(1, y, labels[p]);
      for (int ch = 0; ch < CHANNELS; ++ch) {
        const int x = 30 + ch * 24;
        const int val = (p == SWING) ? 50 + live[ch][p] : live[ch][p];
        gfxPrint(x + (val < 10 ? 6 : 0), y, val);
        if (live[ch][p] != param[ch][p]) gfxPixel(x + 13, y); // CV is moving it
        if (cursor == p * CHANNELS + ch) gfxInvert(x - 1, y - 1, 15, 9);
      }
    }
    // activity
    const uint32_t now = HS::get_tick();
    for (int ch = 0; ch < CHANNELS; ++ch) {
      const int x = 33 + ch * 24;
      if (now - last_fire[ch] < HEMISPHERE_CLOCK_TICKS * 60) gfxRect(x, 59, 8, 4);
      else gfxFrame(x, 59, 8, 4);
    }
  }

  void DrawCV() const {
    static const char *const pnames[PARAM_COUNT + 1] = {"Off", "Swing", "Drift", "Lag", "Drop"};
    static const char *const dnames[DEST_COUNT] = {"A", "B", "C", "D", "AB", "CD", "All"};
    static const char *const cvnames[4] = {"CV1", "CV2", "CV3", "CV4"};
    for (int i = 0; i < 4; ++i) {
      const int y = 15 + i * 12;
      gfxPrint(1, y, cvnames[i]);
      gfxPrint(26, y, pnames[cv[i].param]);
      if (cv[i].param) {
        gfxPrint(64, y, dnames[cv[i].dest]);
        int d = cv[i].depth;
        gfxPrint(d < 0 ? 88 : 94, y, d < 0 ? "-" : "+");
        if (d < 0) d = -d;
        gfxPrint(100 + (d < 100 ? 6 : 0) + (d < 10 ? 6 : 0), y, d);
        gfxPrint("%");
      }
      // cursor
      static const uint8_t cx[3] = {25, 63, 87};
      static const uint8_t cw[3] = {32, 20, 40};
      if (cursor / 3 == i) {
        const int f = cursor % 3;
        if (f == 0 || cv[i].param) gfxInvert(cx[f], y - 1, cw[f], 9);
      }
    }
  }
};

// ---------------- app glue ----------------

FLASHMEM void AppHumanise::Init() { BaseStart(); }

size_t AppHumanise::SaveAppData(util::StreamBufferWriter &stream_buffer) const {
  Save(stream_buffer);
  return stream_buffer.written();
}

size_t AppHumanise::RestoreAppData(util::StreamBufferReader &stream_buffer) {
  Restore(stream_buffer);
  return stream_buffer.read();
}

void AppHumanise::Process(OC::IOFrame *ioframe) { BaseController(ioframe); }

void AppHumanise::HandleAppEvent(OC::AppEvent event) {
  if (event == OC::APP_EVENT_RESUME) Resume();
}

void AppHumanise::Loop() { }

void AppHumanise::GetIOConfig(OC::IOConfig &ioconfig) const {
  ioconfig.digital_inputs[0].set("Trig A");
  ioconfig.digital_inputs[1].set("Trig B");
  ioconfig.digital_inputs[2].set("Trig C");
  ioconfig.digital_inputs[3].set("Trig D");
  ioconfig.outputs[0].set("Trig A", OC::OUTPUT_MODE_UNI);
  ioconfig.outputs[1].set("Trig B", OC::OUTPUT_MODE_UNI);
  ioconfig.outputs[2].set("Trig C", OC::OUTPUT_MODE_UNI);
  ioconfig.outputs[3].set("Trig D", OC::OUTPUT_MODE_UNI);
}

void AppHumanise::DrawDebugInfo() const { }

FLASHMEM void AppHumanise::DrawMenu() const { BaseView(); }

FLASHMEM void AppHumanise::DrawScreensaver() const { BaseScreensaver(); }

FLASHMEM void AppHumanise::HandleButtonEvent(const UI::Event &event) {
  if (event.type != UI::EVENT_BUTTON_PRESS) return;
  switch (event.control) {
    case OC::CONTROL_BUTTON_UP:
    case OC::CONTROL_BUTTON_DOWN: SwitchPage(); break;
    case OC::CONTROL_BUTTON_R:    ResetValue(); break;
    default: break;
  }
}

FLASHMEM void AppHumanise::HandleEncoderEvent(const UI::Event &event) {
  if (event.control == OC::CONTROL_ENCODER_L) MoveCursor(event.value);
  if (event.control == OC::CONTROL_ENCODER_R) ChangeValue(event.value);
}
