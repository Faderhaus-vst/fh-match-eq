#include "MatchEqDsp.h"

using namespace juce;

//==============================================================================
namespace matcheq
{
    float curveAt (const Curve& c, double hz)
    {
        const double p = pointFor (jmax (1.0, hz));
        if (p <= 0.0)
            return c[0];
        if (p >= numPoints - 1)
            return c[(size_t) numPoints - 1];
        const int k = (int) p;
        const float t = (float) (p - k);
        return c[(size_t) k] + t * (c[(size_t) k + 1] - c[(size_t) k]);
    }

    void smooth (const Curve& in, double octaves, Curve& out)
    {
        const double octavesPerPoint = std::log2 (maxHz / minHz) / (numPoints - 1);
        const int half = roundToInt (0.5 * octaves / octavesPerPoint);
        if (half < 1)
        {
            out = in;
            return;
        }
        // Rechteck über +-half Punkte; am Rand symmetrisch verkürzt (keine Schieflage zu den Enden)
        for (int p = 0; p < numPoints; ++p)
        {
            const int h = jmin (half, p, numPoints - 1 - p);
            double sum = 0.0;
            for (int q = p - h; q <= p + h; ++q)
                sum += in[(size_t) q];
            out[(size_t) p] = (float) (sum / (2 * h + 1));
        }
    }

    float referenceLevel (const Curve& c)
    {
        double sum = 0.0;
        int count = 0;
        for (int p = 0; p < numPoints; ++p)
        {
            const double hz = pointHz (p);
            if (hz >= 100.0 && hz <= 8000.0)
            {
                sum += c[(size_t) p];
                ++count;
            }
        }
        return count > 0 ? (float) (sum / count) : 0.0f;
    }

    String toText (const Curve& c)
    {
        String s;
        s.preallocateBytes ((size_t) numPoints * 8);
        for (int p = 0; p < numPoints; ++p)
        {
            if (p > 0)
                s << ' ';
            s << String (c[(size_t) p], 2);
        }
        return s;
    }

    bool fromText (const String& text, Curve& c)
    {
        StringArray tokens;
        tokens.addTokens (text, " ", {});
        tokens.removeEmptyStrings();
        if (tokens.size() != numPoints)
            return false;
        for (int p = 0; p < numPoints; ++p)
        {
            const float v = tokens[p].getFloatValue();
            if (! std::isfinite (v))
                return false;
            c[(size_t) p] = jlimit (-300.0f, 100.0f, v);
        }
        return true;
    }
}

//==============================================================================
void SpectrumLearner::prepare (double sr)
{
    sampleRate = sr;
    const int order = sr <= 50000.0 ? 13 : (sr <= 100000.0 ? 14 : 15);
    fftSize = 1 << order;
    fft = std::make_unique<dsp::FFT> (order);
    window.resize ((size_t) fftSize);
    for (int i = 0; i < fftSize; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / (float) fftSize);
    fifo.assign ((size_t) fftSize, 0.0f);
    fftData.assign ((size_t) fftSize * 2, 0.0f);
    power.assign ((size_t) fftSize / 2 + 1, 0.0);
    reset();
}

void SpectrumLearner::reset()
{
    std::fill (power.begin(), power.end(), 0.0);
    fill = 0;
    numFrames = 0;
}

void SpectrumLearner::push (const float* const* channels, int numChannels, int numSamples)
{
    if (fft == nullptr || numChannels <= 0)
        return;
    const float g = 1.0f / (float) numChannels;
    for (int i = 0; i < numSamples; ++i)
    {
        float sum = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            sum += channels[ch][i];
        fifo[(size_t) fill++] = sum * g;

        if (fill == fftSize)
        {
            analyseFrame();
            std::copy (fifo.begin() + fftSize / 2, fifo.end(), fifo.begin());   // 50 % Überlappung
            fill = fftSize / 2;
        }
    }
}

void SpectrumLearner::analyseFrame()
{
    double energy = 0.0;
    for (auto v : fifo)
        energy += (double) v * v;
    if (energy / fftSize < 1.0e-8)   // unter -80 dBFS: Pause, zählt nicht
        return;

    for (int i = 0; i < fftSize; ++i)
        fftData[(size_t) i] = fifo[(size_t) i] * window[(size_t) i];
    std::fill (fftData.begin() + fftSize, fftData.end(), 0.0f);
    fft->performFrequencyOnlyForwardTransform (fftData.data(), true);

    for (size_t k = 0; k < power.size(); ++k)
        power[k] += (double) fftData[k] * fftData[k];
    ++numFrames;
}

bool SpectrumLearner::curve (matcheq::Curve& out) const
{
    if (numFrames == 0)
        return false;

    const double binHz = sampleRate / fftSize;
    const int last = (int) power.size() - 1;
    const double edge = std::pow (2.0, 1.0 / 24.0);   // +-1/24 Oktave je Punkt
    for (int p = 0; p < matcheq::numPoints; ++p)
    {
        const double hz = matcheq::pointHz (p);
        const int k0 = jlimit (1, last, (int) std::ceil (hz / edge / binHz));
        const int k1 = jlimit (1, last, (int) std::floor (hz * edge / binHz));
        double pw;
        if (k1 >= k0)
        {
            pw = 0.0;
            for (int k = k0; k <= k1; ++k)
                pw += power[(size_t) k];
            pw /= (k1 - k0 + 1);
        }
        else
        {
            const double x = jlimit (0.0, (double) last - 1.0, hz / binHz);
            const int k = (int) x;
            const double t = x - k;
            pw = power[(size_t) k] * (1.0 - t) + power[(size_t) k + 1] * t;
        }
        out[(size_t) p] = (float) (10.0 * std::log10 (pw / numFrames + 1.0e-30));
    }
    return true;
}

//==============================================================================
void Convolver::allocate (Filter& f) const
{
    f.headReversed.assign ((size_t) blockSize, 0.0f);
    f.parts.assign ((size_t) numParts * (blockSize + 1), {});
}

void Convolver::prepare (int length, int numChannelsToUse)
{
    jassert (length % blockSize == 0 && length >= blockSize);
    irLength = jmax (blockSize, length / blockSize * blockSize);
    numParts = irLength / blockSize - 1;
    maxChannels = jmax (1, numChannelsToUse);

    const int order = roundToInt (std::log2 (2.0 * blockSize));
    fft = std::make_unique<dsp::FFT> (order);
    buildFft = std::make_unique<dsp::FFT> (order);
    scratch.assign ((size_t) blockSize * 4, 0.0f);
    buildScratch.assign ((size_t) blockSize * 4, 0.0f);

    // Maßstab der inversen FFT einmal bestimmen (flaches Spektrum -> Einheitsimpuls)
    for (int k = 0; k <= blockSize; ++k)
        scratch[(size_t) k * 2] = 1.0f;
    fft->performRealOnlyInverseTransform (scratch.data());
    inverseScale = scratch[0] != 0.0f ? 1.0f / scratch[0] : 1.0f;

    for (auto& f : filters)
        allocate (f);
    allocate (staging);
    allocate (pending);
    hasPending = false;

    channels.resize ((size_t) maxChannels);
    for (auto& c : channels)
    {
        c.history.assign ((size_t) blockSize * 2, 0.0f);
        c.spectra.assign ((size_t) jmax (1, numParts) * (blockSize + 1), {});
        for (auto& t : c.tail)
            t.assign ((size_t) blockSize, 0.0f);
    }

    std::vector<float> delta ((size_t) irLength, 0.0f);
    delta[0] = 1.0f;
    active = 0;
    build (delta.data(), filters[0], *buildFft, buildScratch);
    fadePos = -1;
    reset();
}

void Convolver::reset()
{
    for (auto& c : channels)
    {
        std::fill (c.history.begin(), c.history.end(), 0.0f);
        std::fill (c.spectra.begin(), c.spectra.end(), std::complex<float> {});
        for (auto& t : c.tail)
            std::fill (t.begin(), t.end(), 0.0f);
    }
    if (fadePos >= 0)
    {
        active = 1 - active;   // laufende Überblendung abschließen
        fadePos = -1;
    }
    pos = 0;
    ring = 0;
}

void Convolver::build (const float* ir, Filter& f, dsp::FFT& transform, std::vector<float>& work) const
{
    for (int m = 0; m < blockSize; ++m)
        f.headReversed[(size_t) m] = ir[blockSize - 1 - m];

    for (int p = 0; p < numParts; ++p)
    {
        std::fill (work.begin(), work.end(), 0.0f);
        std::copy (ir + blockSize + p * blockSize, ir + blockSize + (p + 1) * blockSize, work.begin());
        transform.performRealOnlyForwardTransform (work.data(), true);
        auto* dest = f.parts.data() + (size_t) p * (blockSize + 1);
        for (int k = 0; k <= blockSize; ++k)
            dest[k] = { work[(size_t) k * 2], work[(size_t) k * 2 + 1] };
    }
}

void Convolver::setImpulse (const float* ir)
{
    build (ir, staging, *buildFft, buildScratch);
    const SpinLock::ScopedLockType lock (pendingLock);
    std::swap (staging, pending);   // keine Speicheranforderung: gleich große Vektoren tauschen
    hasPending = true;
}

void Convolver::setImpulseNow (const float* ir)
{
    {
        const SpinLock::ScopedLockType lock (pendingLock);
        hasPending = false;
    }
    if (fadePos >= 0)
    {
        active = 1 - active;
        fadePos = -1;
    }
    build (ir, filters[(size_t) active], *buildFft, buildScratch);
}

void Convolver::computeTail (Channel& c, int fi) noexcept
{
    auto& out = c.tail[(size_t) fi];
    if (numParts == 0)
    {
        std::fill (out.begin(), out.end(), 0.0f);
        return;
    }

    // Y = Summe X(Block - p) * H_p
    auto* acc = reinterpret_cast<std::complex<float>*> (scratch.data());   // (blockSize + 1) komplexe Werte passen in 4B Floats
    std::fill (acc, acc + blockSize + 1, std::complex<float> {});
    const auto& parts = filters[(size_t) fi].parts;
    for (int p = 0; p < numParts; ++p)
    {
        const int slot = (ring - p + numParts) % numParts;
        const auto* x = c.spectra.data() + (size_t) slot * (blockSize + 1);
        const auto* h = parts.data() + (size_t) p * (blockSize + 1);
        for (int k = 0; k <= blockSize; ++k)
            acc[k] += x[k] * h[k];
    }

    // inverse FFT (die Funktion ergänzt die negativen Frequenzen selbst)
    fft->performRealOnlyInverseTransform (scratch.data());
    for (int i = 0; i < blockSize; ++i)
        out[(size_t) i] = scratch[(size_t) (blockSize + i)] * inverseScale;
}

void Convolver::step (Channel& c) noexcept
{
    if (numParts > 0)
    {
        std::fill (scratch.begin(), scratch.end(), 0.0f);
        std::copy (c.history.begin(), c.history.end(), scratch.begin());
        fft->performRealOnlyForwardTransform (scratch.data(), true);
        auto* dest = c.spectra.data() + (size_t) ring * (blockSize + 1);
        for (int k = 0; k <= blockSize; ++k)
            dest[k] = { scratch[(size_t) k * 2], scratch[(size_t) k * 2 + 1] };

        computeTail (c, active);
        if (fadePos >= 0 || fadeStartsNow)
            computeTail (c, 1 - active);
    }
    std::copy (c.history.begin() + blockSize, c.history.end(), c.history.begin());
}

void Convolver::process (float* const* data, int numChannels, int numSamples) noexcept
{
    numChannels = jmin (numChannels, maxChannels);
    constexpr float fadeLength = (float) (fadeBlocks * blockSize);

    for (int i = 0; i < numSamples; ++i)
    {
        const bool fading = fadePos >= 0;
        const float w = fading ? (float) fadePos / fadeLength : 0.0f;
        const auto* headA = filters[(size_t) active].headReversed.data();
        const auto* headB = filters[(size_t) (1 - active)].headReversed.data();

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& c = channels[(size_t) ch];
            c.history[(size_t) (blockSize + pos)] = data[ch][i];
            const float* h = c.history.data() + pos + 1;

            float y = 0.0f;
            for (int m = 0; m < blockSize; ++m)
                y += headA[m] * h[m];
            y += c.tail[(size_t) active][(size_t) pos];

            if (fading)
            {
                float y2 = 0.0f;
                for (int m = 0; m < blockSize; ++m)
                    y2 += headB[m] * h[m];
                y2 += c.tail[(size_t) (1 - active)][(size_t) pos];
                y += w * (y2 - y);
            }
            data[ch][i] = y;
        }

        if (fading)
            ++fadePos;

        if (++pos == blockSize)
        {
            pos = 0;
            if (fadePos >= (int) fadeLength)
            {
                active = 1 - active;   // Überblendung fertig: das neue Filter ist jetzt das aktive
                fadePos = -1;
            }

            fadeStartsNow = false;
            if (fadePos < 0 && hasPending.load (std::memory_order_relaxed))
            {
                const SpinLock::ScopedTryLockType lock (pendingLock);
                if (lock.isLocked() && hasPending.load())
                {
                    std::swap (filters[(size_t) (1 - active)], pending);
                    hasPending = false;
                    fadeStartsNow = true;
                }
            }

            for (int ch = 0; ch < numChannels; ++ch)
                step (channels[(size_t) ch]);
            if (numParts > 0)
                ring = (ring + 1) % numParts;

            if (fadeStartsNow)
                fadePos = 0;
            fadeStartsNow = false;
        }
    }
}

//==============================================================================
int FirDesigner::lengthFor (double sr)
{
    int len = 1024;
    while (len < sr * 0.17 && len < (1 << 16))
        len *= 2;
    return len;
}

void FirDesigner::prepare (double sr)
{
    sampleRate = sr;
    n = lengthFor (sr);
    const int order = roundToInt (std::log2 ((double) n));
    realFft = std::make_unique<dsp::FFT> (order);
    complexFft = std::make_unique<dsp::FFT> (order + 1);
    realData.assign ((size_t) n * 2, 0.0f);
    a.assign ((size_t) n * 2, {});
    b.assign ((size_t) n * 2, {});

    // Maßstab der inversen FFTs einmal bestimmen (flaches Spektrum -> Einheitsimpuls)
    for (int k = 0; k <= n / 2; ++k)
        realData[(size_t) k * 2] = 1.0f;
    realFft->performRealOnlyInverseTransform (realData.data());
    realScale = realData[0] != 0.0f ? 1.0f / realData[0] : 1.0f;

    std::fill (a.begin(), a.end(), dsp::Complex<float> (1.0f, 0.0f));
    complexFft->perform (a.data(), b.data(), true);
    complexScale = b[0].real() != 0.0f ? 1.0f / b[0].real() : 1.0f;

    window.resize ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const double x = MathConstants<double>::twoPi * i / n;
        window[(size_t) i] = (float) (0.42 - 0.5 * std::cos (x) + 0.08 * std::cos (2.0 * x));   // Blackman, Mitte bei n/2
    }
}

void FirDesigner::design (const matcheq::Curve& corr, bool linearPhase, float* ir)
{
    // Betrag (dB) bei hz: unter 20 Hz zur 0 dB hin ausblenden (bis 10 Hz), über 20 kHz Randwert
    const auto dbAt = [&corr] (double hz)
    {
        if (hz < matcheq::minHz)
        {
            const double w = jlimit (0.0, 1.0, std::log2 (jmax (1.0, hz) / 10.0));
            return (float) (w * corr[0]);
        }
        return matcheq::curveAt (corr, hz);
    };

    if (linearPhase)
    {
        std::fill (realData.begin(), realData.end(), 0.0f);
        for (int k = 0; k <= n / 2; ++k)
            realData[(size_t) k * 2] = Decibels::decibelsToGain (dbAt (k * sampleRate / n));
        realFft->performRealOnlyInverseTransform (realData.data());
        for (int i = 0; i < n; ++i)
            ir[i] = realData[(size_t) ((i - n / 2 + n) % n)] * realScale * window[(size_t) i];
        return;
    }

    // Minimalphase über das reelle Cepstrum (doppelte Länge gegen Zeit-Aliasing)
    const int m = n * 2;
    const float ln10over20 = std::log (10.0f) / 20.0f;
    for (int k = 0; k < m; ++k)
    {
        const int kk = k <= m / 2 ? k : m - k;
        a[(size_t) k] = { dbAt (kk * sampleRate / m) * ln10over20, 0.0f };
    }
    complexFft->perform (a.data(), b.data(), true);   // Cepstrum c = IFFT (ln |H|)

    for (int k = 0; k < m; ++k)
    {
        const float c = b[(size_t) k].real() * complexScale;
        float folded;
        if (k == 0 || k == m / 2)  folded = c;
        else if (k < m / 2)        folded = 2.0f * c;
        else                       folded = 0.0f;
        a[(size_t) k] = { folded, 0.0f };
    }
    complexFft->perform (a.data(), b.data(), false);   // ln H_min
    for (int k = 0; k < m; ++k)
        b[(size_t) k] = std::exp (b[(size_t) k]);
    complexFft->perform (b.data(), a.data(), true);    // h_min

    const int fadeStart = n * 3 / 4;
    for (int i = 0; i < n; ++i)
    {
        float w = 1.0f;
        if (i >= fadeStart)
            w = 0.5f + 0.5f * std::cos (MathConstants<float>::pi * (float) (i - fadeStart) / (float) (n - fadeStart));
        ir[i] = a[(size_t) i].real() * complexScale * w;
    }
}

//==============================================================================
class MatchEqDsp::Worker : public Thread
{
public:
    explicit Worker (MatchEqDsp& o) : Thread ("PB Match EQ Filter"), owner (o) {}
    ~Worker() override { stopThread (4000); }

    void run() override
    {
        while (! threadShouldExit())
        {
            wait (100);
            if (threadShouldExit())
                break;
            if (owner.designedVersion.load() != owner.wantedVersion.load())
                owner.designNow();
        }
    }

private:
    MatchEqDsp& owner;
};

MatchEqDsp::MatchEqDsp() : worker (std::make_unique<Worker> (*this)) {}

MatchEqDsp::~MatchEqDsp()
{
    worker->stopThread (4000);
}

void MatchEqDsp::prepare (double sr, int, int channelsToUse)
{
    worker->stopThread (4000);

    sampleRate = sr;
    numChannels = jlimit (1, 2, channelsToUse);
    for (auto& l : learners)
        l.prepare (sr);
    for (auto& f : framesPublished)
        f = 0;

    designer.prepare (sr);
    ir.assign ((size_t) designer.length(), 0.0f);
    convolver.prepare (designer.length(), 2);
    output.reset (sr, 0.05);

    // Filter für die zuletzt gewünschten Einstellungen sofort setzen (ohne Überblendung)
    Settings s;
    {
        const SpinLock::ScopedLockType lock (settingsLock);
        s = wanted;
    }
    Curves c = getCurves();
    matcheq::Curve corr {};
    if (c.hasRef && c.hasOwn)
        computeCorrection (c.ref, c.own, s, corr);
    designer.design (corr, s.linearPhase, ir.data());
    convolver.setImpulseNow (ir.data());
    {
        const SpinLock::ScopedLockType lock (curveLock);
        curves.correction = corr;
    }
    latency = latencyFor (sr, s.linearPhase);
    designedVersion = wantedVersion.load();

    if (! synchronous)
        worker->startThread (Thread::Priority::low);
}

void MatchEqDsp::reset()
{
    convolver.reset();
    output.setCurrentAndTargetValue (output.getTargetValue());
}

void MatchEqDsp::setLearning (Target t, bool shouldLearn)
{
    if (shouldLearn)
    {
        learnRestart[(size_t) t] = true;
        if (t == reference)
        {
            const SpinLock::ScopedLockType lock (curveLock);
            curves.refName = {};
        }
    }
    learning[(size_t) t] = shouldLearn;
}

MatchEqDsp::Curves MatchEqDsp::getCurves() const
{
    const SpinLock::ScopedLockType lock (curveLock);
    return curves;
}

void MatchEqDsp::setCurve (Target t, const matcheq::Curve& c, const String& name)
{
    {
        const SpinLock::ScopedLockType lock (curveLock);
        if (t == reference)
        {
            curves.ref = c;
            curves.hasRef = true;
            curves.refName = name;
        }
        else
        {
            curves.own = c;
            curves.hasOwn = true;
        }
    }
    ++wantedVersion;
    worker->notify();
}

void MatchEqDsp::clearCurve (Target t)
{
    {
        const SpinLock::ScopedLockType lock (curveLock);
        if (t == reference)
        {
            curves.hasRef = false;
            curves.refName = {};
        }
        else
        {
            curves.hasOwn = false;
        }
    }
    if (learning[(size_t) t].load())
        learnRestart[(size_t) t] = true;
    ++wantedVersion;
    worker->notify();
}

bool MatchEqDsp::learnOffline (const AudioBuffer<float>& buffer, double sr, matcheq::Curve& out)
{
    SpectrumLearner l;
    l.prepare (sr);
    const int channels = jmin (2, buffer.getNumChannels());
    constexpr int chunk = 4096;
    for (int start = 0; start < buffer.getNumSamples(); start += chunk)
    {
        const int len = jmin (chunk, buffer.getNumSamples() - start);
        const float* ptrs[2] = { buffer.getReadPointer (0, start), buffer.getReadPointer (jmin (1, channels - 1), start) };
        l.push (ptrs, channels, len);
    }
    return l.curve (out);
}

void MatchEqDsp::computeCorrection (const matcheq::Curve& ref, const matcheq::Curve& own, const Settings& s, matcheq::Curve& out)
{
    matcheq::Curve r, o, diff;
    const double oct = matcheq::smoothingOctaves (s.smoothing);
    matcheq::smooth (ref, oct, r);
    matcheq::smooth (own, oct, o);
    for (int p = 0; p < matcheq::numPoints; ++p)
        diff[(size_t) p] = r[(size_t) p] - o[(size_t) p];
    const float offset = matcheq::referenceLevel (diff);   // Lautheitsunterschied zählt nicht, nur die Klangfarbe

    constexpr double fadeOctaves = 0.5;
    const double lo = jlimit ((double) matcheq::minHz, (double) matcheq::maxHz, (double) s.lowHz);
    const double hi = jlimit (lo, (double) matcheq::maxHz, (double) s.highHz);
    for (int p = 0; p < matcheq::numPoints; ++p)
    {
        const double hz = matcheq::pointHz (p);
        double w = 1.0;
        if (lo > matcheq::minHz * 1.001 && hz < lo)
            w = jmax (0.0, 1.0 - std::log2 (lo / hz) / fadeOctaves);
        if (hi < matcheq::maxHz * 0.999 && hz > hi)
            w = jmin (w, jmax (0.0, 1.0 - std::log2 (hz / hi) / fadeOctaves));
        w = w * w * (3.0 - 2.0 * w);   // weicher Übergang

        const float d = jlimit (-s.maxCutDb, s.maxBoostDb, diff[(size_t) p] - offset);
        out[(size_t) p] = (float) (s.amount * w * d);
    }
}

void MatchEqDsp::requestDesign (const Settings& s)
{
    static_assert (std::is_trivially_copyable_v<Settings>);
    const SpinLock::ScopedTryLockType lock (settingsLock);
    if (! lock.isLocked())
        return;   // nächster Block versucht es wieder
    if (hasWanted && s.sameCurve (wanted))
        return;
    wanted = s;
    hasWanted = true;
    latency = latencyFor (sampleRate, s.linearPhase);
    ++wantedVersion;
    worker->notify();
}

void MatchEqDsp::designNow()
{
    Settings s;
    int version;
    {
        const SpinLock::ScopedLockType lock (settingsLock);
        s = wanted;
        version = wantedVersion.load();
    }
    matcheq::Curve ref {}, own {}, corr {};
    bool both;
    {
        const SpinLock::ScopedLockType lock (curveLock);
        ref = curves.ref;
        own = curves.own;
        both = curves.hasRef && curves.hasOwn;
    }
    corr.fill (0.0f);
    if (both)
        computeCorrection (ref, own, s, corr);

    designer.design (corr, s.linearPhase, ir.data());
    convolver.setImpulse (ir.data());
    {
        const SpinLock::ScopedLockType lock (curveLock);
        curves.correction = corr;
    }
    designedVersion = version;
}

bool MatchEqDsp::settled() const noexcept
{
    return designedVersion.load() == wantedVersion.load() && convolver.idle();
}

void MatchEqDsp::process (AudioBuffer<float>& buffer, const Settings& s, const AudioBuffer<float>* sidechain)
{
    const int n = buffer.getNumSamples();
    const int chs = jmin (numChannels, buffer.getNumChannels());
    if (n == 0 || chs == 0)
        return;

    for (int t = 0; t < 2; ++t)
        if (learnRestart[(size_t) t].exchange (false))
        {
            learners[t].reset();
            framesPublished[t] = 0;
        }

    // Lernen: eigenes Signal vor der Korrektur, Referenz vom Sidechain
    if (learning[own].load())
        learners[own].push (buffer.getArrayOfReadPointers(), chs, n);

    if (sidechain != nullptr && sidechain->getNumChannels() > 0 && sidechain->getNumSamples() >= n)
    {
        const int scChannels = jmin (2, sidechain->getNumChannels());
        float scPeak = 0.0f;
        for (int ch = 0; ch < scChannels; ++ch)
            scPeak = jmax (scPeak, sidechain->getMagnitude (ch, 0, n));
        if (scPeak > 1.0e-4f)
        {
            sidechainQuiet = 0;
            sidechainSeen = true;
        }
        else if ((sidechainQuiet += n) > (int) sampleRate)
        {
            sidechainSeen = false;
        }
        if (learning[reference].load())
            learners[reference].push (sidechain->getArrayOfReadPointers(), scChannels, n);
    }
    else
    {
        sidechainSeen = false;
    }

    // Gelerntes alle 4 FFT-Abschnitte (ca. 0,35 s) übernehmen -> neues Filter
    for (int t = 0; t < 2; ++t)
    {
        const int frames = learners[t].frames();
        if (learning[(size_t) t].load() && frames > 0 && (framesPublished[t] == 0 || frames >= framesPublished[t] + 4))
        {
            matcheq::Curve c;
            if (learners[t].curve (c))
            {
                const SpinLock::ScopedTryLockType lock (curveLock);
                if (lock.isLocked())
                {
                    (t == reference ? curves.ref : curves.own) = c;
                    (t == reference ? curves.hasRef : curves.hasOwn) = true;
                    framesPublished[t] = frames;
                    ++wantedVersion;
                    worker->notify();
                }
            }
        }
    }

    requestDesign (s);
    if (synchronous && designedVersion.load() != wantedVersion.load())
        designNow();

    convolver.process (buffer.getArrayOfWritePointers(), chs, n);

    output.setTargetValue (Decibels::decibelsToGain (s.outputDb));
    if (output.isSmoothing() || std::abs (output.getTargetValue() - 1.0f) > 1.0e-6f)
    {
        for (int i = 0; i < n; ++i)
        {
            const float g = output.getNextValue();
            for (int ch = 0; ch < chs; ++ch)
                buffer.getWritePointer (ch)[i] *= g;
        }
    }
}
