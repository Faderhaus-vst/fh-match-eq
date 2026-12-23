#pragma once

// FH Match EQ im Look der FH Profi-Linie (kit/FhPro.h). Vorlage: profi-linie-handoff, Abschnitt "FH Match EQ",
// mockups/quelle/MatchEQ.dc.html (Maße in Design-Pixeln des Inhalts 960 x 520).
//
//   Anzeige   über die volle Breite: Referenz gestrichelt, eigenes Signal in Orange-Gold, Korrektur in Akzent mit Fläche
//             zur 0-Linie; Max boost / Max cut als waagerechte, Low / High Limit als senkrechte Linien mit Chips (ziehbar);
//             oben LEARN REF, LEARN OWN, CLEAR, Legende und MATCH (Übereinstimmung). Referenz-Datei per Drag & Drop.
//   Konsole   (152 hoch) Amount als Ring, Smoothing, Max Boost, Max Cut, Low Limit, High Limit, Phase (Pillen), Output

#include "FhPro.h"
#include "MatchEqDsp.h"
#include "FhSmooth.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <functional>

namespace matchui
{
    namespace pro = pb::pro;

    constexpr float H = (float) pro::Editor::contentH, consoleH = 152.0f, consoleTop = H - consoleH;
    constexpr float plotL = 18.0f, plotR = 908.0f, plotT = 44.0f, plotB = 352.0f, zeroY = 198.0f, pxPerDb = 12.3f;

    inline float xFor (double hz)    { return plotL + (float) (std::log (hz / 20.0) / std::log (1000.0)) * (plotR - plotL); }
    inline double hzFor (float x)    { return 20.0 * std::pow (1000.0, (double) ((x - plotL) / (plotR - plotL))); }
    inline float yFor (float db)     { return zeroY - db * pxPerDb; }

    //==============================================================================
    class Display : public juce::Component,
                    public juce::SettableTooltipClient,
                    public juce::FileDragAndDropTarget
    {
    public:
        Display (juce::AudioProcessorValueTreeState& p, MatchEqDsp& d)
            : dsp (d), boost (p, "boost"), cut (p, "cut"), low (p, "low"), high (p, "high")
        {
            formats.registerBasicFormats();
            curves = dsp.getCurves();
        }

        int frame = 0;

        void update()
        {
            curves = dsp.getCurves();
            if (dsp.isLearning (MatchEqDsp::reference) || dsp.isLearning (MatchEqDsp::own))
                message = {};
            ++frame;
            repaint();
        }

        bool hitTest (int, int y) override   { return (float) y < consoleTop; }

        //--- Datei als Referenz --------------------------------------------------------
        bool isInterestedInFileDrag (const juce::StringArray& files) override
        {
            for (auto& f : files)
                if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg;m4a;wma"))
                    return true;
            return false;
        }

        void fileDragEnter (const juce::StringArray&, int, int) override  { dragOver = true; repaint(); }
        void fileDragExit (const juce::StringArray&) override              { dragOver = false; repaint(); }

        void filesDropped (const juce::StringArray& files, int, int) override
        {
            dragOver = false;
            for (auto& f : files)
                if (loadReference (juce::File (f)))
                    break;
            update();
        }

        /** Referenz aus einer Audiodatei lernen (höchstens die ersten 10 Minuten). */
        bool loadReference (const juce::File& file)
        {
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
            if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
            {
                message = pb::tr ("hint.fileFailed");
                return false;
            }
            juce::MouseCursor::showWaitCursor();
            const juce::ScopeGuard restore { [] { juce::MouseCursor::hideWaitCursor(); } };
            SpectrumLearner learner;
            learner.prepare (reader->sampleRate);
            const int channels = (int) juce::jlimit (1u, 2u, reader->numChannels);
            const juce::int64 total = juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 600.0));
            juce::AudioBuffer<float> chunk (channels, 65536);
            for (juce::int64 pos = 0; pos < total; pos += chunk.getNumSamples())
            {
                const int len = (int) juce::jmin ((juce::int64) chunk.getNumSamples(), total - pos);
                reader->read (&chunk, 0, len, pos, true, channels > 1);
                learner.push (chunk.getArrayOfReadPointers(), channels, len);
            }
            matcheq::Curve c;
            if (! learner.curve (c))
            {
                message = pb::tr ("hint.fileSilent");
                return false;
            }
            dsp.setLearning (MatchEqDsp::reference, false);
            dsp.setCurve (MatchEqDsp::reference, c, file.getFileName());
            message = {};
            return true;
        }

        //--- Zeichnen ------------------------------------------------------------------
        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto acc = look.acc();
            const auto lineC = look.dark ? pro::mix (juce::Colours::white, acc, 0.5f) : acc;
            const auto ownC = look.dark ? juce::Colour (0xfff4b66a) : juce::Colour (0xff955a10);
            const auto refC = look.dark ? juce::Colour (220, 224, 230).withAlpha (0.6f) : juce::Colour (40, 44, 50).withAlpha (0.55f);
            const bool hasBoth = curves.hasRef && curves.hasOwn;

            //--- Raster
            static const double gridHz[] = { 50, 100, 200, 500, 1000, 2000, 5000, 10000 };
            static const char* gridText[] = { "50", "100", "200", "500", "1k", "2k", "5k", "10k" };
            const auto sf = pro::font (10.0f, pro::Weight::semiBold, 0.0f, true);
            for (int i = 0; i < 8; ++i)
            {
                const auto f = gridHz[i];
                g.setColour (f == 100 || f == 1000 || f == 10000 ? T.grid2 : T.grid);
                g.fillRect (juce::Rectangle<float> (xFor (f) - 0.5f, plotT, 1.0f, plotB - plotT));
                pro::drawText (g, gridText[i], { xFor (f) + 4.0f, 356.0f, 40.0f, pro::lineHeight (10.0f) }, sf, T.faint,
                               juce::Justification::centredLeft);
            }
            for (int db : { 12, 6, 0, -6, -12 })
            {
                g.setColour (db != 0 ? T.grid : T.grid2);
                g.fillRect (juce::Rectangle<float> (plotL, yFor ((float) db) - 0.5f, plotR - plotL, 1.0f));
                const auto text = db == 0 ? juce::String ("0") : pro::fmt::realMinus ((db > 0 ? "+" : "-") + juce::String (std::abs (db)));
                pro::drawText (g, text, { 900.0f, yFor ((float) db) - 7.0f, 40.0f, pro::lineHeight (10.0f) }, sf, T.faint,
                               juce::Justification::centredRight);
            }

            //--- außerhalb Low/High abgedunkelt
            const float xl = xFor (low.plain()), xh = xFor (high.plain());
            g.setColour (look.dark ? juce::Colours::black.withAlpha (0.35f) : juce::Colours::white.withAlpha (0.55f));
            g.fillRect (juce::Rectangle<float> (plotL, plotT, juce::jmax (0.0f, xl - plotL), plotB - plotT));
            g.fillRect (juce::Rectangle<float> (xh, plotT, juce::jmax (0.0f, plotR - xh), plotB - plotT));

            //--- Grenzen Max boost / Max cut gestrichelt
            {
                juce::Path lim, dashed;
                lim.startNewSubPath (plotL, yFor (juce::jmin (12.0f, boost.plain())));
                lim.lineTo (plotR, yFor (juce::jmin (12.0f, boost.plain())));
                lim.startNewSubPath (plotL, yFor (-juce::jmin (12.0f, cut.plain())));
                lim.lineTo (plotR, yFor (-juce::jmin (12.0f, cut.plain())));
                const float d[] = { 6.0f, 5.0f };
                juce::PathStrokeType (1.2f).createDashedStroke (dashed, lim, d, 2);
                g.setColour (acc.withAlpha (0.7f));
                g.fillPath (dashed);
            }

            //--- Spektren: auf ihren Pegel bezogen, Neigung 3 dB/Okt ausgeglichen, halbe Skala der Korrektur
            g.saveState();
            g.reduceClipRegion (juce::Rectangle<int> ((int) plotL, (int) plotT, (int) (plotR - plotL), (int) (plotB - plotT)));
            const auto spectrum = [&] (const matcheq::Curve& c)
            {
                matcheq::Curve s;
                matcheq::smooth (c, 1.0 / 6.0, s);
                const float level = matcheq::referenceLevel (s);
                std::vector<float> ys, scratch;
                for (float x = plotL; x <= plotR + 0.01f; x += 3.0f)
                {
                    const double hz = hzFor (x);
                    const float db = (matcheq::curveAt (s, hz) - level + 3.0f * (float) std::log2 (hz / 1000.0)) * 0.5f;
                    ys.push_back (juce::jlimit (plotT - 4.0f, plotB + 4.0f, yFor (db)));
                }
                pb::smooth::gaussian (ys, 1.5f, scratch);
                std::vector<juce::Point<float>> pts;
                for (size_t i = 0; i < ys.size(); ++i)
                    pts.push_back ({ plotL + 3.0f * (float) i, ys[i] });
                juce::Path path;
                pb::smooth::addCurve (path, pts);
                return path;
            };
            if (curves.hasRef)
            {
                juce::Path dashed;
                const float d[] = { 5.0f, 4.0f };
                juce::PathStrokeType (1.6f).createDashedStroke (dashed, spectrum (curves.ref), d, 2);
                g.setColour (refC);
                g.fillPath (dashed);
            }
            if (curves.hasOwn)
            {
                g.setColour (ownC);
                g.strokePath (spectrum (curves.own), juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }

            //--- Korrektur
            if (hasBoth)
            {
                std::vector<juce::Point<float>> pts;
                for (float x = plotL; x <= plotR + 0.01f; x += 4.0f)
                    pts.push_back ({ x, juce::jlimit (plotT - 4.0f, plotB + 4.0f, yFor (matcheq::curveAt (curves.correction, hzFor (x)))) });
                juce::Path corr;
                pb::smooth::addCurve (corr, pts);
                juce::Path fill (corr);
                fill.lineTo (plotR, zeroY);
                fill.lineTo (plotL, zeroY);
                fill.closeSubPath();
                const auto fb = fill.getBounds();
                const float op = look.dark ? 0.32f : 0.24f;
                juce::ColourGradient grad (acc.withAlpha (op), 0.0f, fb.getY(), acc.withAlpha (op), 0.0f, juce::jmax (fb.getY() + 1.0f, fb.getBottom()), false);
                grad.addColour (0.5, acc.withAlpha (0.04f));
                g.setGradientFill (grad);
                g.fillPath (fill);
                g.setColour (acc.withAlpha (0.16f));
                g.strokePath (corr, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (lineC);
                g.strokePath (corr, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }

            //--- Bereich Low/High
            g.setColour (acc);
            g.fillRect (juce::Rectangle<float> (xl - 0.75f, plotT, 1.5f, plotB - plotT));
            g.fillRect (juce::Rectangle<float> (xh - 0.75f, plotT, 1.5f, plotB - plotT));
            g.restoreState();

            //--- Griffe (Chips)
            for (int h = 0; h < 4; ++h)
            {
                const auto r = handleBox (h);
                g.setColour (look.dark ? juce::Colour (0xff16181b) : juce::Colours::white);
                g.fillRoundedRectangle (r, 10.0f);
                g.setColour (acc.withAlpha (h == hot || h == dragging ? 1.0f : 0.9f));
                g.drawRoundedRectangle (r.reduced (0.5f), 9.5f, h == hot || h == dragging ? 1.5f : 1.0f);
                pro::drawText (g, handleText (h), r, pro::font (10.5f, pro::Weight::bold, 0.0f, true), T.text);
            }

            //--- Lernen / Löschen oben links
            for (int b = 0; b < 3; ++b)
            {
                const auto r = buttonBox (b);
                const bool on = b < 2 && dsp.isLearning (b == 0 ? MatchEqDsp::reference : MatchEqDsp::own);
                const bool done = b < 2 && (b == 0 ? curves.hasRef : curves.hasOwn);
                g.setColour (on ? look.A (look.dark ? 0.16f : 0.12f) : b == 2 ? juce::Colours::transparentBlack : T.ctrl);
                g.fillRoundedRectangle (r, 13.0f);
                g.setColour (on ? acc : T.line2);
                g.drawRoundedRectangle (r.reduced (0.5f), 12.5f, 1.0f);
                auto inner = r.reduced (12.0f, 0.0f);
                if (b < 2)
                {
                    const auto dot = inner.removeFromLeft (6.0f).withSizeKeepingCentre (6.0f, 6.0f);
                    if (on)
                    {
                        g.setColour (acc.withAlpha (0.45f));
                        g.fillEllipse (dot.expanded (2.5f));
                        g.setColour (acc);
                        g.fillEllipse (dot);
                    }
                    else
                    {
                        g.setColour (done ? acc : T.faint);
                        g.drawEllipse (dot.reduced (0.75f), 1.5f);
                    }
                    inner.removeFromLeft (7.0f);
                    if (on)   // Fortschritt: läuft durch, solange gelernt wird
                    {
                        const float p = (float) (frame % 60) / 60.0f;
                        g.setColour (acc);
                        g.fillRoundedRectangle ({ r.getX() + 10.0f, r.getBottom() - 5.0f, p * (r.getWidth() - 20.0f), 2.0f }, 1.0f);
                    }
                }
                pro::drawText (g, buttonText (b), inner, buttonFont(), on ? (look.dark ? acc : T.text) : T.muted, juce::Justification::centredLeft);
            }

            //--- Legende und MATCH oben rechts
            {
                const auto lf = pro::font (10.5f, pro::Weight::bold, 0.1f);
                float x = 960.0f - 14.0f;
                juce::String matchText = pro::upper (pb::tr ("label.match")) + " " + (hasBoth ? pro::fmt::percent ((float) matchPercent()) : juce::String::charToString ((juce::juce_wchar) 0x2013));
                const auto mf = pro::font (10.5f, pro::Weight::bold, 0.12f, true);
                const float mw = std::ceil (pro::textWidth (mf, matchText) + 20.0f);
                const auto chip = juce::Rectangle<float> (x - mw, 14.0f, mw, 22.0f);
                g.setColour (look.A (look.dark ? 0.16f : 0.12f));
                g.fillRoundedRectangle (chip, 11.0f);
                g.setColour (acc);
                g.drawRoundedRectangle (chip.reduced (0.5f), 10.5f, 1.0f);
                pro::drawText (g, matchText, chip, mf, look.dark ? acc : T.text);
                x = chip.getX() - 14.0f;

                const struct { const char* key; int kind; } items[] = { { "label.correction", 2 }, { "label.own", 1 }, { "label.reference", 0 } };
                for (auto& it : items)
                {
                    const auto text = pro::upper (pb::tr (it.key));
                    const float tw = std::ceil (pro::textWidth (lf, text)) + 1.0f;
                    pro::drawText (g, text, { x - tw, 14.0f, tw, 22.0f }, lf, T.muted, juce::Justification::centredLeft);
                    const float sx = x - tw - 6.0f - 14.0f, cy = 25.0f;
                    if (it.kind == 0)
                    {
                        g.setColour (refC);
                        for (float dx = 0.0f; dx < 14.0f; dx += 6.0f)
                            g.fillRect (juce::Rectangle<float> (sx + dx, cy - 1.0f, juce::jmin (3.0f, 14.0f - dx), 2.0f));
                    }
                    else
                    {
                        g.setColour (it.kind == 1 ? ownC : acc);
                        const float hh = it.kind == 1 ? 2.0f : 3.0f;
                        g.fillRoundedRectangle ({ sx, cy - hh * 0.5f, 14.0f, hh }, hh * 0.5f);
                    }
                    x = sx - 14.0f;
                }
            }

            //--- Quelle der Referenz unten links, Hinweis in der Mitte
            {
                juce::String source;
                if (dsp.isLearning (MatchEqDsp::reference))
                    source = pb::tr ("label.sourceSidechain");
                else if (curves.hasRef)
                    source = curves.refName.isNotEmpty() ? pb::tr ("label.sourceFile", curves.refName) : pb::tr ("label.sourceSidechain");
                if (source.isNotEmpty())
                    pro::drawText (g, source, { plotL + 6.0f, plotB - 44.0f, 400.0f, 16.0f }, pro::font (11.0f, pro::Weight::semiBold), T.faint,
                                   juce::Justification::centredLeft);
            }
            juce::String hint = message;
            if (hint.isEmpty())
            {
                if (dsp.isLearning (MatchEqDsp::reference) && ! dsp.sidechainActive())
                    hint = pb::tr ("hint.noSidechain");
                else if (! curves.hasRef && ! dsp.isLearning (MatchEqDsp::reference))
                    hint = pb::tr ("hint.noRef");
                else if (! curves.hasOwn && ! dsp.isLearning (MatchEqDsp::own))
                    hint = pb::tr ("hint.noOwn");
            }
            if (dragOver)
                hint = pb::tr ("hint.dropNow");
            if (hint.isNotEmpty())
            {
                const auto hf = pro::font (13.0f, pro::Weight::semiBold);
                const float w = juce::jmin (760.0f, std::ceil (pro::textWidth (hf, hint)) + 28.0f);
                const auto box = juce::Rectangle<float> (w, 30.0f).withCentre ({ (plotL + plotR) * 0.5f, 130.0f });
                g.setColour (look.dark ? juce::Colour (0xff16181b).withAlpha (0.9f) : juce::Colours::white.withAlpha (0.9f));
                g.fillRoundedRectangle (box, 15.0f);
                g.setColour (dragOver ? acc : T.line2);
                g.drawRoundedRectangle (box.reduced (0.5f), 14.5f, 1.0f);
                pro::drawText (g, hint, box.reduced (14.0f, 0.0f), hf, dragOver ? (look.dark ? acc : T.text) : T.muted);
            }
            if (dragOver)
            {
                g.setColour (acc.withAlpha (0.8f));
                g.drawRoundedRectangle (juce::Rectangle<float> (plotL, plotT, plotR - plotL, plotB - plotT).reduced (1.0f), 8.0f, 1.5f);
            }
        }

        //--- Maus ----------------------------------------------------------------------
        void mouseMove (const juce::MouseEvent& e) override
        {
            const int h = handleAt (e.position);
            if (h != hot)
            {
                hot = h;
                repaint();
            }
            setMouseCursor (h < 0 ? (buttonAt (e.position) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor)
                                  : h < 2 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::LeftRightResizeCursor);
        }

        void mouseExit (const juce::MouseEvent&) override   { hot = -1; repaint(); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            dragging = handleAt (e.position);
            if (dragging >= 0)
            {
                auto& p = ref (dragging);
                startValue = p.value01();
                p.begin();
            }
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging < 0)
                return;
            auto& p = ref (dragging);
            const bool fine = e.mods.isShiftDown();
            if (dragging < 2)   // Boost: hoch = mehr, Cut: runter = mehr; 148 px = voller Weg
            {
                const float dy = (float) e.getDistanceFromDragStartY() * (dragging == 0 ? -1.0f : 1.0f);
                p.set01 (startValue + pro::interact::dragDelta (dy, 148.0f, fine));
            }
            else
                p.set01 (startValue + pro::interact::dragDelta ((float) e.getDistanceFromDragStartX(), plotR - plotL, fine));
            repaint();
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (dragging >= 0)
            {
                ref (dragging).end();
                dragging = -1;
                repaint();
                return;
            }
            if (! e.mouseWasClicked())
                return;
            const int b = buttonAt (e.position);
            if (b == 0 || b == 1)
            {
                const auto t = b == 0 ? MatchEqDsp::reference : MatchEqDsp::own;
                dsp.setLearning (t, ! dsp.isLearning (t));
            }
            else if (b == 2)
            {
                dsp.setLearning (MatchEqDsp::reference, false);
                dsp.setLearning (MatchEqDsp::own, false);
                dsp.clearCurve (MatchEqDsp::reference);
                dsp.clearCurve (MatchEqDsp::own);
            }
            update();
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (const int h = handleAt (e.position); h >= 0)
                ref (h).reset();
        }

        juce::String getTooltip() override
        {
            const auto p = getMouseXYRelative().toFloat();
            switch (buttonAt (p))
            {
                case 0: return pb::tr ("tip.learnRef");
                case 1: return pb::tr ("tip.learnOwn");
                case 2: return pb::tr ("tip.clear");
                default: break;
            }
            if (handleAt (p) >= 0)
                return pb::tr ("tip.limits");
            return {};
        }

    private:
        static juce::Font buttonFont()   { return pro::font (10.5f, pro::Weight::bold, 0.14f); }

        juce::String buttonText (int b) const
        {
            return pro::upper (pb::tr (b == 0 ? "label.learnRef" : b == 1 ? "label.learnOwn" : "label.clear"));
        }

        juce::Rectangle<float> buttonBox (int b) const
        {
            float x = 14.0f;
            for (int i = 0; i <= b; ++i)
            {
                const float w = std::ceil (24.0f + (i < 2 ? 13.0f : 0.0f) + pro::textWidth (buttonFont(), buttonText (i)));
                if (i == b)
                    return { x, 10.0f, w, 26.0f };
                x += w + 8.0f;
            }
            return {};
        }

        int buttonAt (juce::Point<float> p) const
        {
            for (int b = 0; b < 3; ++b)
                if (buttonBox (b).contains (p))
                    return b;
            return -1;
        }

        pro::ParamRef& ref (int h)   { return h == 0 ? boost : h == 1 ? cut : h == 2 ? low : high; }

        juce::String handleText (int h) const
        {
            switch (h)
            {
                case 0:  return pb::tr ("label.maxBoostChip") + " " + boost.text();
                case 1:  return pb::tr ("label.maxCutChip") + " " + cut.text();
                case 2:  return low.text();
                default: return high.text();
            }
        }

        juce::Rectangle<float> handleBox (int h) const
        {
            const auto text = handleText (h);
            const float w = std::ceil (pro::textWidth (pro::font (10.5f, pro::Weight::bold, 0.0f, true), text) + 18.0f);
            juce::Point<float> c;
            switch (h)
            {
                case 0:  c = { 230.0f, yFor (juce::jmin (12.0f, boost.plain())) }; break;
                case 1:  c = { 230.0f, yFor (-juce::jmin (12.0f, cut.plain())) }; break;
                case 2:  c = { juce::jmax (60.0f, xFor (low.plain())), 336.0f }; break;
                default: c = { juce::jmin (870.0f, xFor (high.plain())), 336.0f }; break;
            }
            return juce::Rectangle<float> (w, 20.0f).withCentre (c);
        }

        int handleAt (juce::Point<float> p) const
        {
            for (int h = 3; h >= 0; --h)
                if (handleBox (h).expanded (2.0f).contains (p))
                    return h;
            // Linien selbst
            if (std::abs (p.x - xFor (low.plain())) < 4.0f && p.y > plotT && p.y < plotB)   return 2;
            if (std::abs (p.x - xFor (high.plain())) < 4.0f && p.y > plotT && p.y < plotB)  return 3;
            if (std::abs (p.y - yFor (juce::jmin (12.0f, boost.plain()))) < 4.0f && p.x > plotL && p.x < plotR)  return 0;
            if (std::abs (p.y - yFor (-juce::jmin (12.0f, cut.plain()))) < 4.0f && p.x > plotL && p.x < plotR)   return 1;
            return -1;
        }

        /** Übereinstimmung nach der Korrektur: mittlere Restabweichung (Referenz - eigenes - Korrektur, je auf den Pegel
            bezogen) über 40 Punkte von 20 Hz bis 20 kHz; 0 dB = 99 %, je dB 9 % weniger (wie im Mockup). */
        int matchPercent() const
        {
            matcheq::Curve r, o;
            matcheq::smooth (curves.ref, 1.0 / 6.0, r);
            matcheq::smooth (curves.own, 1.0 / 6.0, o);
            const float lr = matcheq::referenceLevel (r), lo = matcheq::referenceLevel (o);
            double sum = 0.0;
            for (int i = 0; i < 40; ++i)
            {
                const double hz = 20.0 * std::pow (1000.0, (double) i / 40.0);
                sum += std::abs ((matcheq::curveAt (r, hz) - lr) - (matcheq::curveAt (o, hz) - lo) - matcheq::curveAt (curves.correction, hz));
            }
            return juce::jlimit (0, 99, juce::roundToInt (100.0 - sum / 40.0 * 9.0));
        }

        MatchEqDsp& dsp;
        pro::ParamRef boost, cut, low, high;
        juce::AudioFormatManager formats;
        MatchEqDsp::Curves curves;
        juce::String message;
        bool dragOver = false;
        int hot = -1, dragging = -1;
        float startValue = 0.0f;
    };

    //==============================================================================
    /** Beschriftung "Phase" über den Pillen. */
    class Caption : public juce::Component
    {
    public:
        explicit Caption (juce::String k) : key (std::move (k))   { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override
        {
            pro::drawText (g, pro::upper (pb::tr (key)), getLocalBounds().toFloat(), pro::font (10.5f, pro::Weight::bold, 0.13f),
                           pro::lookOf (*this).tokens().muted);
        }
        juce::String key;
    };

    //==============================================================================
    class Editor : public pro::Editor
    {
    public:
        Editor (pb::Processor& p, MatchEqDsp& d)
            : pro::Editor (p, pro::accentFor ("Match EQ")), display (p.params, d),
              amount (p.params, "amount"),
              smoothing (p.params, "smoothing", 64), boost (p.params, "boost", 58), cut (p.params, "cut", 58),
              low (p.params, "low", 58), high (p.params, "high", 58), output (p.params, "output", 52),
              phase (p.params, "phase", 22, 10, 11.0f), phaseCaption ("param.phase")
        {
            auto& c = content();
            c.addAndMakeVisible (display);
            c.addAndMakeVisible (shade);
            for (juce::Component* comp : std::initializer_list<juce::Component*> { &amount, &smoothing, &boost, &cut, &low, &high, &output,
                                                                                   &phaseCaption, &phase })
                c.addAndMakeVisible (comp);
            phase.setTooltipKey ("tip.phase");
            boost.setCaptionKey ("label.boostKnob");   // kürzer als der Parametername (Deutsch: Platz zwischen den Reglern)
            cut.setCaptionKey ("label.cutKnob");
            setHintKey ("hint.footer");
            layoutContent();
            tick();
        }

    protected:
        void layoutContent() override
        {
            const int top = (int) consoleTop;
            display.setBounds (0, 0, designW, contentH);
            shade.setBounds (0, top, designW, (int) consoleH);
            amount.setTopCentre (92, top + 2);
            const auto knob = [top] (pro::Knob& k, int x, int size) { k.setTopCentre (x, top + 58 - (size + 12) / 2); };
            knob (smoothing, 230, 64);
            knob (boost, 350, 58);
            knob (cut, 456, 58);
            knob (low, 576, 58);
            knob (high, 682, 58);
            knob (output, 908, 52);
            const int capH = (int) std::ceil (pro::lineHeight (10.5f));
            phaseCaption.setBounds (812 - 60, top + 26, 120, capH);
            const int pw = phase.preferredSize().x;
            phase.setBounds (812 - pw / 2, top + 26 + capH + 6, pw, 22);
        }

        void tick() override
        {
            display.update();
        }

    private:
        Display display;
        pro::ConsoleShade shade;
        pro::RingKnob amount;
        pro::Knob smoothing, boost, cut, low, high, output;
        pro::Pills phase;
        Caption phaseCaption;
    };
}
