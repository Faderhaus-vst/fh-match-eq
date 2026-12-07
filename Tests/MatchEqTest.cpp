// Messprogramm für PB Match EQ - läuft im Release-CI, Release nur wenn alles grün ist.
#include "MatchEqDsp.h"
#include "PbTest.h"

namespace
{
    constexpr double sr = 48000.0;

    /** Rosa-ähnliches Rauschen (Kellet-Filter, vereinfacht), Stereo leicht verschieden. */
    pbtest::Buffer pink (double seconds, int seed, float gain = 0.25f)
    {
        juce::Random rng (seed);
        pbtest::Buffer b (2, (int) (seconds * sr));
        for (int ch = 0; ch < 2; ++ch)
        {
            float b0 = 0, b1 = 0, b2 = 0;
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float white = rng.nextFloat() * 2.0f - 1.0f;
                b0 = 0.99765f * b0 + white * 0.0990460f;
                b1 = 0.96300f * b1 + white * 0.2965164f;
                b2 = 0.57000f * b2 + white * 1.0526913f;
                b.setSample (ch, i, gain * (b0 + b1 + b2 + white * 0.1848f));
            }
        }
        return b;
    }

    /** Die "Referenz": dasselbe Material mit anderer Klangfarbe (Bass +4 dB, 300 Hz -5 dB, Höhen +6 dB). */
    pbtest::Buffer colour (pbtest::Buffer b)
    {
        using Coeffs = juce::IIRCoefficients;
        const Coeffs c[] = { Coeffs::makeLowShelf (sr, 90.0, 0.7, juce::Decibels::decibelsToGain (4.0f)),
                             Coeffs::makePeakFilter (sr, 300.0, 1.0, juce::Decibels::decibelsToGain (-5.0f)),
                             Coeffs::makeHighShelf (sr, 4000.0, 0.7, juce::Decibels::decibelsToGain (6.0f)) };
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (auto& coeffs : c)
            {
                juce::IIRFilter f;
                f.setCoefficients (coeffs);
                f.processSamples (b.getWritePointer (ch), b.getNumSamples());
            }
        return b;
    }

    pbtest::Buffer tail (const pbtest::Buffer& b, double skipSeconds)
    {
        const int skip = (int) (skipSeconds * sr);
        pbtest::Buffer out (b.getNumChannels(), b.getNumSamples() - skip);
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            out.copyFrom (ch, 0, b, ch, skip, out.getNumSamples());
        return out;
    }

    /** Abweichung zweier Spektren (RMS in dB, 60 Hz..12 kHz, Pegelunterschied herausgerechnet, 1/6 Oktave geglättet). */
    float spectralError (const matcheq::Curve& a, const matcheq::Curve& b)
    {
        matcheq::Curve sa, sb, d;
        matcheq::smooth (a, 1.0 / 6.0, sa);
        matcheq::smooth (b, 1.0 / 6.0, sb);
        for (int p = 0; p < matcheq::numPoints; ++p)
            d[(size_t) p] = sa[(size_t) p] - sb[(size_t) p];
        const float offset = matcheq::referenceLevel (d);
        double sum = 0.0;
        int count = 0;
        for (int p = 0; p < matcheq::numPoints; ++p)
        {
            const double hz = matcheq::pointHz (p);
            if (hz >= 60.0 && hz <= 12000.0)
            {
                const double e = d[(size_t) p] - offset;
                sum += e * e;
                ++count;
            }
        }
        return (float) std::sqrt (sum / juce::jmax (1, count));
    }

    void run (MatchEqDsp& dsp, pbtest::Buffer& x, const MatchEqDsp::Settings& s, pbtest::Buffer* sc = nullptr)
    {
        constexpr int block = 512;
        for (int start = 0; start < x.getNumSamples(); start += block)
        {
            const int len = juce::jmin (block, x.getNumSamples() - start);
            pbtest::Buffer view (x.getArrayOfWritePointers(), x.getNumChannels(), start, len);
            if (sc != nullptr)
            {
                pbtest::Buffer scView (sc->getArrayOfWritePointers(), sc->getNumChannels(), start, len);
                dsp.process (view, s, &scView);
            }
            else
            {
                dsp.process (view, s);
            }
        }
    }
}

int main()
{
    pbtest::Report r ("PB Match EQ");

    MatchEqDsp::Settings minimum, linear;
    linear.linearPhase = true;

    //--- Latenz --------------------------------------------------------------------------
    {
        MatchEqDsp dsp;
        dsp.setSynchronousDesign (true);
        dsp.prime (minimum);
        dsp.prepare (sr, 512, 2);
        auto x = pbtest::impulse (8192, 100);
        run (dsp, x, minimum);
        r.check (dsp.getLatency() == 0 && pbtest::indexOfPeak (x) == 100 && pbtest::near (pbtest::peak (x), 1.0f, 1.0e-3f),
                 "Minimalphase: Latenz 0, Impuls unverändert (Spitze bei " + juce::String (pbtest::indexOfPeak (x) - 100) + ")");
    }
    {
        MatchEqDsp dsp;
        dsp.setSynchronousDesign (true);
        dsp.prime (linear);
        dsp.prepare (sr, 512, 2);
        auto x = pbtest::impulse (16384, 100);
        run (dsp, x, linear);
        const int lat = dsp.getLatency();
        r.check (lat == FirDesigner::lengthFor (sr) / 2 && lat == MatchEqDsp::latencyFor (sr, true) && lat == 4096,
                 "Linearphase: gemeldete Latenz " + juce::String (lat) + " = halbe Filterlänge");
        r.check (pbtest::indexOfPeak (x) - 100 == lat && pbtest::near (pbtest::peak (x), 1.0f, 2.0e-3f),
                 "Linearphase: Impuls kommt nach genau der gemeldeten Latenz (" + juce::String (pbtest::indexOfPeak (x) - 100) + ")");
    }

    //--- Stille --------------------------------------------------------------------------
    {
        MatchEqDsp dsp;
        dsp.setSynchronousDesign (true);
        dsp.prepare (sr, 512, 2);
        auto x = pbtest::silence (1.0, sr);
        run (dsp, x, minimum);
        r.check (pbtest::peak (x) < 1.0e-6f, "Stille bleibt still");
    }

    //--- Lernen und Angleichen -----------------------------------------------------------
    matcheq::Curve refCurve, ownCurve;
    const auto ownTrain = pink (8.0, 11);
    const auto refTrain = colour (pink (8.0, 12));
    r.check (MatchEqDsp::learnOffline (refTrain, sr, refCurve) && MatchEqDsp::learnOffline (ownTrain, sr, ownCurve),
             "Spektren gelernt (Referenz und eigenes Signal)");

    const float before = spectralError (refCurve, ownCurve);
    for (bool lin : { false, true })
    {
        MatchEqDsp dsp;
        dsp.setSynchronousDesign (true);
        MatchEqDsp::Settings s;
        s.linearPhase = lin;
        s.smoothing = 0.2f;
        dsp.prime (s);
        dsp.prepare (sr, 512, 2);
        dsp.setCurve (MatchEqDsp::reference, refCurve);
        dsp.setCurve (MatchEqDsp::own, ownCurve);

        auto x = pink (8.0, 21);   // neues Material derselben Art
        run (dsp, x, s);
        matcheq::Curve outCurve;
        MatchEqDsp::learnOffline (tail (x, 1.0), sr, outCurve);
        const float after = spectralError (refCurve, outCurve);
        r.check (after < 1.0f && after < before / 3.0f,
                 juce::String (lin ? "Linearphase" : "Minimalphase") + ": Ausgang erreicht das Zielspektrum (Abweichung "
                     + pbtest::fmt (before) + " dB -> " + pbtest::fmt (after) + " dB RMS, 60 Hz..12 kHz)");

        // Ausgleichskurve hat die richtige Form: Höhen hoch, 300 Hz runter
        const auto c = dsp.getCurves().correction;
        const float hi = matcheq::curveAt (c, 10000.0) - matcheq::curveAt (c, 1000.0);
        const float mid = matcheq::curveAt (c, 300.0) - matcheq::curveAt (c, 1000.0);
        r.check (pbtest::near (hi, 6.0f, 1.5f) && mid < -2.5f,
                 "Korrektur: 10 kHz " + pbtest::fmt (hi, 1) + " dB, 300 Hz " + pbtest::fmt (mid, 1) + " dB gegenüber 1 kHz");
        r.check (pbtest::allFinite (x), "Angleichen: keine ungültigen Werte");
    }

    //--- Amount, Begrenzung, Bereich -----------------------------------------------------
    {
        MatchEqDsp::Settings s;
        matcheq::Curve c;
        s.maxBoostDb = 2.0f;
        s.maxCutDb = 1.0f;
        MatchEqDsp::computeCorrection (refCurve, ownCurve, s, c);
        const float mx = *std::max_element (c.begin(), c.end()), mn = *std::min_element (c.begin(), c.end());
        r.check (mx <= 2.0f + 1.0e-4f && mn >= -1.0f - 1.0e-4f, "Begrenzung: Korrektur zwischen " + pbtest::fmt (mn) + " und " + pbtest::fmt (mx) + " dB");

        s = {};
        s.amount = 0.5f;
        matcheq::Curve half, full;
        MatchEqDsp::computeCorrection (refCurve, ownCurve, s, half);
        s.amount = 1.0f;
        MatchEqDsp::computeCorrection (refCurve, ownCurve, s, full);
        r.check (pbtest::near (matcheq::curveAt (half, 10000.0), 0.5f * matcheq::curveAt (full, 10000.0), 1.0e-3f), "Amount 50 %: halbe Korrektur");

        s.lowHz = 1000.0f;
        s.highHz = 5000.0f;
        MatchEqDsp::computeCorrection (refCurve, ownCurve, s, c);
        r.check (std::abs (matcheq::curveAt (c, 200.0)) < 1.0e-3f && std::abs (matcheq::curveAt (c, 15000.0)) < 1.0e-3f
                     && std::abs (matcheq::curveAt (c, 2000.0)) > 0.5f,
                 "Low/High: außerhalb 1..5 kHz keine Korrektur");

        // Amount 0: Ausgang = Eingang (bitgenau bis auf Rundung)
        MatchEqDsp dsp;
        dsp.setSynchronousDesign (true);
        s = {};
        s.amount = 0.0f;
        dsp.prime (s);
        dsp.prepare (sr, 512, 2);
        dsp.setCurve (MatchEqDsp::reference, refCurve);
        dsp.setCurve (MatchEqDsp::own, ownCurve);
        auto in = pink (2.0, 5);
        auto x = in;
        run (dsp, x, s);
        float diff = 0.0f;
        for (int i = 0; i < x.getNumSamples(); ++i)
            diff = juce::jmax (diff, std::abs (x.getSample (0, i) - in.getSample (0, i)));
        r.check (diff < 1.0e-4f, "Amount 0: Signal unverändert (größte Abweichung " + juce::String (diff, 7) + ")");
    }

    //--- Linearphase: symmetrische Impulsantwort -------------------------------------------
    {
        MatchEqDsp dsp;
        dsp.setSynchronousDesign (true);
        dsp.prime (linear);
        dsp.prepare (sr, 512, 2);
        dsp.setCurve (MatchEqDsp::reference, refCurve);
        dsp.setCurve (MatchEqDsp::own, ownCurve);
        auto warm = pbtest::silence (0.5, sr);   // Filter rechnen und einblenden lassen
        run (dsp, warm, linear);
        auto x = pbtest::impulse (16384, 0);
        run (dsp, x, linear);
        const int lat = dsp.getLatency();
        float asym = 0.0f, peakV = pbtest::peak (x);
        for (int k = 1; k < 2000; ++k)
            asym = juce::jmax (asym, std::abs (x.getSample (0, lat - k) - x.getSample (0, lat + k)));
        r.check (pbtest::indexOfPeak (x) == lat && asym < 1.0e-3f * peakV, "Linearphase mit Korrektur: Impulsantwort symmetrisch um die Latenz");
    }

    //--- Live lernen über den Sidechain ------------------------------------------------------
    {
        MatchEqDsp dsp;
        dsp.setSynchronousDesign (true);
        dsp.prepare (sr, 512, 2);
        auto main = pink (6.0, 31);
        auto sc = colour (pink (6.0, 32));
        dsp.setLearning (MatchEqDsp::reference, true);
        dsp.setLearning (MatchEqDsp::own, true);
        MatchEqDsp::Settings s;
        run (dsp, main, s, &sc);
        dsp.setLearning (MatchEqDsp::reference, false);
        dsp.setLearning (MatchEqDsp::own, false);
        const auto c = dsp.getCurves();
        const float err = spectralError (c.ref, refCurve);
        r.check (c.hasRef && c.hasOwn && err < 0.5f, "Sidechain: Referenz live gelernt (Abweichung zur Offline-Messung " + pbtest::fmt (err) + " dB)");
        r.check (dsp.sidechainActive(), "Sidechain erkannt");
        r.check (pbtest::allFinite (main), "Lernen: keine ungültigen Werte");
    }

    //--- Zustand ----------------------------------------------------------------------------
    {
        matcheq::Curve back;
        const bool ok = matcheq::fromText (matcheq::toText (refCurve), back);
        float d = 0.0f;
        for (int p = 0; p < matcheq::numPoints; ++p)
            d = juce::jmax (d, std::abs (back[(size_t) p] - refCurve[(size_t) p]));
        r.check (ok && d < 0.006f, "Kurve als Text gespeichert und zurückgelesen");
        r.check (! matcheq::fromText ("1 2 3", back), "kaputter Zustand wird abgelehnt");
    }

    //--- Überblendung ohne Knackser ----------------------------------------------------------
    {
        MatchEqDsp dsp;
        dsp.setSynchronousDesign (true);
        MatchEqDsp::Settings s;
        dsp.prime (s);
        dsp.prepare (sr, 512, 2);
        dsp.setCurve (MatchEqDsp::reference, refCurve);
        dsp.setCurve (MatchEqDsp::own, ownCurve);
        auto warm = pbtest::sine (1000.0, 0.5, sr, 0.5f);
        run (dsp, warm, s);
        auto x = pbtest::sine (1000.0, 1.0, sr, 0.5f);
        const float natural = pbtest::maxStep (pbtest::sine (1000.0, 0.1, sr, 0.5f)) * 1.6f;   // Pegel darf um bis zu +4 dB steigen
        constexpr int block = 512;
        for (int start = 0, b = 0; start < x.getNumSamples(); start += block, ++b)
        {
            s.amount = (b / 8) % 2 == 0 ? 1.0f : 0.0f;   // alle 85 ms umschalten
            s.linearPhase = false;
            pbtest::Buffer view (x.getArrayOfWritePointers(), 2, start, juce::jmin (block, x.getNumSamples() - start));
            dsp.process (view, s);
        }
        r.check (pbtest::maxStep (x) < natural, "Kurve wechseln: kein Knacksen (größter Sprung " + pbtest::fmt (pbtest::maxStep (x), 4) + ")");
    }

    //--- keine NaN bei extremen Einstellungen ---------------------------------------------------
    {
        MatchEqDsp dsp;
        dsp.setSynchronousDesign (true);
        dsp.prepare (sr, 512, 2);
        matcheq::Curve wild;
        juce::Random rng (7);
        for (auto& v : wild)
            v = rng.nextFloat() * 120.0f - 100.0f;
        dsp.setCurve (MatchEqDsp::reference, wild);
        dsp.setCurve (MatchEqDsp::own, refCurve);
        MatchEqDsp::Settings s;
        s.maxBoostDb = 24.0f;
        s.maxCutDb = 24.0f;
        s.smoothing = 0.0f;
        s.outputDb = 12.0f;
        bool ok = true;
        for (bool lin : { false, true })
        {
            s.linearPhase = lin;
            auto x = pbtest::noise (1.0, sr, 1.0f);
            run (dsp, x, s);
            ok = ok && pbtest::allFinite (x) && pbtest::peak (x) < 1000.0f;
        }
        r.check (ok, "extreme Kurven und +24 dB: keine ungültigen Werte");

        // Mono
        MatchEqDsp mono;
        mono.setSynchronousDesign (true);
        mono.prepare (sr, 512, 1);
        auto m = pbtest::noise (0.5, sr, 0.5f, 1);
        run (mono, m, s);
        r.check (pbtest::allFinite (m), "Mono: keine ungültigen Werte");
    }

    return r.finish();
}
