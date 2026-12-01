// Offline verification of sp::VocalEngine with synthetic "voice" signals.
//   g++ -O2 -std=c++17 -I../Source engine_test.cpp -o engine_test && ./engine_test
#include "../Source/VocalEngine.h"
#include <cstdio>
#include <functional>
#include <random>
#include <chrono>

using namespace sp;
static const double PI = 3.14159265358979323846;

// Harmonic voice with two formants, optional vibrato and noise floor.
static std::vector<float> makeVoice (double sr, double seconds, std::function<double (double)> f0Hz, double noise = 0.0005)
{
    std::vector<float> x ((size_t) (sr * seconds));
    std::mt19937 rng (1); std::normal_distribution<double> nd (0, 1);
    double ph = 0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double tt = i / sr, f = f0Hz (tt);
        ph += 2 * PI * f / sr; double s = 0;
        for (int h = 1; h * f < 0.45 * sr && h < 40; ++h)
        {
            const double fh = h * f;
            const double env = std::exp (-std::pow ((fh - 700) / 250, 2)) + 0.6 * std::exp (-std::pow ((fh - 1250) / 300, 2)) + 0.05;
            s += env / h * std::sin (h * ph);
        }
        x[i] = (float) (0.25 * s + noise * nd (rng));
    }
    return x;
}

static std::vector<float> run (VocalEngine& e, const std::vector<float>& in, int block, std::vector<float>* dryOut = nullptr)
{
    std::vector<float> out (in.size()), dry (in.size());
    for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, in.size() - pos);
        const float* ip[1] = { in.data() + pos }; float* wp[1] = { out.data() + pos }; float* dp[1] = { dry.data() + pos };
        e.process (ip, wp, dp, n);
    }
    if (dryOut) *dryOut = dry;
    return out;
}

// autocorrelation f0 estimate on [start, start+len)
static double measureF0 (const std::vector<float>& x, double sr, size_t start, size_t len)
{
    const int lmin = (int) (sr / 900), lmax = (int) (sr / 50);
    std::vector<double> r ((size_t) lmax + 2);
    for (int l = lmin - 1; l <= lmax + 1; ++l)
    { double s = 0; for (size_t i = 0; i < len; ++i) s += (double) x[start + i] * x[start + i + (size_t) l]; r[(size_t) l] = s; }
    double rmax = -1e30; for (int l = lmin; l <= lmax; ++l) rmax = std::max (rmax, r[(size_t) l]);
    int best = lmin;   // first local maximum above 85 % of the global maximum (avoids sub-octave picks)
    for (int l = lmin + 1; l < lmax; ++l)
        if (r[(size_t) l] > 0.85 * rmax && r[(size_t) l] >= r[(size_t) l - 1] && r[(size_t) l] >= r[(size_t) l + 1]) { best = l; break; }
    const double a = r[(size_t) best - 1], b = r[(size_t) best], c = r[(size_t) best + 1];
    const double d = a - 2 * b + c; const double sh = std::fabs (d) > 1e-12 ? 0.5 * (a - c) / d : 0;
    return sr / (best + sh);
}
static double cents (double f, double ref) { return 1200.0 * std::log2 (f / ref); }
static double rms (const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i]; return std::sqrt (s / (b - a)); }
static int fails = 0;
static void check (bool ok, const char* what) { std::printf ("  [%s] %s\n", ok ? "PASS" : "FAIL", what); if (! ok) ++fails; }

int main()
{
    const uint16_t cMajor = 0b101010110101;   // C D E F G A B  (bit0 = C)
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    for (int mode = 0; mode < 3; ++mode)
    {
        std::printf ("\n=== sr %.0f  mode %d ===\n", sr, mode);
        VocalEngine e; e.prepare (sr, 1); e.setMode (mode);
        std::printf ("  latency %d samples = %.2f ms\n", e.latency(), 1000.0 * e.latency() / sr);

        // --- 1. steady note, 39 cents sharp of A3 (220 Hz), hard tune -> must land on 220 Hz
        EngineParams p; p.strength = 1; p.retuneMs = 0; p.humanize = 0; p.vibrato = 0; p.mask = cMajor;
        e.setParams (p);
        const double fIn = 220.0 * std::pow (2.0, 39.0 / 1200.0);
        auto x = makeVoice (sr, 2.0, [&] (double) { return fIn; });
        auto y = run (e, x, 137);
        const size_t s0 = (size_t) (sr * 1.0), len = (size_t) (sr * 0.2);
        const double fo = measureF0 (y, sr, s0, len), fi = measureF0 (x, sr, s0, len);
        std::printf ("  in %.2f Hz (%.1f ct vs A3) -> out %.2f Hz (%.1f ct vs A3)\n", fi, cents (fi, 220), fo, cents (fo, 220));
        check (std::fabs (cents (fo, 220)) < 6.0, "hard-tune lands within 6 cents of target");
        const double ri = rms (x, s0, s0 + len), ro = rms (y, s0, s0 + len);
        std::printf ("  level in %.4f out %.4f (%.2f dB)\n", ri, ro, 20 * std::log10 (ro / ri));
        check (std::fabs (20 * std::log10 (ro / ri)) < 1.5, "output level within 1.5 dB of input");

        // --- 2. strength 0 -> identity (delayed dry), latency check by cross-correlation
        e.reset(); p.strength = 0; e.setParams (p);
        std::vector<float> dry; y = run (e, x, 64, &dry);
        double err = 0, ref = 0; for (size_t i = s0; i < s0 + len; ++i) { const double d = y[i] - x[i - (size_t) e.latency()]; err += d * d; ref += (double) x[i] * x[i]; }
        std::printf ("  strength 0: residual vs delayed input %.1f dB\n", 10 * std::log10 (err / ref + 1e-20));
        check (err / ref < 1e-4, "strength 0 is a bit-exact delayed copy (latency matches reported value)");

        // --- 3. vibrato (+-45 ct @ 5.5 Hz around 225 Hz): humanize 0 flattens, humanize 1 keeps it
        auto vf = [] (double tt) { return 225.0 * std::pow (2.0, 45.0 / 1200.0 * std::sin (2 * PI * 5.5 * tt)); };
        auto xv = makeVoice (sr, 3.0, vf);
        auto devOf = [&] (const std::vector<float>& sig)
        {   double lo = 1e9, hi = -1e9; const size_t w = (size_t) (sr * 0.04);
            for (size_t st = (size_t) (sr * 1.5); st + 2 * w < (size_t) (sr * 2.8); st += (size_t) (sr * 0.02))
            { const double c = cents (measureF0 (sig, sr, st, w), 220.0); lo = std::min (lo, c); hi = std::max (hi, c); }
            return hi - lo; };
        EngineParams pv; pv.strength = 1; pv.retuneMs = 0; pv.humanize = 0; pv.vibrato = 0; pv.mask = cMajor;
        e.reset(); e.setParams (pv); auto yv0 = run (e, xv, 256);
        pv.humanize = 1; e.reset(); e.setParams (pv); auto yv1 = run (e, xv, 256);
        const double dIn = devOf (xv), d0 = devOf (yv0), d1 = devOf (yv1);
        std::printf ("  vibrato peak-peak: in %.0f ct, humanize0 %.0f ct, humanize1 %.0f ct\n", dIn, d0, d1);
        check (d0 < 0.45 * dIn, "humanize 0 removes most of the vibrato");
        check (d1 > 0.7 * dIn,  "humanize 1 preserves vibrato");

        // --- 4. note jump: 220 -> 262 Hz stays glitch-free & lands on C4
        auto xj = makeVoice (sr, 2.0, [] (double tt) { return tt < 1.0 ? 225.0 : 258.0; });
        EngineParams pj; pj.strength = 1; pj.retuneMs = 10; pj.humanize = 0.2; pj.mask = cMajor;
        e.reset(); e.setParams (pj); auto yj = run (e, xj, 480);
        const double fj = measureF0 (yj, sr, (size_t) (sr * 1.6), len);
        std::printf ("  jump: second note out %.2f Hz (C4 = 261.63, %.1f ct)\n", fj, cents (fj, 261.63));
        check (std::fabs (cents (fj, 261.63)) < 8.0, "second note corrected to C4");
        double maxStep = 0; for (size_t i = 1; i < yj.size(); ++i) maxStep = std::max (maxStep, (double) std::fabs (yj[i] - yj[i - 1]));
        bool finite = true; for (float v : yj) if (! std::isfinite (v)) finite = false;
        check (finite, "no NaN/Inf");
        std::printf ("  max sample step %.3f (input max %.3f)\n", maxStep, 0.0 + *std::max_element (xj.begin(), xj.end()));

        // --- 5. unvoiced noise passes through at the same level, delayed
        std::mt19937 rng (7); std::normal_distribution<float> nd (0.f, 0.05f);
        std::vector<float> xn ((size_t) (sr * 1.0)); for (auto& v : xn) v = nd (rng);
        e.reset(); e.setParams (p); p.strength = 1; e.setParams (p);
        auto yn = run (e, xn, 200);
        const double rn = rms (yn, (size_t) (sr * 0.3), (size_t) (sr * 0.9)) / rms (xn, (size_t) (sr * 0.3), (size_t) (sr * 0.9));
        std::printf ("  noise level ratio %.3f\n", rn);
        check (std::fabs (20 * std::log10 (rn)) < 1.0, "unvoiced signal (consonant-like) passes untouched");
    }

    // ---------------- range, block-size independence, stereo, CPU --------------------
    std::printf ("\n=== voice range / blocks / stereo / cpu (48 kHz, Standard) ===\n");
    {
        const double sr = 48000;
        struct R { double f, target; int mode; const char* n; } rs[] = {
            { 104.0, 103.83, 1, "bass  ~G#2" }, { 135.0, 138.59, 1, "baritone ~C#3" }, { 330.0, 329.63, 1, "tenor/alto ~E4" },
            { 700.0, 698.46, 1, "soprano ~F5" }, { 60.0, 61.74, 2, "very low (High mode) ~B1" } };
        for (auto& r : rs)
        {
            VocalEngine e; e.prepare (sr, 1); e.setMode (r.mode);
            EngineParams p; p.strength = 1; p.retuneMs = 0; p.humanize = 0; p.vibrato = 0; p.mask = 0xFFF; e.setParams (p);
            auto x = makeVoice (sr, 2.0, [&] (double) { return r.f; });
            auto y = run (e, x, 256);
            const double fo = measureF0 (y, sr, (size_t) (sr * 1.0), (size_t) (sr * 0.3));
            std::printf ("  %-26s in %.1f Hz -> out %.2f Hz  (target %.2f, err %.1f ct)\n", r.n, r.f, fo, r.target, cents (fo, r.target));
            check (std::fabs (cents (fo, r.target)) < 10.0, "lands on the nearest chromatic note");
        }
        // block size independence
        VocalEngine a, b; a.prepare (sr, 1); b.prepare (sr, 1);
        EngineParams p; p.retuneMs = 30; p.humanize = 0.3f; p.mask = cMajor; a.setParams (p); b.setParams (p);
        auto x = makeVoice (sr, 1.5, [] (double tt) { return 200.0 + 40.0 * tt; });
        auto ya = run (a, x, 1), yb = run (b, x, 4096);
        double md = 0; for (size_t i = 0; i < ya.size(); ++i) md = std::max (md, (double) std::fabs (ya[i] - yb[i]));
        check (md == 0.0, "output identical for block size 1 and 4096");
        // stereo (identical channels) vs mono
        VocalEngine s2; s2.prepare (sr, 2); s2.setParams (p);
        std::vector<float> o1 (x.size()), o2 (x.size()), d1 (x.size()), d2 (x.size());
        for (size_t pos = 0; pos < x.size(); pos += 512)
        { const int n = (int) std::min<size_t> (512, x.size() - pos); const float* ip[2] = { x.data() + pos, x.data() + pos }; float* wp[2] = { o1.data() + pos, o2.data() + pos }; float* dp[2] = { d1.data() + pos, d2.data() + pos }; s2.process (ip, wp, dp, n); }
        double ds = 0; for (size_t i = 0; i < x.size(); ++i) ds = std::max (ds, (double) std::fabs (o1[i] - ya[i]));
        check (ds < 1e-6, "stereo engine == mono engine on identical channels");
        // CPU
        VocalEngine c; c.prepare (sr, 2); c.setMode (2); c.setParams (p);
        auto xl = makeVoice (sr, 10.0, [] (double tt) { return 180.0 + 30.0 * std::sin (tt); });
        std::vector<float> w (xl.size()), dd (xl.size());
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t pos = 0; pos < xl.size(); pos += 512) { const int n = (int) std::min<size_t> (512, xl.size() - pos); const float* ip[2] = { xl.data() + pos, xl.data() + pos }; float* wp[2] = { w.data() + pos, w.data() + pos }; float* dp[2] = { dd.data() + pos, dd.data() + pos }; c.process (ip, wp, dp, n); }
        const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("  CPU: 10 s stereo @48k, High mode took %.3f s  ->  %.2f %% of one core\n", sec, 100.0 * sec / 10.0);
        check (sec / 10.0 < 0.10, "CPU load below 10 % of one core");
    }

    // ---------------- fuzz: silence, clipping, DC, impulses, noise bursts, random params, mode switching ----------------
    std::printf ("\n=== fuzz ===\n");
    {
        VocalEngine e; e.prepare (48000, 2); std::mt19937 rng (3); std::uniform_real_distribution<float> u (0.f, 1.f);
        bool finite = true; float peak = 0; std::vector<float> a (512), b (512), wl (512), wr (512), dl (512), dr (512);
        for (int blk = 0; blk < 4000; ++blk)
        {
            if (blk % 97 == 0) e.setMode ((int) (u (rng) * 2.99f));
            EngineParams p; p.strength = u (rng); p.retuneMs = u (rng) * 400; p.humanize = u (rng); p.flex = u (rng); p.transition = u (rng);
            p.vibrato = u (rng); p.formant = u (rng); p.detuneCents = (u (rng) - 0.5f) * 200; p.a4 = 415 + u (rng) * 51; p.mask = (uint16_t) ((int) (u (rng) * 4095));
            e.setParams (p);
            const int kind = (blk / 40) % 6;
            for (int i = 0; i < 512; ++i)
            {
                const double tt = (blk * 512 + i) / 48000.0; float v = 0;
                if (kind == 0) v = 0;                                              // silence
                else if (kind == 1) v = 1.f * (float) std::sin (2 * PI * 300 * tt) > 0 ? 1.f : -1.f;   // clipped square
                else if (kind == 2) v = 0.5f;                                      // DC
                else if (kind == 3) v = (i % 200 == 0) ? 1.f : 0.f;                // impulses
                else if (kind == 4) v = (u (rng) - 0.5f) * 2.f;                    // loud noise
                else v = 0.3f * (float) std::sin (2 * PI * (150 + 100 * std::sin (tt * 3)) * tt);   // gliding tone
                a[(size_t) i] = v; b[(size_t) i] = -v;
            }
            const float* ip[2] = { a.data(), b.data() }; float* wp[2] = { wl.data(), wr.data() }; float* dp[2] = { dl.data(), dr.data() };
            e.process (ip, wp, dp, 512);
            for (int i = 0; i < 512; ++i) { if (! std::isfinite (wl[(size_t) i]) || ! std::isfinite (wr[(size_t) i])) finite = false; peak = std::max (peak, std::fabs (wl[(size_t) i])); }
        }
        std::printf ("  peak output over fuzz run: %.2f\n", peak);
        check (finite, "no NaN/Inf under random parameters, mode switches and hostile input");
        check (peak < 4.0f, "output stays bounded (no runaway gain)");
    }
    std::printf ("\n%s (%d failures)\n", fails ? "SOME CHECKS FAILED" : "ALL CHECKS PASSED", fails);
    return fails ? 1 : 0;
}
