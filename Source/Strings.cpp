// FH Match EQ: Wörterbuch Englisch/Deutsch (Schlüssel, Englisch, Deutsch). Anleitung: PB Kit\I18N.md.
#include "PbI18n.h"

const pb::i18n::Table& pb::i18n::pluginStrings()
{
    static const Table table {
        // Parameter (Host und Editor)
        { "param.amount",    "Amount",     "Stärke" },
        { "param.smoothing", "Smoothing",  "Glättung" },
        { "param.boost",     "Max Boost",  "Max. Anhebung" },
        { "param.cut",       "Max Cut",    "Max. Absenkung" },
        { "param.low",       "Low Limit",  "Untergrenze" },
        { "param.high",      "High Limit", "Obergrenze" },
        { "param.phase",     "Phase",      "Phase" },
        { "param.output",    "Output",     "Output" },

        // Auswahl (Reihenfolge nie ändern)
        { "choice.phase.minimum", "Minimum", "Minimal" },
        { "choice.phase.linear",  "Linear",  "Linear" },

        // Anzeige
        { "label.learnRef",        "Learn Ref",            "Referenz lernen" },
        { "label.learnOwn",        "Learn Own",            "Eigenes lernen" },
        { "label.clear",           "Clear",                "Löschen" },
        { "label.reference",       "Reference",            "Referenz" },
        { "label.own",             "Own Signal",           "Eigenes Signal" },
        { "label.correction",      "Correction",           "Korrektur" },
        { "label.sourceSidechain", "Reference: sidechain", "Referenz: Sidechain" },
        { "label.sourceFile",      "Reference: {0}",       "Referenz: {0}" },
        { "hint.noRef",       "Drop a reference file here or press Learn Ref while the reference plays into the sidechain",
                              "Referenz-Datei hierher ziehen oder „Referenz lernen“ drücken, während die Referenz in den Sidechain spielt" },
        { "hint.noOwn",       "Press Learn Own while your mix plays",
                              "„Eigenes lernen“ drücken, während dein Mix läuft" },
        { "hint.noSidechain", "No signal at the sidechain - route the reference track there",
                              "Am Sidechain kommt nichts an - die Referenzspur dorthin schicken" },
        { "hint.dropNow",     "Drop to learn the reference",  "Loslassen, um die Referenz zu lernen" },
        { "hint.fileFailed",  "This file could not be read",  "Diese Datei lässt sich nicht lesen" },
        { "hint.fileSilent",  "The file is silent",           "Die Datei ist still" },
        { "tip.learnRef", "Learn the reference spectrum from the sidechain input (press again to stop)",
                          "Referenzspektrum vom Sidechain-Eingang lernen (nochmal drücken zum Anhalten)" },
        { "tip.learnOwn", "Learn the spectrum of the signal on this track (press again to stop)",
                          "Spektrum des Signals dieser Spur lernen (nochmal drücken zum Anhalten)" },
        { "tip.clear",    "Forget both learned spectra", "Beide gelernten Spektren vergessen" },
        { "tip.limits",   "Drag: limit the correction  ·  Shift: fine  ·  Double-click: default",
                          "Ziehen: Korrektur begrenzen  ·  Shift: fein  ·  Doppelklick: Standard" },
        { "tip.phase",    "Minimum: no latency  ·  Linear: no phase shift, adds latency",
                          "Minimal: keine Latenz  ·  Linear: ohne Phasendrehung, mit Latenz" },
        { "label.match",        "Match",       "Übereinstimmung" },
        { "label.maxBoostChip", "Max boost",   "Max. Anhebung" },
        { "label.maxCutChip",   "Max cut",     "Max. Absenkung" },
        { "label.boostKnob",    "Max Boost",   "Anhebung" },
        { "label.cutKnob",      "Max Cut",     "Absenkung" },
        { "hint.footer",  "Drop a reference file onto the display, or press Learn Ref while the reference plays into the sidechain",
                          "Referenz-Datei auf die Anzeige ziehen oder „Referenz lernen“ drücken, während die Referenz in den Sidechain spielt" },

        // Presets
        { "preset.cat.master",         "Master",             "Master" },
        { "preset.cat.range",          "Range",              "Bereich" },
        { "preset.cat.safe",           "Safe",               "Behutsam" },
        { "preset.subtleMatch",        "Subtle Match",       "Leicht angleichen" },
        { "preset.balancedMatch",      "Balanced Match",     "Ausgewogen angleichen" },
        { "preset.fullMatch",          "Full Match",         "Voll angleichen" },
        { "preset.detailedMatch",      "Detailed Match",     "Detailgenau angleichen" },
        { "preset.broadTilt",          "Broad Tilt",         "Nur grobe Neigung" },
        { "preset.lowEndOnly",         "Low End Only",       "Nur Bass" },
        { "preset.midsOnly",           "Mids Only",          "Nur Mitten" },
        { "preset.topEndOnly",         "Top End Only",       "Nur Höhen" },
        { "preset.cutOnly",            "Cut Only",           "Nur absenken" },
        { "preset.gentleLimits",       "Gentle Limits",      "Enge Grenzen" },
        { "preset.transparentLinear",  "Transparent Linear", "Transparent linear" },
    };
    return table;
}
