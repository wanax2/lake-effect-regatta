#include "audio.h"
#include <cmath>
#include <mutex>
#include <vector>
#include <atomic>
#include <cstdint>
#include <algorithm>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

namespace lfx {
namespace Audio {
namespace {
constexpr int SR = 22050, BUF = 1024, NBUF = 4;
std::mutex mu;
struct Voice { float freq, dur, vol, t = 0; int wave; bool horn = false; int kind = 0; };  // kind: 0 tone/horn, 2 slap
std::vector<Voice> voices;
float tWind = 0, tWindF = 700, tWater = 0, tFlap = 0, master = 0.6f;
float gWind = 0, gWindF = 700, gWater = 0, gFlap = 0;
float tWash = 0, tWashF = 600, tRig = 0, tRigF = 900, gWash = 0, gWashF = 600, gRig = 0, gRigF = 900, ratchetRate = 0, ratchetPh = 0, clickT = 1;
float tRain = 0, gRain = 0, thLp = 0, thLp2 = 0;
uint32_t rng = 12345;
float brown = 0;
// state-variable filters
struct SVF { float lp = 0, bp = 0; float step(float x, float f, float q) { float F = 2 * std::sin(3.14159f * f / SR); float hp = x - lp - q * bp; bp += F * hp; lp += F * bp; return bp; } };
SVF fRain, fPat, fWind, fFlap, fWash, fRig, fSlap, fClick; float snapEnv = 0, snapT = 0; float lpWater = 0, lpWater2 = 0; double tAbs = 0;
std::atomic<bool> running{false};

void synth(int16_t* out, int n) {
  std::lock_guard<std::mutex> lk(mu);
  for (int i = 0; i < n; i++) {
    tAbs += 1.0 / SR;
    float k = 1.0f / (SR * 0.25f);
    gWind += (tWind - gWind) * k; gWindF += (tWindF - gWindF) * k; gWater += (tWater - gWater) * k; gFlap += (tFlap - gFlap) * (1.0f / (SR * 0.05f));
    rng = rng * 1664525u + 1013904223u; float w = (rng >> 8) / 8388608.0f - 1.0f;
    brown = (brown + 0.02f * w) / 1.02f; float bn = brown * 3.5f;
    float s = 0;
    s += fWind.step(w * 0.6f + bn, gWindF, 1.4f) * gWind * 0.9f;
    lpWater += (bn - lpWater) * 0.11f; lpWater2 += (lpWater - lpWater2) * 0.11f; s += lpWater2 * gWater * 2.2f;
    gWash += (tWash - gWash) * k; gWashF += (tWashF - gWashF) * k; gRig += (tRig - gRig) * k; gRigF += (tRigF - gRigF) * k;
    // flogging sail: irregular cracks (5..11 per second) of broadband noise on top of a flutter
    snapT -= 1.0f / SR; if (snapT <= 0) { rng = rng * 1664525u + 1013904223u; snapT = 0.09f + (rng >> 8) / 16777216.0f * 0.12f; snapEnv = 1; }
    snapEnv *= 0.9985f;
    float flapMod = 0.35f + 0.4f * (float)std::pow(std::sin(tAbs * 40.0), 2.0) + snapEnv * 0.9f;
    s += (fFlap.step(w, 900, 0.7f) * 0.8f + w * snapEnv * 0.25f) * gFlap * flapMod;
    // bow wash: band-passed noise that swells as waves pass
    float washMod = 0.7f + 0.3f * (float)std::sin(tAbs * 1.7) * (float)std::sin(tAbs * 0.63 + 1.0);
    s += fWash.step(w, gWashF, 1.1f) * gWash * washMod * 1.1f;
    // rigging whistle: narrow band noise, wavering with the gusts
    s += fRig.step(w, gRigF * (1.0f + 0.03f * (float)std::sin(tAbs * 3.1)), 0.06f) * gRig * 0.35f;
    // rain: a broad hiss plus a lower patter on the water and deck
    gRain += (tRain - gRain) * k;
    if (gRain > 0.003f) { float pat = 0.6f + 0.4f * (float)std::sin(tAbs * 9.0) * (float)std::sin(tAbs * 2.3 + 0.7); s += (fRain.step(w, 5200, 1.6f) * 0.22f + fPat.step(w, 1400, 1.2f) * 0.16f * pat) * gRain; }
    // ratchet / winch clicks
    if (ratchetRate > 0) { ratchetPh += ratchetRate / SR; if (ratchetPh >= 1) { ratchetPh -= 1; clickT = 0; } }
    if (clickT < 0.012f) { float e = 1 - clickT / 0.012f; s += fClick.step(w, 3200, 0.5f) * e * e * 0.5f + std::sin(clickT * 2400 * 6.2831853f) * e * 0.06f; clickT += 1.0f / SR; }
    for (auto& v : voices) {
      if (v.t >= v.dur + 0.1f) continue;
      if (v.t < 0) { v.t += 1.0f / SR; continue; }   // delayed (thunder travelling from the flash)
      if (v.kind == 3) {  // thunder: low rumble that rolls on for seconds, with a sharp crack first when the strike is close
        float e = std::exp(-v.t / (v.dur * 0.35f)) * (0.55f + 0.45f * (float)std::sin(v.t * 5.3f + 1.0f) * (float)std::sin(v.t * 1.9f));
        thLp += (w - thLp) * 0.012f; thLp2 += (thLp - thLp2) * 0.03f;
        float crack = v.freq > 0.5f && v.t < 0.25f ? w * (1 - v.t / 0.25f) * 0.5f : 0.0f;
        s += (thLp2 * 9.0f * std::fabs(e) + crack) * v.vol * (v.t < 0.05f ? v.t / 0.05f : 1.0f); v.t += 1.0f / SR; continue; }
      if (v.kind == 4) {  // fog signal: a low two-tone diaphone, far off
        float e = v.t < 0.15f ? v.t / 0.15f : v.t < v.dur ? 1.0f : std::max(0.0f, 1 - (v.t - v.dur) / 0.1f);
        float f0 = v.t < v.dur * 0.75f ? 118.0f : 92.0f; float p1 = std::fmod(v.t * f0, 1.0f);
        s += ((2 * p1 - 1) * 0.5f + std::sin(v.t * f0 * 2 * 6.2831853f) * 0.3f) * e * v.vol; v.t += 1.0f / SR; continue; }
      float env;
      if (v.horn) env = v.t < 0.04f ? v.t / 0.04f : v.t < v.dur ? 1.0f : std::max(0.0f, 1 - (v.t - v.dur) / 0.1f);
      else env = std::exp(-v.t / std::max(0.01f, v.dur) * 6.9f);
      float y;
      if (v.kind == 2) { float e2 = std::exp(-v.t / 0.11f); y = (fSlap.step(w, 160, 0.9f) * 1.6f + std::sin(v.t * 75 * 6.2831853f) * 0.6f) * e2 / std::max(0.05f, env); }
      else if (v.horn) { float p1 = std::fmod(v.t * 233.0f, 1.0f), p2 = std::fmod(v.t * 349.0f, 1.0f); y = (2 * p1 - 1) * 0.6f + (p2 < 0.5f ? 0.4f : -0.4f); y *= 0.55f; }
      else { float p = std::fmod(v.t * v.freq, 1.0f); y = v.wave == 1 ? (p < 0.5f ? 1.f : -1.f) : v.wave == 2 ? 4 * std::fabs(p - 0.5f) - 1 : std::sin(p * 6.2831853f); }
      s += y * env * v.vol;
      v.t += 1.0f / SR;
    }
    s *= master;
    s = std::tanh(s);
    out[i] = (int16_t)(s * 30000);
  }
  voices.erase(std::remove_if(voices.begin(), voices.end(), [](const Voice& v) { return v.t >= v.dur + 0.1f; }), voices.end());
}

#ifdef _WIN32
HWAVEOUT hwo = nullptr; WAVEHDR hdr[NBUF]; int16_t bufs[NBUF][BUF]; HANDLE thread = nullptr;
DWORD WINAPI loop(LPVOID) {
  while (running) {
    bool any = false;
    for (int b = 0; b < NBUF; b++) if (hdr[b].dwFlags & WHDR_DONE) { synth(bufs[b], BUF); waveOutWrite(hwo, &hdr[b], sizeof(WAVEHDR)); any = true; }
    if (!any) Sleep(4);
  }
  return 0;
}
#endif
}  // namespace

void start() {
#ifdef _WIN32
  if (running) return;
  WAVEFORMATEX f{}; f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = 1; f.nSamplesPerSec = SR; f.wBitsPerSample = 16; f.nBlockAlign = 2; f.nAvgBytesPerSec = SR * 2;
  if (waveOutOpen(&hwo, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) { hwo = nullptr; return; }
  for (int b = 0; b < NBUF; b++) {
    hdr[b] = WAVEHDR{}; hdr[b].lpData = (LPSTR)bufs[b]; hdr[b].dwBufferLength = BUF * 2;
    waveOutPrepareHeader(hwo, &hdr[b], sizeof(WAVEHDR)); synth(bufs[b], BUF); waveOutWrite(hwo, &hdr[b], sizeof(WAVEHDR));
  }
  running = true; thread = CreateThread(nullptr, 0, loop, nullptr, 0, nullptr);
#endif
}
void stop() {
#ifdef _WIN32
  if (!running) return;
  running = false; WaitForSingleObject(thread, 500); CloseHandle(thread);
  waveOutReset(hwo); for (int b = 0; b < NBUF; b++) waveOutUnprepareHeader(hwo, &hdr[b], sizeof(WAVEHDR)); waveOutClose(hwo); hwo = nullptr;
#endif
}
void setBeds(float wind, float windFreq, float water, float flap) { std::lock_guard<std::mutex> lk(mu); tWind = wind; tWindF = windFreq; tWater = water; tFlap = flap; }
void horn(bool longBlast) { std::lock_guard<std::mutex> lk(mu); Voice v{0, longBlast ? 1.6f : 0.7f, 0.5f, 0, 0}; v.horn = true; voices.push_back(v); }
void blip(float freq, float dur, int wave, float vol) { std::lock_guard<std::mutex> lk(mu); voices.push_back(Voice{freq, dur, vol, 0, wave}); }
void setBeds2(float wash, float washFreq, float rig, float rigFreq) { std::lock_guard<std::mutex> lk(mu); tWash = wash; tWashF = washFreq; tRig = rig; tRigF = rigFreq; }
void slap(float st) { std::lock_guard<std::mutex> lk(mu); if (voices.size() > 24) return; Voice v{0, 0.3f, std::min(1.0f, st) * 0.5f, 0, 0}; v.kind = 2; voices.push_back(v); }
void ratchet(float rate) { std::lock_guard<std::mutex> lk(mu); ratchetRate = std::max(0.0f, std::min(60.0f, rate)); }
void setRain(float r) { std::lock_guard<std::mutex> lk(mu); tRain = std::max(0.0f, std::min(1.0f, r)); }
void thunder(float vol, float delay) { std::lock_guard<std::mutex> lk(mu); if (voices.size() > 24) return; Voice v{vol > 0.8f ? 1.0f : 0.0f, 3.0f + 3.5f * (1 - std::min(1.0f, vol)) + 1.5f, std::min(1.0f, vol) * 0.9f, -std::max(0.0f, std::min(60.0f, delay)), 0}; v.kind = 3; voices.push_back(v); }
void fogHorn() { std::lock_guard<std::mutex> lk(mu); if (voices.size() > 24) return; Voice v{0, 2.4f, 0.10f, 0, 0}; v.kind = 4; voices.push_back(v); }
void setMaster(float v) { std::lock_guard<std::mutex> lk(mu); master = v; }
}  // namespace Audio
}  // namespace lfx
