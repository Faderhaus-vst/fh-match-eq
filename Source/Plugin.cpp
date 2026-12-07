#include "PbPlugin.h"
#include "MatchEqDsp.h"
#include "ProEditor.h"

using namespace juce;

/** FH Match EQ: Klangfarbe einer Referenz lernen (Datei oder Sidechain) und aufs eigene Signal übertragen. */
class MatchEqProcessor : public pb::Processor
{
public:
    MatchEqProcessor() : pb::Processor (createLayout())
    {
        // zweiter Eingang als Sidechain für die Referenz (das Kit legt nur Haupt-Ein/Ausgang an)
        addingSidechain = true;
        addBus (true);
        addingSidechain = false;
    }

    static pb::Layout createLayout()
    {
        pb::Layout layout;
        layout.add (pb::percentParam ("amount", "param.amount", 1.0f));
        layout.add (pb::percentParam ("smoothing", "param.smoothing", 0.35f));
        layout.add (pb::dbParam ("boost", "param.boost", 0.0f, 24.0f, 12.0f));
        layout.add (pb::dbParam ("cut", "param.cut", 0.0f, 24.0f, 12.0f));
        layout.add (pb::hzParam ("low", "param.low", 20.0f, 2000.0f, 20.0f));
        layout.add (pb::hzParam ("high", "param.high", 1000.0f, 20000.0f, 20000.0f));
        layout.add (pb::choiceParam ("phase", "param.phase", { "choice.phase.minimum", "choice.phase.linear" }, 0));
        layout.add (pb::dbParam ("output", "param.output", -12.0f, 12.0f, 0.0f));
        return layout;
    }

    StringArray getEditorParameters() const override { return {}; }   // eigener Editor (createEditor)
    // Akzent der Profi-Linie (palette.json): FH Match EQ
    Colour getPluginColour() const override { return pb::pro::accentFor ("Match EQ").dark; }

    std::vector<pb::Preset> getFactoryPresets() const override
    {
        return {
            { "preset.cat.master", "preset.subtleMatch",       { { "amount", 40 }, { "smoothing", 60 } } },
            { "preset.cat.master", "preset.balancedMatch",     { { "amount", 70 }, { "smoothing", 40 } } },
            { "preset.cat.master", "preset.fullMatch",         { { "amount", 100 }, { "smoothing", 25 } } },
            { "preset.cat.master", "preset.detailedMatch",     { { "amount", 100 }, { "smoothing", 8 }, { "boost", 9 }, { "cut", 9 }, { "phase", 1 } } },
            { "preset.cat.master", "preset.broadTilt",         { { "amount", 80 }, { "smoothing", 100 } } },
            { "preset.cat.range",  "preset.lowEndOnly",        { { "high", 300 }, { "smoothing", 40 } } },
            { "preset.cat.range",  "preset.midsOnly",          { { "low", 200 }, { "high", 5000 } } },
            { "preset.cat.range",  "preset.topEndOnly",        { { "low", 3000 } } },
            { "preset.cat.safe",   "preset.cutOnly",           { { "boost", 0 } } },
            { "preset.cat.safe",   "preset.gentleLimits",      { { "boost", 3 }, { "cut", 3 } } },
            { "preset.cat.safe",   "preset.transparentLinear", { { "amount", 60 }, { "boost", 6 }, { "cut", 6 }, { "phase", 1 } } },
        };
    }

    // Editor der FH Profi-Linie (Source/ProEditor.h). Editor-Bild ohne Host: PB_DEMO=1 legt eine Referenz und ein
    // eigenes Spektrum an.
    AudioProcessorEditor* createEditor() override
    {
        if (SystemStats::getEnvironmentVariable ("PB_DEMO", {}) == "1")
            loadDemo();
        return new matchui::Editor (*this, dsp);
    }

    //--- Zustand: gelernte Kurven zusätzlich zu den Parametern ---------------------------------
    void getStateInformation (MemoryBlock& dest) override
    {
        MemoryBlock base;
        pb::Processor::getStateInformation (base);
        auto xml = getXmlFromBinary (base.getData(), (int) base.getSize());
        if (xml == nullptr)
        {
            dest = base;
            return;
        }
        while (auto* old = xml->getChildByName (curvesTag))
            xml->removeChildElement (old, true);

        const auto c = dsp.getCurves();
        auto* e = xml->createNewChildElement (curvesTag);
        if (c.hasRef)
        {
            e->setAttribute ("ref", matcheq::toText (c.ref));
            e->setAttribute ("refName", c.refName);
        }
        if (c.hasOwn)
            e->setAttribute ("own", matcheq::toText (c.own));
        copyXmlToBinary (*xml, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
            if (auto* e = xml->getChildByName (curvesTag))
            {
                matcheq::Curve c;
                if (matcheq::fromText (e->getStringAttribute ("ref"), c))
                    dsp.setCurve (MatchEqDsp::reference, c, e->getStringAttribute ("refName"));
                else
                    dsp.clearCurve (MatchEqDsp::reference);
                if (matcheq::fromText (e->getStringAttribute ("own"), c))
                    dsp.setCurve (MatchEqDsp::own, c);
                else
                    dsp.clearCurve (MatchEqDsp::own);
            }
        pb::Processor::setStateInformation (data, size);
    }

    //--- Sidechain-Bus (wie PB EQ 2) -------------------------------------------------------------
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        const auto& out = layouts.getMainOutputChannelSet();
        if (! (out == AudioChannelSet::mono() || out == AudioChannelSet::stereo()) || layouts.getMainInputChannelSet() != out)
            return false;
        if (layouts.inputBuses.size() > 1)
        {
            const auto& sc = layouts.inputBuses.getReference (1);
            if (! (sc.isDisabled() || sc == AudioChannelSet::mono() || sc == AudioChannelSet::stereo()))
                return false;
        }
        return true;
    }

    bool canAddBus (bool isInput) const override    { return isInput && addingSidechain; }
    bool canRemoveBus (bool) const override         { return false; }

    bool canApplyBusCountChange (bool isInput, bool isAdding, BusProperties& props) override
    {
        if (! (isInput && isAdding && addingSidechain))
            return false;
        props.busName = "Sidechain";
        props.defaultLayout = AudioChannelSet::stereo();
        props.isActivatedByDefault = true;
        return true;
    }

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi) override
    {
        // Sidechain-Kanäle merken und dem Kit nur den Hauptbus geben (es löscht sonst alles über Kanal 2)
        const int n = buffer.getNumSamples();
        sidechain = nullptr;
        if (getBusCount (true) > 1)
            if (auto* bus = getBus (true, 1); bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() > 0)
            {
                const int first = bus->getChannelIndexInProcessBlockBuffer (0);
                const int count = jmin (2, bus->getNumberOfChannels(), buffer.getNumChannels() - first);
                if (count > 0)
                {
                    sidechainView.setDataToReferTo (buffer.getArrayOfWritePointers() + first, count, n);
                    sidechain = &sidechainView;
                }
            }

        const int mainChannels = jmax (getMainBusNumInputChannels(), getMainBusNumOutputChannels());
        AudioBuffer<float> main (buffer.getArrayOfWritePointers(), jmin (mainChannels, buffer.getNumChannels()), n);
        pb::Processor::processBlock (main, midi);
        sidechain = nullptr;
    }
    using pb::Processor::processBlock;

    void prepareDsp (double newSampleRate, int maxBlockSize, int numChannels) override
    {
        const auto s = settings();
        dsp.prime (s);
        dsp.prepare (newSampleRate, maxBlockSize, numChannels);
        setDspLatency (MatchEqDsp::latencyFor (newSampleRate, s.linearPhase));   // schon vor dem ersten Block
    }

    void resetDsp() override { dsp.reset(); }

    void processDsp (AudioBuffer<float>& buffer) override
    {
        dsp.process (buffer, settings(), sidechain);
        setDspLatency (dsp.getLatency());
    }

    /** Kern (gelernte Kurven, Ausgleich) - für Hosts, die das Plugin einbetten, siehe matchDsp() unten. */
    MatchEqDsp& core() noexcept { return dsp; }

private:
    static inline const Identifier curvesTag { "MATCHCURVES" };

    MatchEqDsp::Settings settings() const
    {
        MatchEqDsp::Settings s;
        s.amount = param ("amount");
        s.smoothing = param ("smoothing");
        s.maxBoostDb = param ("boost");
        s.maxCutDb = param ("cut");
        s.lowHz = param ("low");
        s.highHz = param ("high");
        s.linearPhase = roundToInt (param ("phase")) == 1;
        s.outputDb = param ("output");
        return s;
    }

    void loadDemo()
    {
        // eigenes Signal: dunkle Mischung mit etwas Mulm; Referenz: offener, straffer Bass
        matcheq::Curve own, ref;
        for (int p = 0; p < matcheq::numPoints; ++p)
        {
            const double oct = std::log2 (matcheq::pointHz (p) / 1000.0);
            const double tilt = -3.2 * oct;
            const double ripple = 1.2 * std::sin (oct * 5.3) + 0.6 * std::sin (oct * 13.0 + 1.0);
            own[(size_t) p] = (float) (-40.0 + tilt + ripple + 3.0 * std::exp (-std::pow ((oct + 1.7) / 0.5, 2.0)) - 5.0 * std::max (0.0, oct - 2.5));
            ref[(size_t) p] = (float) (-38.0 + tilt + ripple * 0.8 + 2.0 * std::exp (-std::pow ((oct + 3.6) / 0.6, 2.0))
                                       + 3.5 / (1.0 + std::exp (-(oct - 2.0) * 2.5)) - 1.0 * std::exp (-std::pow ((oct + 1.2) / 0.7, 2.0)));
        }
        dsp.setCurve (MatchEqDsp::own, own);
        dsp.setCurve (MatchEqDsp::reference, ref, "Reference Master.wav");
        dsp.prime (settings());   // prepare rechnet die Korrektur sofort
        dsp.prepare (getProcessingSampleRate() > 0.0 ? getProcessingSampleRate() : 48000.0, 512, 2);
    }

    MatchEqDsp dsp;
    bool addingSidechain = false;
    AudioBuffer<float> sidechainView;
    const AudioBuffer<float>* sidechain = nullptr;
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MatchEqProcessor(); }

/** Öffentliche Schnittstelle für Hosts, die Match EQ einbetten (PB Master: der Assistent lernt Kurven direkt im Kern).
    p muss ein MatchEqProcessor sein (z. B. aus createPluginFilter()). */
MatchEqDsp& matchDsp (pb::Processor& p) { return static_cast<MatchEqProcessor&> (p).core(); }
