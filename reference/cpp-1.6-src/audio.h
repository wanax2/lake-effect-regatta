// Procedural audio: wind, water and luffing noise beds plus horn/blip one-shots (waveOut on Windows)
#pragma once
namespace lfx {
namespace Audio {
void start();
void stop();
void setBeds(float wind, float windFreq, float water, float flap);  // gains 0..1, wind band centre in Hz
void horn(bool longBlast);
void blip(float freq, float dur = 0.12f, int wave = 0, float vol = 0.15f);  // wave: 0 sine, 1 square, 2 triangle
void setMaster(float v);
// richer beds: bow wash (gain, band centre Hz) and rigging whistle (gain, pitch Hz)
void setBeds2(float wash, float washFreq, float rig, float rigFreq);
void slap(float strength);   // hull slapping into a wave (0..1)
// weather
void setRain(float rate);                    // 0..1 rain hiss and patter
void thunder(float vol, float delaySec);     // rumble (plus a crack when close) after the lightning's travel time
void fogHorn();                              // a distant prolonged blast
void ratchet(float rate);    // winch / ratchet-block clicks per second while trimming (0 = off)
}  // namespace Audio
}  // namespace lfx
