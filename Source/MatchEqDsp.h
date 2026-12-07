#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <complex>
#include <vector>

/** DSP von PB Match EQ - ohne JUCE-Processor, damit der Test ihn direkt messen kann.

    Ablauf:
      1. Spektren lernen: Referenz (Sidechain live oder Datei) und eigenes Signal (Eingang), siehe SpectrumLearner.
         Gemittelte Leistung je FFT-Bin, verdichtet auf 256 Punkte von 20 Hz bis 20 kHz (Curve, dB).
      2. Ausgleichskurve: beide Kurven glätten (Bruchteil-Oktaven), Differenz Referenz - eigenes, Pegel-Versatz
         entfernen (Mittel 100 Hz..8 kHz = 0 dB: angeglichen wird die Klangfarbe, nicht die Lautheit), auf
         Boost/Cut begrenzen, außerhalb von Low/High ausblenden, mal Amount.
      3. Daraus ein FIR (linearphasig: Latenz halbe Länge; minimalphasig über das Cepstrum: keine Latenz),
         gefaltet mit Convolver (direkter Kopf + gleichmäßig geteilte FFT-Faltung, keine zusätzliche Latenz).
         Neue Filter blenden über 85 ms über.
    Das Rechnen der Filter passiert auf einem eigenen Thread (nie auf dem Audio-Thread); im Test synchron. */
namespace matcheq
{
    constexpr int numPoints = 256;
    constexpr double minHz = 20.0, maxHz = 20000.0;

    /** Frequenz von Punkt p (logarithmisch verteilt). */
    inline double pointHz (int p)       { return minHz * std::pow (maxHz / minHz, (double) p / (numPoints - 1)); }
    /** Punkt (gebrochen) einer Frequenz. */
    inline double pointFor (double hz)  { return std::log (hz / minHz) / std::log (maxHz / minHz) * (numPoints - 1); }

    using Curve = std::array<float, numPoints>;   // dB je Punkt

    /** Kurve bei beliebiger Frequenz (linear zwischen den Punkten, außerhalb der Randwert). */
    float curveAt (const Curve&, double hz);

    /** Glättung über 'octaves' (Rechteck in log-Frequenz, im dB-Bereich). */
    void smooth (const Curve& in, double octaves, Curve& out);

    /** Glättungsbreite in Oktaven für den Regler 0..1 (1/24 bis 2 Oktaven). */
    inline double smoothingOctaves (float amount01) { return (1.0 / 24.0) * std::pow (48.0, (double) juce::jlimit (0.0f, 1.0f, amount01)); }

    /** Mittel einer Kurve von 100 Hz bis 8 kHz (Pegelbezug für Anzeige und Ausgleich). */
    float referenceLevel (const Curve&);

    /** Kurven als Text (Zustand speichern) und zurück. */
    juce::String toText (const Curve&);
    bool fromText (const juce::String&, Curve&);
}

//==============================================================================
/** Lernt ein gemitteltes Spektrum: Mono-Summe, Hann-Fenster, 50 % Überlappung, sehr leise Abschnitte zählen nicht.
    Auf dem Audio-Thread nutzbar (alles in prepare angelegt). FFT ca. 170 ms (8192 bei 44,1/48 kHz). */
class SpectrumLearner
{
public:
    void prepare (double sampleRate);
    void reset();

    /** Samples anhängen (1 oder 2 Kanäle). */
    void push (const float* const* channels, int numChannels, int numSamples);

    int frames() const noexcept { return numFrames; }

    /** Kurve aus dem bisher Gelernten (false, solange nichts gelernt ist). */
    bool curve (matcheq::Curve& out) const;

private:
    void analyseFrame();

    double sampleRate = 48000.0;
    int fftSize = 8192;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, fifo, fftData;
    std::vector<double> power;
    int fill = 0, numFrames = 0;
};

//==============================================================================
/** FIR-Faltung ohne zusätzliche Latenz: die ersten B Taps direkt, der Rest gleichmäßig geteilt per FFT
    (Overlap-Save, Teilblöcke B = 128). Die Eingangsspektren teilen sich alle Filter - ein neues Filter
    kann deshalb sofort mit voller Vorgeschichte überblendet werden. */
class Convolver
{
public:
    static constexpr int blockSize = 128;
    static constexpr int fadeBlocks = 32;   // Überblendung neues Filter: 32 x 128 = 4096 Samples

    /** irLength: Vielfaches von blockSize. Legt alles an, startet mit einem Einheitsimpuls. */
    void prepare (int irLength, int maxChannels);
    void reset();
    int length() const noexcept { return irLength; }

    /** Neues Filter (Länge irLength) bereitstellen - von einem anderen Thread als dem Audio-Thread.
        Der Audio-Thread übernimmt es an der nächsten Blockgrenze und blendet über. */
    void setImpulse (const float* ir);

    /** Sofort und ohne Überblendung setzen (nicht während process aufrufen). */
    void setImpulseNow (const float* ir);

    void process (float* const* data, int numChannels, int numSamples) noexcept;

    /** Läuft keine Überblendung und wartet kein Filter? */
    bool idle() const noexcept { return fadePos < 0 && ! hasPending.load(); }

private:
    struct Filter
    {
        std::vector<float> headReversed;                 // blockSize Taps, umgedreht (Skalarprodukt vorwärts)
        std::vector<std::complex<float>> parts;          // numParts x (blockSize + 1)
    };
    struct Channel
    {
        std::vector<float> history;                      // 2 x blockSize: voriger Block, laufender Block
        std::vector<std::complex<float>> spectra;        // numParts x (blockSize + 1), Ring
        std::array<std::vector<float>, 2> tail;          // Ausgang des Rests je Filter für den laufenden Block
    };

    void build (const float* ir, Filter& f, juce::dsp::FFT&, std::vector<float>& work) const;
    void step (Channel&) noexcept;
    void computeTail (Channel&, int filterIndex) noexcept;
    void allocate (Filter&) const;

    int irLength = blockSize, numParts = 0, maxChannels = 2;
    float inverseScale = 1.0f;
    std::unique_ptr<juce::dsp::FFT> fft, buildFft;       // 2 x blockSize; buildFft nur für setImpulse
    std::vector<float> scratch, buildScratch;
    std::array<Filter, 2> filters;
    Filter staging, pending;
    juce::SpinLock pendingLock;
    std::atomic<bool> hasPending { false };
    std::vector<Channel> channels;
    int pos = 0, ring = 0, active = 0;
    int fadePos = -1;                                    // >= 0: Überblendung läuft (Samples seit Beginn)
    bool fadeStartsNow = false;
};

//==============================================================================
/** Rechnet aus der Korrekturkurve das FIR: Betrag je Bin -> linear- oder minimalphasig. */
class FirDesigner
{
public:
    /** Filterlänge: ca. 170 ms (8192 bei 44,1/48 kHz, 16384 bei 88,2/96 kHz ...). */
    static int lengthFor (double sampleRate);

    void prepare (double sampleRate);
    int length() const noexcept { return n; }

    /** FIR aus der Korrekturkurve (dB). ir: Länge length(). */
    void design (const matcheq::Curve& correctionDb, bool linearPhase, float* ir);

private:
    double sampleRate = 48000.0;
    int n = 8192;
    std::unique_ptr<juce::dsp::FFT> realFft, complexFft;   // n (reell) und 2n (komplex, Cepstrum)
    std::vector<float> realData, window;
    std::vector<juce::dsp::Complex<float>> a, b;
    float realScale = 1.0f, complexScale = 1.0f;
};

//==============================================================================
class MatchEqDsp
{
public:
    struct Settings
    {
        float amount = 1.0f;        // 0..1
        float smoothing = 0.35f;    // 0..1 (1/24 bis 2 Oktaven)
        float maxBoostDb = 12.0f;   // 0..24
        float maxCutDb = 12.0f;     // 0..24
        float lowHz = 20.0f;        // Korrektur nur zwischen lowHz und highHz
        float highHz = 20000.0f;
        bool linearPhase = false;
        float outputDb = 0.0f;

        bool sameCurve (const Settings& o) const
        {
            return amount == o.amount && smoothing == o.smoothing && maxBoostDb == o.maxBoostDb && maxCutDb == o.maxCutDb
                && lowHz == o.lowHz && highHz == o.highHz && linearPhase == o.linearPhase;
        }
    };

    MatchEqDsp();
    ~MatchEqDsp();

    /** Einstellungen vor prepare() vorgeben: prepare setzt dann gleich das passende Filter. */
    void prime (const Settings& s)
    {
        const juce::SpinLock::ScopedLockType lock (settingsLock);
        wanted = s;
        hasWanted = true;
    }

    /** Filter synchron im process() rechnen statt auf dem eigenen Thread (Test, Vorschaubild). */
    void setSynchronousDesign (bool shouldBeSynchronous) { synchronous = shouldBeSynchronous; }

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    /** Verarbeitet den Block an Ort und Stelle. sidechain: Referenz zum Lernen (oder nullptr). */
    void process (juce::AudioBuffer<float>&, const Settings&, const juce::AudioBuffer<float>* sidechain = nullptr);

    /** Latenz für die gewählte Phase (linear: halbe Filterlänge, minimal: 0). */
    int getLatency() const noexcept { return latency.load(); }
    static int latencyFor (double sampleRate, bool linearPhase) { return linearPhase ? FirDesigner::lengthFor (sampleRate) / 2 : 0; }

    //--- Lernen (GUI-Thread steuert, Audio-Thread lernt) -----------------------------------
    enum Target { reference = 0, own = 1 };

    /** Lernen starten (setzt das bisher Gelernte dieses Ziels zurück) oder anhalten (behält es). */
    void setLearning (Target, bool shouldLearn);
    bool isLearning (Target t) const noexcept { return learning[(size_t) t].load(); }

    /** Kommt am Sidechain etwas an? (Hinweis in der Anzeige beim Lernen der Referenz) */
    bool sidechainActive() const noexcept { return sidechainSeen.load(); }

    //--- Kurven (Zustand, Anzeige; jeder Thread außer Audio) ------------------------------------
    struct Curves
    {
        matcheq::Curve ref {}, own {}, correction {};
        bool hasRef = false, hasOwn = false;
        juce::String refName;   // Dateiname der Referenz oder leer (Sidechain)
    };

    Curves getCurves() const;
    void setCurve (Target, const matcheq::Curve&, const juce::String& name = {});
    void clearCurve (Target);

    /** Kurve offline aus einem Signal lernen (Datei, Test; beliebiger Thread). */
    static bool learnOffline (const juce::AudioBuffer<float>&, double sampleRate, matcheq::Curve& out);

    /** Ausgleichskurve aus beiden Kurven. */
    static void computeCorrection (const matcheq::Curve& ref, const matcheq::Curve& own, const Settings&, matcheq::Curve& out);

    /** Ist das zuletzt angeforderte Filter gerechnet und eingeblendet? (Test) */
    bool settled() const noexcept;

private:
    class Worker;
    void designNow();
    void requestDesign (const Settings&);

    double sampleRate = 48000.0;
    int numChannels = 2;
    bool synchronous = false;

    SpectrumLearner learners[2];
    std::array<std::atomic<bool>, 2> learning {};
    std::array<std::atomic<bool>, 2> learnRestart {};
    int framesPublished[2] {};
    std::atomic<bool> sidechainSeen { false };
    int sidechainQuiet = 0;

    mutable juce::SpinLock curveLock;
    Curves curves;

    mutable juce::SpinLock settingsLock;
    Settings wanted;
    bool hasWanted = false;
    std::atomic<int> wantedVersion { 0 }, designedVersion { -1 };

    FirDesigner designer;
    Convolver convolver;
    std::vector<float> ir;
    std::atomic<int> latency { 0 };
    juce::SmoothedValue<float> output { 1.0f };
    std::unique_ptr<Worker> worker;
};
