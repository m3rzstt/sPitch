#pragma once
// ============================================================================
//  sPitch – VocalEngine
//  Real-time monophonic pitch correction.
//
//  Signal flow (per sample, zero allocation after prepare()):
//   input -> ring buffers ──┬─> decimated copy -> YIN (every `hop` samples) -> f0, confidence
//                           │                       │
//                           │                       └─> correction model -> pitch ratio history
//                           ├─> pitch-mark tracker (waveform-correlation locked epochs)
//                           └─> TD-PSOLA synthesis (grains = 2 periods, Hann) -> OLA ring
//   output = crossfade( delayed dry , PSOLA wet )   (dry = consonants / breath / unvoiced)
//
//  Formants: PSOLA copies whole grains, so the spectral envelope is preserved by
//  construction.  The "formant" parameter (1 = preserve .. 0 = formants follow
//  pitch) resamples the grain content by ratio^(1-formant).
//
//  Latency (fixed per quality mode, reported to the host):
//     latency = 2 * ceil(sr / fMin) + hop + 32 samples
// ============================================================================
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace sp
{
struct EngineParams
{
    float    strength   = 1.0f;   // 0..1   Pitch Correction
    float    retuneMs   = 20.0f;  // 0..400 Retune Speed (time to ~95 % of the correction)
    float    humanize   = 0.3f;   // 0..1
    float    flex       = 0.0f;   // 0..1   Flex-Tune (soft dead-zone around the target)
    float    transition = 0.0f;   // 0..1   Transition Smoothness (glide between target notes)
    float    vibrato    = 0.5f;   // 0..1   Vibrato Preservation
    float    formant    = 1.0f;   // 0..1   Formant Preservation
    float    detuneCents = 0.0f;  // -100..100
    float    a4         = 440.0f; // Reference tuning
    uint16_t mask       = 0xFFF;  // enabled pitch classes (bit0 = C)
};

struct VizFrame
{
    float inMidi = 0, outMidi = 0, targetMidi = 0, confidence = 0;
    bool  voiced = false;
};

class VocalEngine
{
public:
    static constexpr int kMaxChannels = 2;
    static constexpr int kModes       = 3;   // 0 Low-latency, 1 Standard, 2 High quality

    //------------------------------------------------------------------ setup
    void prepare (double sampleRate, int numChannels)
    {
        sr  = sampleRate;
        nch = std::clamp (numChannels, 1, kMaxChannels);
        D   = std::max (1, (int) std::lround (sr / 12000.0));

        int maxL = 0, maxT = 0, maxTauD = 0;
        for (int m = 0; m < kModes; ++m)
        {
            const Cfg c = makeCfg (m);
            maxL = std::max (maxL, c.latency);
            maxT = std::max (maxT, c.tMax);
            maxTauD = std::max (maxTauD, c.tauMaxD);
        }
        size_t need = (size_t) (maxL + 4 * maxT + 2048);
        N = 1;
        while (N < need) N <<= 1;
        mask = N - 1;

        for (int c = 0; c < kMaxChannels; ++c) { in_[c].assign (N, 0.f); ola_[c].assign (N, 0.f); }
        mono_.assign (N, 0.f);
        dec_.assign (4096, 0.f);
        decMask = dec_.size() - 1;
        scratch_.assign ((size_t) (2 * maxTauD + 8), 0.f);
        d_.assign ((size_t) (maxTauD + 4), 0.f);
        cmnd_.assign ((size_t) (maxTauD + 4), 0.f);
        refSeg_.assign ((size_t) (2 * maxT + 8), 0.f);
        score_.assign ((size_t) (maxT + 16), 0.0);
        gCoef = 1.0f - std::exp (-1.0f / (float) (0.003 * sr));
        mode = -1;
        setMode (1);
    }

    /** Audio-thread safe (no allocation). Resets internal state when the mode changes. */
    void setMode (int m)
    {
        m = std::clamp (m, 0, kModes - 1);
        if (m == mode) return;
        mode = m;
        cfg  = makeCfg (m);
        L    = cfg.latency;
        hop  = cfg.hop;
        latencyA.store (L); hopSecA.store (hop / sr);
        reset();
    }

    void reset()
    {
        for (int c = 0; c < kMaxChannels; ++c)
        {
            std::fill (in_[c].begin(), in_[c].end(), 0.f);
            std::fill (ola_[c].begin(), ola_[c].end(), 0.f);
        }
        std::fill (mono_.begin(), mono_.end(), 0.f);
        std::fill (dec_.begin(), dec_.end(), 0.f);
        t = 0; decWrite = 0; decAcc = 0; decCnt = 0; hpX = hpY = 0;
        voiced = false; goodRun = badRun = jumpRun = 0; fCount = 0;
        ctlInit = false; markN = 0; chain = false; synthRunning = false;
        lastGrainEnd = -1; rhN = 0; lastEstT = -1e9; identity = true; g = 0.f;
    }

    int    latency()     const noexcept { return latencyA.load (std::memory_order_relaxed); }   // thread-safe
    int    getMode()     const noexcept { return mode; }
    int    numChannels() const noexcept { return nch; }
    double hopSeconds()  const noexcept { return hopSecA.load (std::memory_order_relaxed); }
    void   setParams (const EngineParams& p) noexcept { params = p; }

    //----------------------------------------------------------- GUI interface
    bool popFrame (VizFrame& f) noexcept
    {
        const uint32_t r = rd.load (std::memory_order_relaxed);
        if (r == wr.load (std::memory_order_acquire)) return false;
        f = fifo[r & (kFifo - 1)];
        rd.store (r + 1, std::memory_order_release);
        return true;
    }
    bool  autoKeyValid() const noexcept { return akValid.load(); }
    int   autoKeyRoot()  const noexcept { return akRoot.load(); }
    bool  autoKeyMinor() const noexcept { return akMinor.load(); }
    float autoKeyScore() const noexcept { return akScore.load(); }

    //-------------------------------------------------------------- processing
    /** in -> wet (corrected, delayed by latency()) and dry (input delayed by latency()). */
    void process (const float* const* in, float** wet, float** dry, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const int64_t pos = t;
            float mono = 0.f;
            for (int c = 0; c < nch; ++c)
            {
                const float x = in[c][i];
                in_[c][(size_t) pos & mask] = x;
                mono += x;
            }
            mono *= 1.0f / (float) nch;
            mono_[(size_t) pos & mask] = mono;

            // DC-block, boxcar-decimate for the detector
            const float hp = mono - hpX + 0.995f * hpY;
            hpX = mono; hpY = hp;
            decAcc += hp;
            if (++decCnt == D) { dec_[(size_t) (decWrite++) & decMask] = decAcc / (float) D; decAcc = 0.f; decCnt = 0; }

            ++t;
            if (t % hop == 0) analyse();
            schedule (pos);

            const float gT = (pos < lastGrainEnd && ! identity) ? 1.f : 0.f;
            g += (gT - g) * gCoef;

            for (int c = 0; c < nch; ++c)
            {
                const size_t k = (size_t) pos & mask;
                const float w  = ola_[c][k];
                ola_[c][k] = 0.f;
                const float dr = in_[c][(size_t) (pos - L) & mask];
                wet[c][i] = g * w + (1.f - g) * dr;
                dry[c][i] = dr;
            }
        }
    }

private:
    //------------------------------------------------------------------ config
    struct Cfg { int hop, latency, tMax, tauMaxD, W; };

    Cfg makeCfg (int m) const
    {
        static constexpr float fMinHz[kModes] = { 120.f, 80.f, 55.f };
        static constexpr int   hop48[kModes]  = { 64, 96, 64 };
        Cfg c;
        const int h = (int) std::lround (hop48[m] * sr / 48000.0 / D) * D;
        c.hop     = std::max (D, h);
        c.tMax    = (int) std::ceil (sr / fMinHz[m]);
        c.tauMaxD = (int) std::ceil ((sr / D) / fMinHz[m]);
        c.W       = std::min (c.tauMaxD, (int) std::ceil ((sr / D) / 100.0));   // short window: fast vibrato tracking
        c.latency = 2 * c.tMax + c.hop + 32;
        return c;
    }

    //------------------------------------------------------------ YIN (decimated)
    bool yin (const float* x, int W, int tauMin, int tauMax, double& tauOut, double& confOut)
    {
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            float s = 0.f;
            const float* ref = x + tauMax;           // most recent W samples (frame length = W + tauMax)
            const float* lag = ref - tau;
            for (int j = 0; j < W; ++j) { const float df = ref[j] - lag[j]; s += df * df; }
            d_[(size_t) tau] = s;
        }
        cmnd_[0] = 1.f;
        double run = 0.0;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            run += d_[(size_t) tau];
            cmnd_[(size_t) tau] = run > 1e-12 ? (float) (d_[(size_t) tau] * tau / run) : 1.f;
        }
        int tau = -1;
        for (int k = tauMin; k < tauMax; ++k)
            if (cmnd_[(size_t) k] < 0.15f)
            {
                while (k + 1 < tauMax && cmnd_[(size_t) k + 1] < cmnd_[(size_t) k]) ++k;
                tau = k; break;
            }
        if (tau < 0)
        {
            tau = tauMin;
            for (int k = tauMin; k < tauMax; ++k) if (cmnd_[(size_t) k] < cmnd_[(size_t) tau]) tau = k;
        }
        double ft = tau;
        if (tau > 1 && tau < tauMax)
        {
            const double s0 = cmnd_[(size_t) tau - 1], s1 = cmnd_[(size_t) tau], s2 = cmnd_[(size_t) tau + 1];
            const double den = s0 + s2 - 2.0 * s1;
            if (std::fabs (den) > 1e-12) ft += std::clamp (0.5 * (s0 - s2) / den, -1.0, 1.0);
        }
        tauOut  = ft;
        confOut = std::clamp (1.0 - (double) cmnd_[(size_t) tau], 0.0, 1.0);
        return confOut > 0.70;
    }

    //------------------------------------------------------------ helpers
    static int pcOf (int n) { return ((n % 12) + 12) % 12; }

    static double nearestEnabled (double m, uint16_t mk)
    {
        if (mk == 0) return m;                         // nothing enabled -> no correction
        const int base = (int) std::floor (m);
        double best = m, bd = 1e9;
        for (int d = 0; d <= 12; ++d)
            for (int cand : { base - d, base + 1 + d })
                if (mk & (1u << pcOf (cand)))
                {
                    const double dist = std::fabs (m - cand);
                    if (dist < bd) { bd = dist; best = cand; }
                }
        return best;
    }

    float ratioAt (double ts) const
    {
        if (rhN == 0) return 1.f;
        const int64_t newest = rhN - 1;
        if (ts >= rhT[(size_t) newest & 511]) return rhR[(size_t) newest & 511];
        const int64_t oldest = std::max<int64_t> (0, rhN - 512);
        for (int64_t k = newest; k > oldest; --k)
        {
            const double t1 = rhT[(size_t) k & 511], t0 = rhT[(size_t) (k - 1) & 511];
            if (ts >= t0)
            {
                const double f = (ts - t0) / std::max (1e-9, t1 - t0);
                const double r0 = rhR[(size_t) (k - 1) & 511], r1 = rhR[(size_t) k & 511];
                return (float) (r0 + f * (r1 - r0));
            }
        }
        return rhR[(size_t) oldest & 511];
    }

    //------------------------------------------------------------ analysis hop
    void analyse()
    {
        const EngineParams p = params;
        const double dt = hop / sr;
        const int Wd = cfg.W, Nf = cfg.W + cfg.tauMaxD;
        const int tauMin = std::max (2, (int) ((sr / D) / 1100.0));

        double tau = 0, conf = 0; bool good = false;
        if (decWrite >= Nf)
        {
            for (int i = 0; i < Nf; ++i) scratch_[(size_t) i] = dec_[(size_t) (decWrite - Nf + i) & decMask];
            double e = 0; for (int i = Nf - Wd; i < Nf; ++i) e += (double) scratch_[(size_t) i] * scratch_[(size_t) i];
            if (std::sqrt (e / Wd) > 0.0015) good = yin (scratch_.data(), Wd, tauMin, cfg.tauMaxD, tau, conf);
        }
        double f0 = good ? (sr / D) / tau : 0.0;

        // reject octave/outlier jumps unless they persist
        double med = 0;
        if (fCount > 0) med = medianF0();
        if (good && voiced && fCount > 0 && med > 0)
        {
            const double st = 12.0 * std::log2 (f0 / med);
            if (std::fabs (st) > 5.0) { if (++jumpRun < 4) good = false; else { fCount = 0; jumpRun = 0; } }
            else jumpRun = 0;
        }
        if (good) { ++goodRun; badRun = 0; f0buf[(size_t) (fHead++) % 5] = f0; fCount = std::min (fCount + 1, 5); }
        else      { ++badRun; goodRun = 0; }

        if (! voiced && goodRun >= 2) voiced = true;
        if (voiced && badRun >= 4)    { voiced = false; fCount = 0; chain = false; }

        // centre of the data behind this estimate: (W + tau)/2 decimated samples back, plus the 5-tap median lag
        const double medLag = 0.5 * (double) (std::max (1, std::min (fCount, 5)) - 1) * hop;
        const double estDelay = (0.5 * Wd + 0.5 * (good ? tau : (sr / D) / 200.0)) * D + medLag;
        const double estT = std::max (lastEstT + 1.0, (double) t - estDelay);
        lastEstT = estT;

        float ratio = 1.f;
        VizFrame vf;
        if (voiced && fCount > 0)
        {
            const double f = medianF0();
            const double m = 69.0 + 12.0 * std::log2 (f / p.a4);
            if (! ctlInit)
            {
                ctlInit = true; mFast = mSlow = m; off = 0; tgt = tgtS = nearestEnabled (m, p.mask);
            }
            mFast += (1.0 - std::exp (-dt / 0.025)) * (m - mFast);
            mSlow += (1.0 - std::exp (-dt / 0.120)) * (m - mSlow);
            if (std::fabs (mFast - mSlow) > 0.8) mSlow = mFast;        // new note: re-centre
            const double vib = mFast - mSlow, micro = m - mFast;

            // target note with hysteresis
            double cand = nearestEnabled (mFast, p.mask);
            if (cand != tgt && (p.mask & (1u << pcOf ((int) std::lround (tgt)))) && p.mask != 0
                && std::fabs (mFast - tgt) < std::fabs (mFast - cand) + 0.2)
                cand = tgt;
            tgt = cand;
            const double tauT = p.transition * 0.15;
            tgtS += (tauT < 1e-4 ? 1.0 : 1.0 - std::exp (-dt / tauT)) * (tgt - tgtS);

            double e = tgtS - mSlow;
            double flexF = 1.0;
            const double thr = p.flex * 0.5;
            if (thr > 1e-4 && std::fabs (e) < thr) { const double r = std::fabs (e) / thr; flexF = r * r; }

            const double keepM = p.humanize;
            const double keepV = p.humanize + (1.0 - p.humanize) * p.vibrato;
            const double Dd = flexF * (e - (1.0 - keepV) * vib - (1.0 - keepM) * micro);
            const double aR = p.retuneMs <= 0.5f ? 1.0 : 1.0 - std::exp (-dt * 3000.0 / p.retuneMs);
            off += aR * (Dd - off);

            const double outOff = p.strength * off + p.detuneCents / 100.0;
            ratio = (float) std::clamp (std::pow (2.0, outOff / 12.0), 0.5, 2.0);

            vf.inMidi = (float) m; vf.outMidi = (float) (m + outOff); vf.targetMidi = (float) tgt;
            vf.confidence = (float) conf; vf.voiced = true;

            // key statistics (Auto Key)
            const int pc = pcOf ((int) std::lround (m));
            for (double& h : pcHist) h *= (1.0 - dt / 30.0);
            pcHist[(size_t) pc] += conf * dt;
            if ((akTimer += dt) > 1.0) { akTimer = 0; updateKey(); }
        }
        else { ctlInit = false; vf.voiced = false; }

        rhT[(size_t) rhN & 511] = estT; rhR[(size_t) rhN & 511] = ratio; ++rhN;
        identity = std::fabs (ratioAt ((double) (t - L)) - 1.f) < 1e-4f;

        trackMarks();
        pushFrame (vf);
    }

    double medianF0() const
    {
        std::array<double, 5> a{}; const int n = std::max (1, fCount);
        for (int i = 0; i < n; ++i) a[(size_t) i] = f0buf[(size_t) (fHead - 1 - i + 5 * 8) % 5];
        std::sort (a.begin(), a.begin() + n);
        return a[(size_t) n / 2];
    }

    //------------------------------------------------------------ pitch marks
    float mono (int64_t i) const { return mono_[(size_t) i & mask]; }

    void pushMark (double pos, double per)
    {
        markPos[(size_t) markN & 63] = pos; markPer[(size_t) markN & 63] = per; ++markN;
    }

    void trackMarks()
    {
        if (! voiced || fCount == 0) { chain = false; return; }
        const double P = std::clamp (sr / medianF0(), sr / 1100.0, (double) cfg.tMax);
        const int Pi = (int) std::lround (P);

        if (! chain)
        {
            const int64_t s0 = t - (int64_t) std::ceil (2.4 * P), e0 = t - (int64_t) std::ceil (1.2 * P);
            if (s0 < 0) return;
            int64_t best = s0; float bv = -1e9f;
            for (int64_t i = s0; i <= e0; ++i) if (mono (i) > bv) { bv = mono (i); best = i; }
            pushMark ((double) best, P); lastMark = (double) best; chain = true;
        }
        for (int guard = 0; guard < 8; ++guard)
        {
            const int64_t ci = (int64_t) std::llround (lastMark);
            const int delta = std::max (2, (int) (0.2 * P));
            if (ci + Pi + delta + Pi + 3 > t - 1) break;                 // grain of the new mark must be complete

            const int h = std::max (1, Pi / 2);
            for (int i = -h; i < h; ++i) refSeg_[(size_t) (i + h)] = mono (ci + i);
            int bk = delta; double bs = -1e30;
            for (int dd = -delta; dd <= delta; ++dd)
            {
                const int64_t c = ci + Pi + dd;
                double xy = 0, yy = 1e-9;
                for (int i = -h; i < h; ++i) { const double y = mono (c + i); xy += refSeg_[(size_t) (i + h)] * y; yy += y * y; }
                const double sc = xy / std::sqrt (yy);
                score_[(size_t) (dd + delta)] = sc;
                if (sc > bs) { bs = sc; bk = dd + delta; }
            }
            double frac = 0;                                              // parabolic refinement -> sub-sample mark
            if (bk > 0 && bk < 2 * delta)
            {
                const double a = score_[(size_t) bk - 1], b = score_[(size_t) bk], c = score_[(size_t) bk + 1];
                const double den = a - 2.0 * b + c;
                if (den < -1e-12) frac = std::clamp (0.5 * (a - c) / den, -0.5, 0.5);
            }
            lastMark += (double) (Pi + (bk - delta)) + frac;
            pushMark (lastMark, P);
        }
    }

    int nearestMark (double a) const
    {
        if (markN == 0) return -1;
        int best = -1; double bd = 1e30;
        const int cnt = (int) std::min<int64_t> (markN, 24);
        for (int k = 0; k < cnt; ++k)
        {
            const int idx = (int) ((markN - 1 - k) & 63);
            const double dd = std::fabs ((double) markPos[(size_t) idx] - a);
            if (dd < bd) { bd = dd; best = idx; }
        }
        return best;
    }

    float readInterp (int c, double pos) const
    {
        const int64_t i0 = (int64_t) std::floor (pos);
        const float f = (float) (pos - (double) i0);
        const float y0 = in_[c][(size_t) (i0 - 1) & mask], y1 = in_[c][(size_t) i0 & mask];
        const float y2 = in_[c][(size_t) (i0 + 1) & mask], y3 = in_[c][(size_t) (i0 + 2) & mask];
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }

    //------------------------------------------------------------ PSOLA synthesis
    void schedule (int64_t o)
    {
        for (int guard = 0; guard < 4; ++guard)
        {
            if (! synthRunning)
            {
                if (! voiced || markN == 0) return;
                const int latest = (int) ((markN - 1) & 63);
                nextS = std::max ((double) markPos[(size_t) latest] + L, (double) o + 1.6 * markPer[(size_t) latest]);
                synthRunning = true;
            }
            const double a = nextS - L;
            const int idx = nearestMark (a);
            if (idx < 0) { synthRunning = false; return; }
            const double mpos = (double) markPos[(size_t) idx], per = markPer[(size_t) idx];
            if (a > mpos + (voiced ? 2.0 : 0.75) * per) { if (! voiced) synthRunning = false; return; }
            if (a < mpos - 2.0 * per) { synthRunning = false; return; }

            const double r   = std::clamp ((double) ratioAt (mpos), 0.5, 2.0);
            const double q   = std::pow (r, 1.0 - (double) params.formant);
            const double hlO = per / q;
            if (nextS - hlO > (double) o) return;                      // not due yet

            const double Ps = per / r;
            const double gain = Ps / hlO;                               // Hann overlap-add normalisation
            const int64_t centre = (int64_t) std::llround (nextS);
            const double fr = (double) centre - nextS;                  // sub-sample epoch position
            const int hl = (int) std::ceil (hlO);
            for (int j = -hl; j <= hl; ++j)
            {
                const int64_t oi = centre + j;
                const double x = (double) j + fr;                       // time from the true epoch centre
                if (oi < o || std::fabs (x) > hlO) continue;
                const float w = (float) (gain * 0.5 * (1.0 + std::cos (3.14159265358979323846 * x / hlO)));
                for (int c = 0; c < nch; ++c)
                    ola_[c][(size_t) oi & mask] += w * readInterp (c, mpos + x * q);
            }
            lastGrainEnd = std::max (lastGrainEnd, centre + hl);
            nextS += Ps;
        }
    }

    //------------------------------------------------------------ Auto Key
    void updateKey()
    {
        static constexpr double maj[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        static constexpr double min_[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        double total = 0; for (double h : pcHist) total += h;
        if (total < 2.0) return;
        auto corr = [&] (int root, bool minor)
        {
            const double* pr = minor ? min_ : maj;
            double mh = total / 12.0, mp = 0; for (int i = 0; i < 12; ++i) mp += pr[i]; mp /= 12.0;
            double sxy = 0, sxx = 0, syy = 0;
            for (int i = 0; i < 12; ++i)
            { const double x = pcHist[(size_t) ((root + i) % 12)] - mh, y = pr[i] - mp; sxy += x * y; sxx += x * x; syy += y * y; }
            return sxy / std::sqrt (sxx * syy + 1e-12);
        };
        double best = -2; int br = 0; bool bm = false;
        for (int m = 0; m < 2; ++m) for (int r = 0; r < 12; ++r) { const double c = corr (r, m == 1); if (c > best) { best = c; br = r; bm = (m == 1); } }
        const bool first = ! akValid.load();
        if (first || best > corr (akRoot.load(), akMinor.load()) + 0.03)
        { akRoot.store (br); akMinor.store (bm); akValid.store (true); }
        akScore.store ((float) best);
    }

    //------------------------------------------------------------ viz fifo
    void pushFrame (const VizFrame& f)
    {
        const uint32_t w = wr.load (std::memory_order_relaxed), r = rd.load (std::memory_order_acquire);
        if (w - r >= kFifo) return;
        fifo[w & (kFifo - 1)] = f;
        wr.store (w + 1, std::memory_order_release);
    }

    //------------------------------------------------------------------ state
    EngineParams params;
    Cfg cfg {};
    double sr = 48000; int nch = 1, D = 4, mode = -1, L = 0, hop = 64;
    std::atomic<int> latencyA { 0 }; std::atomic<double> hopSecA { 0.001 };
    size_t N = 0, mask = 0, decMask = 0;
    std::array<std::vector<float>, kMaxChannels> in_, ola_;
    std::vector<float> mono_, dec_, scratch_, d_, cmnd_, refSeg_;
    std::vector<double> score_;
    int64_t t = 0, decWrite = 0; int decCnt = 0; float decAcc = 0, hpX = 0, hpY = 0;
    float g = 0, gCoef = 0.01f; bool identity = true;

    bool voiced = false; int goodRun = 0, badRun = 0, jumpRun = 0, fCount = 0; size_t fHead = 0;
    std::array<double, 5> f0buf {};
    bool ctlInit = false; double mFast = 0, mSlow = 0, off = 0, tgt = 0, tgtS = 0;

    std::array<double, 64> markPos {}, markPer {};          // fractional (sub-sample) pitch marks
    int64_t markN = 0; double lastMark = 0; bool chain = false;
    bool synthRunning = false; double nextS = 0; int64_t lastGrainEnd = -1;

    std::array<double, 512> rhT {}; std::array<float, 512> rhR {}; int64_t rhN = 0; double lastEstT = -1e9;

    std::array<double, 12> pcHist {}; double akTimer = 0;
    std::atomic<bool> akValid { false }, akMinor { false }; std::atomic<int> akRoot { 0 }; std::atomic<float> akScore { 0.f };

    static constexpr uint32_t kFifo = 4096;
    std::array<VizFrame, kFifo> fifo {}; std::atomic<uint32_t> wr { 0 }, rd { 0 };
};
} // namespace sp
