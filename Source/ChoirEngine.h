// ChoirEngine.h - "один голос -> хор" DSP, без зависимостей от JUCE.
//
// Схема:
//   моно-вход -> общий буфер задержки
//   4 группы (Sopranos, Altos, Tenors, Basses) x до 8 голосов
//     каждый голос = своя задержка (разброс по времени) + дрейф + вибрато
//                    (+ питч-шифтер, если выбрана гармонизация)
//     голоса группы раскладываются по панораме вокруг центра группы
//   положение группы на сцене (x: лево-право, y: ближе-дальше) управляет:
//     панорамой, громкостью, "воздухом" (фильтр), предзадержкой и долей реверберации
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace choir
{
constexpr int kGroups = 4;
constexpr int kMaxVoices = 8;
constexpr float kPi = 3.14159265358979f;

struct Params
{
    struct Group
    {
        float x = 0.0f;      // -1 (лево) .. +1 (право)
        float y = 0.5f;      // 0 (рядом со слушателем) .. 1 (в глубине зала)
        float level = 1.0f;  // линейный множитель
    };

    std::array<Group, kGroups> group;
    int voices = 6;           // голосов в каждой группе, 1..8
    float spread = 0.5f;      // разброс по времени и "живой" дрейф высоты, 0..1
    float vibrato = 0.4f;     // 0..1
    int harmony = 0;          // 0 унисон, 1 октавы, 2 квинты, 3 мажор, 4 минор
    float reverbMix = 0.35f;  // 0..1
    float reverbSize = 0.75f; // 0..1
    float variety = 0.7f;     // 0..1 - насколько разные голоса: высота, тембр
    float harmonyMix = 0.35f; // 0..1 - доля гармонизированных голосов
    float micX = 0.0f, micY = 0.0f;       // микрофон на сцене
    float leadX = 0.0f, leadY = 0.12f;    // главный певец на сцене
    bool leadOn = true, choirOn = true;
};

// Биквадратный фильтр (формулы Audio EQ Cookbook).
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    inline float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void set (float nb0, float nb1, float nb2, float a0, float na1, float na2)
    {
        b0 = nb0 / a0; b1 = nb1 / a0; b2 = nb2 / a0; a1 = na1 / a0; a2 = na2 / a0;
    }
    void peaking (float sr, float f, float q, float dB)
    {
        const float A = std::pow (10.0f, dB / 40.0f), w = 2 * kPi * std::min (f, 0.45f * sr) / sr, al = std::sin (w) / (2 * q), c = std::cos (w);
        set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void highShelf (float sr, float f, float dB)
    {
        const float A = std::pow (10.0f, dB / 40.0f), w = 2 * kPi * std::min (f, 0.45f * sr) / sr, c = std::cos (w), s = std::sin (w);
        const float al = s / 2 * std::sqrt (2.0f), t = 2 * std::sqrt (A) * al;
        set (A * ((A + 1) + (A - 1) * c + t), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - t),
             (A + 1) - (A - 1) * c + t, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - t);
    }
    void lowShelf (float sr, float f, float dB)
    {
        const float A = std::pow (10.0f, dB / 40.0f), w = 2 * kPi * std::min (f, 0.45f * sr) / sr, c = std::cos (w), s = std::sin (w);
        const float al = s / 2 * std::sqrt (2.0f), t = 2 * std::sqrt (A) * al;
        set (A * ((A + 1) - (A - 1) * c + t), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - t),
             (A + 1) + (A - 1) * c + t, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - t);
    }
    void highPass (float sr, float f, float q)
    {
        const float w = 2 * kPi * std::min (f, 0.45f * sr) / sr, al = std::sin (w) / (2 * q), c = std::cos (w);
        set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void lowPass (float sr, float f, float q)
    {
        const float w = 2 * kPi * std::min (f, 0.45f * sr) / sr, al = std::sin (w) / (2 * q), c = std::cos (w);
        set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
};

// ---------------------------------------------------------------------------
struct Rng
{
    uint32_t s = 0x9E3779B9u;
    explicit Rng (uint32_t seed = 1) : s (seed * 2654435761u + 12345u) {}
    float next01()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return (float) (s & 0xFFFFFFu) / 16777216.0f;
    }
};

// Кольцевой буфер с кубической (Hermite) интерполяцией.
struct DelayLine
{
    std::vector<float> buf;
    int mask = 0;
    int w = 0;

    void init (int sizePow2)
    {
        buf.assign ((size_t) sizePow2, 0.0f);
        mask = sizePow2 - 1;
        w = 0;
    }
    void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }
    inline void push (float x)
    {
        buf[(size_t) w] = x;
        w = (w + 1) & mask;
    }
    // d - задержка в отсчётах (>= 3), d=1 -> последний записанный отсчёт
    inline float read (float d) const
    {
        const float pos = (float) w - d;
        const float fl = std::floor (pos);
        const float f = pos - fl;
        const int i = (int) fl;
        const float ym1 = buf[(size_t) ((i - 1) & mask)];
        const float y0 = buf[(size_t) (i & mask)];
        const float y1 = buf[(size_t) ((i + 1) & mask)];
        const float y2 = buf[(size_t) ((i + 2) & mask)];
        const float c1 = 0.5f * (y1 - ym1);
        const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
        const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
        return ((c3 * f + c2) * f + c1) * f + y0;
    }
};

// Реверберация в стиле Freeverb, стерео-вход (сохраняем картину сцены).
class Reverb
{
public:
    void prepare (double sr)
    {
        const float sc = (float) (sr / 44100.0);
        static const int combT[8] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
        static const int apT[4] = { 556, 441, 341, 225 };
        const int spread = (int) (23 * sc);
        for (int c = 0; c < 8; ++c)
        {
            combL[c].b.assign ((size_t) (combT[c] * sc), 0.0f);
            combR[c].b.assign ((size_t) (combT[c] * sc) + (size_t) spread, 0.0f);
            combL[c].i = combR[c].i = 0;
            combL[c].store = combR[c].store = 0.0f;
        }
        for (int a = 0; a < 4; ++a)
        {
            apL[a].b.assign ((size_t) (apT[a] * sc), 0.0f);
            apR[a].b.assign ((size_t) (apT[a] * sc) + (size_t) spread, 0.0f);
            apL[a].i = apR[a].i = 0;
        }
        hpL = hpR = 0.0f;
        hpCoef = 1.0f - std::exp (-2.0f * kPi * 160.0f / (float) sr);
    }

    void setSize (float size01)
    {
        fb = 0.70f + 0.28f * std::clamp (size01, 0.0f, 1.0f);
        damp = 0.45f - 0.25f * std::clamp (size01, 0.0f, 1.0f); // длинный зал - светлее
    }

    inline void process (float inL, float inR, float& outL, float& outR)
    {
        // убираем низ из входа реверберации, чтобы не было "бубнежа"
        hpL += hpCoef * (inL - hpL);
        hpR += hpCoef * (inR - hpR);
        const float l = (inL - hpL) * 0.015f;
        const float r = (inR - hpR) * 0.015f;
        float oL = 0.0f, oR = 0.0f;
        for (int c = 0; c < 8; ++c)
        {
            oL += combL[c].process (l, fb, damp);
            oR += combR[c].process (r, fb, damp);
        }
        for (int a = 0; a < 4; ++a)
        {
            oL = apL[a].process (oL);
            oR = apR[a].process (oR);
        }
        outL = oL * 3.0f;
        outR = oR * 3.0f;
    }

private:
    struct Comb
    {
        std::vector<float> b;
        int i = 0;
        float store = 0.0f;
        inline float process (float in, float feedback, float d)
        {
            const float out = b[(size_t) i];
            store = out * (1.0f - d) + store * d;
            b[(size_t) i] = in + store * feedback;
            if (++i >= (int) b.size()) i = 0;
            return out;
        }
    };
    struct AllPass
    {
        std::vector<float> b;
        int i = 0;
        inline float process (float in)
        {
            const float bo = b[(size_t) i];
            const float out = -in + bo;
            b[(size_t) i] = in + bo * 0.5f;
            if (++i >= (int) b.size()) i = 0;
            return out;
        }
    };
    std::array<Comb, 8> combL, combR;
    std::array<AllPass, 4> apL, apR;
    float fb = 0.85f, damp = 0.3f;
    float hpL = 0.0f, hpR = 0.0f, hpCoef = 0.01f;
};

// ---------------------------------------------------------------------------
class ChoirEngine
{
public:
    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        delay.init (1 << 17);
        reverb.prepare (sampleRate);
        leadReverb.prepare (sampleRate);
        windowSamples = 0.05f * sr;

        static const float baseCut[kGroups] = { 9500.0f, 7500.0f, 6000.0f, 4500.0f };
        static const float hpF[kGroups] = { 230.0f, 160.0f, 110.0f, 60.0f };
        static const float shF[kGroups] = { 3800.0f, 3200.0f, 260.0f, 220.0f };
        static const float shG[kGroups] = { 3.0f, 1.5f, 2.5f, 3.5f };
        Rng rng (7);
        for (int g = 0; g < kGroups; ++g)
        {
            auto& G = groups[(size_t) g];
            G.baseCut = baseCut[g];
            G.pdL.init (1 << 15);
            G.pdR.init (1 << 15);
            for (int c = 0; c < 2; ++c)
            {
                G.hp[c] = Biquad();
                G.hp[c].highPass (sr, hpF[g], 0.6f);
                G.sh[c] = Biquad();
                if (g < 2) G.sh[c].highShelf (sr, shF[g], shG[g]);
                else G.sh[c].lowShelf (sr, shF[g], shG[g]);
            }
            // разные высоты хористов группы: равномерно по диапазону, но в случайном порядке
            float strat[kMaxVoices];
            for (int k = 0; k < kMaxVoices; ++k) strat[k] = ((float) k + 0.5f) / (float) kMaxVoices * 2.0f - 1.0f;
            for (int k = kMaxVoices - 1; k > 0; --k) std::swap (strat[k], strat[(int) (rng.next01() * (float) (k + 1)) % (k + 1)]);
            for (int k = 0; k < kMaxVoices; ++k)
            {
                Voice& v = voices[(size_t) (g * kMaxVoices + k)];
                v = Voice();
                v.panOff = std::fmod ((float) k * 0.6180339f + 0.31f * (float) g, 1.0f) * 2.0f - 1.0f;
                v.rndTime = rng.next01();
                v.jitter = std::pow (10.0f, (rng.next01() * 2.0f - 1.0f) * 3.0f / 20.0f);
                v.driftPhase = rng.next01();
                v.driftInc = (0.15f + 0.45f * rng.next01()) / sr;
                v.driftScale = 0.6f + 0.4f * rng.next01();
                v.vibPhase = rng.next01();
                v.vibInc = (4.6f + 1.9f * rng.next01()) / sr;
                v.vibScale = 0.6f + 0.4f * rng.next01();
                v.phase = rng.next01();
                v.phaseH = rng.next01();
                v.strat = strat[k];
                v.pvPhase = rng.next01();
                v.pvInc = (4.6f + 1.9f * rng.next01()) / sr;
                v.pvDepth = 0.5f + 0.9f * rng.next01();
                v.pwPhase = rng.next01();
                v.pwInc = (0.12f + 0.5f * rng.next01()) / sr;
                v.rg = rng.next01() * 2.0f - 1.0f;
                v.rg2 = rng.next01() * 2.0f - 1.0f;
                v.rt = rng.next01() * 2.0f - 1.0f;
                v.f1 = 900.0f + rng.next01() * 2600.0f;
                v.f2 = 280.0f + rng.next01() * 520.0f;
                v.f3 = 2500.0f + rng.next01() * 2500.0f;
            }
        }
        leadPd.init (1 << 15);
        reset();
        snap = true;
    }

    void reset()
    {
        delay.clear();
        for (auto& G : groups)
        {
            G.pdL.clear();
            G.pdR.clear();
            G.lpL = G.lpR = 0.0f;
            for (int c = 0; c < 2; ++c) { G.hp[c].z1 = G.hp[c].z2 = G.sh[c].z1 = G.sh[c].z2 = 0.0f; G.lp[c].z1 = G.lp[c].z2 = 0.0f; }
        }
        for (auto& v : voices)
        {
            v.gain = 0.0f;
            v.lpH = 0.0f;
            v.pk.z1 = v.pk.z2 = v.pk2.z1 = v.pk2.z2 = v.ts.z1 = v.ts.z2 = 0.0f;
        }
        leadPd.clear();
        leadSh = Biquad(); leadLp = Biquad();
        ctr = 0;
        snap = true;
    }

    void setParams (const Params& p) { target = p; }

    // in - моно-вход; outL/outR - хор; leadL/leadR - главный певец (с расстоянием до микрофона)
    void process (const float* in, float* outL, float* outR, float* leadL, float* leadR, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            if (ctr == 0)
            {
                controlTick();
                ctr = kCtl;
            }
            --ctr;

            delay.push (in[i]);

            float dirL = 0.0f, dirR = 0.0f, sendL = 0.0f, sendR = 0.0f;
            const bool useH = cur.harmony > 0 && cur.harmonyMix > 0.01f;

            for (int g = 0; g < kGroups; ++g)
            {
                Group& G = groups[(size_t) g];
                float accL = 0.0f, accR = 0.0f;

                for (int k = 0; k < kMaxVoices; ++k)
                {
                    Voice& v = voices[(size_t) (g * kMaxVoices + k)];
                    if (v.gain < 1.0e-5f && k >= cur.voices) continue;

                    v.driftPhase += v.driftInc;
                    if (v.driftPhase >= 1.0f) v.driftPhase -= 1.0f;
                    v.vibPhase += v.vibInc;
                    if (v.vibPhase >= 1.0f) v.vibPhase -= 1.0f;

                    const float d = v.baseDelay
                                    + v.driftAmp * std::sin (2.0f * kPi * v.driftPhase)
                                    + v.vibAmp * std::sin (2.0f * kPi * v.vibPhase);
                    // у каждого хориста своя высота (чуть выше/ниже), поэтому голоса действительно разные
                    float y = shiftRead (v.phase, v.ratioDry, d);
                    if (useH)
                    {
                        const float yh = shiftRead (v.phaseH, v.ratioHarm, d);
                        v.lpH += G.hLpCoef * (yh - v.lpH);
                        y += cur.harmonyMix * 1.1f * v.lpH;
                    }
                    // свой тембр
                    y = v.ts.process (v.pk2.process (v.pk.process (y)));
                    accL += y * v.gL;
                    accR += y * v.gR;
                }

                // характер группы: сопрано светлее и без баса, басы темнее и плотнее
                accL = G.sh[0].process (G.hp[0].process (accL));
                accR = G.sh[1].process (G.hp[1].process (accR));
                accL = G.lp[0].process (accL);
                accR = G.lp[1].process (accR);

                G.pdS += (G.pdTarget - G.pdS) * 0.0004f;
                G.pdL.push (accL);
                G.pdR.push (accR);
                const float pl = G.pdL.read (std::max (3.0f, G.pdS));
                const float pr = G.pdR.read (std::max (3.0f, G.pdS));

                lvlAcc[(size_t) g] += (pl * pl + pr * pr) * G.distGain * G.distGain;
                dirL += pl * G.distGain;
                dirR += pr * G.distGain;
                sendL += pl * G.send;
                sendR += pr * G.send;
            }

            float rl, rr;
            reverb.process (sendL, sendR, rl, rr);
            const float wet = cur.reverbMix * 1.6f;
            outL[i] = (dirL + rl * wet) * choirG;
            outR[i] = (dirR + rr * wet) * choirG;

            // главный певец: чем дальше от микрофона, тем тише, глуше, дальше и "зальнее"
            float ls = leadLp.process (leadSh.process (in[i]));
            leadPd.push (ls);
            const float lp = leadPd.read (std::max (3.0f, leadPdS)) * leadG;
            float lrl, lrr;
            leadReverb.process (lp * leadSend * leadPanL, lp * leadSend * leadPanR, lrl, lrr);
            leadL[i] = lp * leadPanL + lrl * wet;
            leadR[i] = lp * leadPanR + lrr * wet;
        }
        const float inv = 1.0f / (float) std::max (1, n);
        for (int g = 0; g < kGroups; ++g)
        {
            const float r = std::sqrt (lvlAcc[(size_t) g] * inv * 0.5f);
            lvlAcc[(size_t) g] = 0.0f;
            levelSm[(size_t) g] += (r - levelSm[(size_t) g]) * 0.3f;
            groupLevel[(size_t) g].store (levelSm[(size_t) g]);
        }
    }

    // уровни групп (для анимации сцены), читаются из потока интерфейса
    std::array<std::atomic<float>, kGroups> groupLevel {};

    // совместимость со старым тестом: только хор
    void process (const float* in, float* outL, float* outR, int n)
    {
        tmpL.assign ((size_t) n, 0.0f);
        tmpR.assign ((size_t) n, 0.0f);
        process (in, outL, outR, tmpL.data(), tmpR.data(), n);
    }

private:
    static constexpr int kCtl = 16;

    struct Voice
    {
        float panOff = 0.0f, rndTime = 0.0f, jitter = 1.0f;
        float driftPhase = 0.0f, driftInc = 0.0f, driftScale = 1.0f, driftAmp = 0.0f;
        float vibPhase = 0.0f, vibInc = 0.0f, vibScale = 1.0f, vibAmp = 0.0f;
        float baseDelay = 300.0f;
        float ratioDry = 1.0f, ratioHarm = 1.0f;
        float phase = 0.0f, phaseH = 0.0f;
        float gain = 0.0f;
        float gL = 0.0f, gR = 0.0f;
        float strat = 0.0f, pvPhase = 0.0f, pvInc = 0.0f, pvDepth = 1.0f, pwPhase = 0.0f, pwInc = 0.0f;
        float rg = 0.0f, rg2 = 0.0f, rt = 0.0f, f1 = 1000.0f, f2 = 400.0f, f3 = 3000.0f;
        float lpH = 0.0f;
        Biquad pk, pk2, ts;
    };

    struct Group
    {
        float x = 0.0f, y = 0.5f, level = 1.0f; // сглаженные
        float baseCut = 8000.0f;
        float distGain = 1.0f, send = 0.0f;
        float pdTarget = 3.0f, pdS = 3.0f;
        float voiceNorm = 1.0f;
        float lpL = 0.0f, lpR = 0.0f;
        float hLpCoef = 1.0f;
        Biquad hp[2], sh[2], lp[2];
        DelayLine pdL, pdR;
    };

    inline float shiftRead (float& ph, float ratio, float d) const
    {
        ph += (1.0f - ratio) / windowSamples;
        ph -= std::floor (ph);
        float p2 = ph + 0.5f;
        if (p2 >= 1.0f) p2 -= 1.0f;
        const float w1 = 0.5f - 0.5f * std::cos (2.0f * kPi * ph);
        return w1 * delay.read (d + ph * windowSamples + 3.0f) + (1.0f - w1) * delay.read (d + p2 * windowSamples + 3.0f);
    }

    static float micYOffset (float my) { return 0.9f * my - 0.077f; }

    void controlTick()
    {
        const float dt = (float) kCtl / sr;
        const float cPos = snap ? 1.0f : 1.0f - std::exp (-dt / 0.05f);
        const float cVoice = snap ? 1.0f : 1.0f - std::exp (-dt / 0.12f);

        static const float semis[5][kGroups] = {
            { 0, 0, 0, 0 },
            { 12, 0, 0, -12 },
            { 12, 7, 0, -12 },
            { 12, 7, 4, -12 },
            { 12, 7, 3, -12 },
        };
        const int hm = std::clamp (target.harmony, 0, 4);

        cur.voices = std::clamp (target.voices, 1, kMaxVoices);
        cur.harmony = hm;
        cur.spread += (target.spread - cur.spread) * cPos;
        cur.vibrato += (target.vibrato - cur.vibrato) * cPos;
        cur.reverbMix += (target.reverbMix - cur.reverbMix) * cPos;
        cur.variety += (target.variety - cur.variety) * cPos;
        cur.harmonyMix += (target.harmonyMix - cur.harmonyMix) * cPos;
        cur.micX += (target.micX - cur.micX) * cPos;
        cur.micY += (target.micY - cur.micY) * cPos;
        cur.leadX += (target.leadX - cur.leadX) * cPos;
        cur.leadY += (target.leadY - cur.leadY) * cPos;
        choirG += ((target.choirOn ? 1.0f : 0.0f) - choirG) * (snap ? 1.0f : 1.0f - std::exp (-dt / 0.03f));
        const float leadOnG = target.leadOn ? 1.0f : 0.0f;
        leadOn += (leadOnG - leadOn) * (snap ? 1.0f : 1.0f - std::exp (-dt / 0.03f));
        if (std::abs (target.reverbSize - cur.reverbSize) > 1.0e-4f || snap)
        {
            cur.reverbSize += (target.reverbSize - cur.reverbSize) * cPos;
            reverb.setSize (cur.reverbSize);
            leadReverb.setSize (cur.reverbSize);
        }
        const bool timbreChanged = snap || std::abs (cur.variety - lastVariety) > 0.002f;
        if (timbreChanged) lastVariety = cur.variety;

        const float ym = micYOffset (cur.micY);
        for (int g = 0; g < kGroups; ++g)
        {
            Group& G = groups[(size_t) g];
            const auto& T = target.group[(size_t) g];
            G.x += (std::clamp (T.x, -1.0f, 1.0f) - G.x) * cPos;
            G.y += (std::clamp (T.y, 0.0f, 1.0f) - G.y) * cPos;
            G.level += (T.level - G.level) * cPos;

            // расстояние и панорама считаются относительно микрофона
            const float d = std::min (1.0f, std::hypot ((G.x - cur.micX) * 0.7f, G.y - ym));
            const float gpan = std::clamp ((G.x - cur.micX) * 1.25f, -1.0f, 1.0f);
            G.distGain = std::pow (10.0f, -22.0f * d / 20.0f) * (1.0f + 1.4f * std::max (0.0f, 1.0f - 4.0f * d));
            const float cut = std::min (G.baseCut * std::pow (0.14f, d), 0.45f * sr);
            for (int c = 0; c < 2; ++c) G.lp[c].lowPass (sr, cut, 0.5f);
            G.send = 0.03f + 0.38f * d;
            G.pdTarget = 3.0f + d * 0.070f * sr;

            const float ratioG = std::pow (2.0f, semis[hm][g] / 12.0f);
            const bool up = ratioG > 1.01f;
            G.hLpCoef = up ? 1.0f - std::exp (-2.0f * kPi * 4200.0f / sr) : 1.0f; // против "бурундучьего" тембра
            float sumGain = 0.0f;
            for (int k = 0; k < kMaxVoices; ++k)
            {
                Voice& v = voices[(size_t) (g * kMaxVoices + k)];
                const float tgt = k < cur.voices ? 1.0f : 0.0f;
                v.gain += (tgt - v.gain) * cVoice;
                if (tgt == 0.0f && v.gain < 1.0e-4f) v.gain = 0.0f;
                sumGain += v.gain;

                // высота каждого голоса: постоянный сдвиг + вибрато + медленное блуждание
                v.pvPhase += v.pvInc * (float) kCtl; if (v.pvPhase >= 1.0f) v.pvPhase -= 1.0f;
                v.pwPhase += v.pwInc * (float) kCtl; if (v.pwPhase >= 1.0f) v.pwPhase -= 1.0f;
                const float cents = v.strat * 45.0f * cur.variety
                                    + (4.0f + 16.0f * cur.vibrato) * v.pvDepth * std::sin (2.0f * kPi * v.pvPhase)
                                    + (3.0f + 12.0f * cur.spread) * std::sin (2.0f * kPi * v.pwPhase);
                const float det = std::pow (2.0f, cents / 1200.0f);
                v.ratioDry = det;
                v.ratioHarm = det * ratioG;

                v.baseDelay = (0.012f + v.rndTime * (0.03f + 0.07f * cur.spread)) * sr;
                v.driftAmp = v.driftScale * cur.spread * 0.005f * sr;
                v.vibAmp = v.vibScale * cur.vibrato * 0.0005f * sr;

                if (timbreChanged)
                {
                    v.pk.peaking (sr, v.f1, 1.6f, v.rg * cur.variety * 12.0f);
                    v.pk2.peaking (sr, v.f2, 1.1f, v.rg2 * cur.variety * 6.0f);
                    v.ts.highShelf (sr, v.f3, v.rt * cur.variety * 10.0f);
                }
            }
            G.voiceNorm = 1.0f / std::sqrt (std::max (1.0f, sumGain));

            for (int k = 0; k < kMaxVoices; ++k)
            {
                Voice& v = voices[(size_t) (g * kMaxVoices + k)];
                const float pan = std::clamp (gpan + v.panOff * 0.3f, -1.0f, 1.0f);
                const float ang = (pan + 1.0f) * 0.25f * kPi;
                const float a = v.gain * v.jitter * G.voiceNorm * G.level * kMaster;
                v.gL = std::cos (ang) * a;
                v.gR = std::sin (ang) * a;
            }
        }

        // главный певец
        {
            const float d = std::min (1.0f, std::hypot ((cur.leadX - cur.micX) * 0.7f, cur.leadY - cur.micY));
            const float pan = std::clamp ((cur.leadX - cur.micX) * 0.8f, -1.0f, 1.0f);
            const float ang = (pan + 1.0f) * 0.25f * kPi;
            leadG = leadOn * kLeadBase * std::pow (10.0f, -26.0f * d / 20.0f);
            leadSend = 0.03f + 0.3f * d;
            leadPanL = std::cos (ang);
            leadPanR = std::sin (ang);
            leadSh.lowShelf (sr, 220.0f, 9.0f * std::max (0.0f, 1.0f - d * 2.5f)); // эффект близости
            leadLp.lowPass (sr, std::max (700.0f, 9500.0f * std::pow (0.07f, d)), 0.5f);
            leadPdS = 3.0f + d * 0.09f * sr;
        }
        if (snap)
        {
            for (auto& G : groups) G.pdS = G.pdTarget;
            leadPdS = std::max (leadPdS, 3.0f);
            snap = false;
        }
    }

    static constexpr float kMaster = 1.2f;
    static constexpr float kLeadBase = 1.0f;

    float sr = 44100.0f;
    float windowSamples = 2205.0f;
    int ctr = 0;
    bool snap = true;
    float choirG = 1.0f, leadOn = 1.0f, lastVariety = -1.0f;
    float leadG = 1.0f, leadSend = 0.0f, leadPanL = 0.7f, leadPanR = 0.7f, leadPdS = 3.0f;
    Biquad leadSh, leadLp;
    DelayLine leadPd;
    Params target, cur;
    DelayLine delay;
    Reverb reverb, leadReverb;
    std::vector<float> tmpL, tmpR;
    std::array<float, kGroups> lvlAcc {}, levelSm {};
    std::array<Group, kGroups> groups;
    std::array<Voice, kGroups * kMaxVoices> voices;
};
} // namespace choir
