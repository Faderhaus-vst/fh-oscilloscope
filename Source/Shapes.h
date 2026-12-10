#pragma once

// FH Oscilloscope: Drahtgitter-Formen für den Generator. Eine Form ist eine Liste von Linienzügen (3D, z = 0 bei
// flachen Formen), normiert auf -1..1 (Mitte im Ursprung; flach: größte Ausdehnung 1, räumlich: Radius 1, damit
// die Form beim Drehen nie über 1 hinausgeht). Die Reihenfolge ist schon so
// sortiert, dass der Strahl möglichst wenig springen muss.

#include <juce_graphics/juce_graphics.h>
#include <memory>
#include <vector>

namespace scope
{
    struct Vec3
    {
        float x = 0, y = 0, z = 0;
    };

    struct Wireframe
    {
        std::vector<std::vector<Vec3>> strokes;
        bool flat = false;   // 2D (Text, SVG)

        int numPoints() const;
        bool empty() const    { return numPoints() < 2; }

        /** Mitte in den Ursprung, größte Ausdehnung auf 1. */
        void normalise();

        /** Für den Plugin-Zustand: Text <-> Form. */
        juce::String toText() const;
        static Wireframe fromText (const juce::String&);
    };

    enum class ShapeKind { cube = 0, pyramid, sphere, car, text, custom };

    namespace shapes
    {
        Wireframe cube();
        Wireframe pyramid();
        Wireframe sphere();
        Wireframe car();
        /** Text in einer Schrift (Umrisse der Buchstaben). Braucht juce_graphics (Schriften). */
        Wireframe text (const juce::String& text);
        /** SVG-Pfade (alle Umrisse der Zeichnung). Leer bei Fehler. */
        Wireframe fromSvg (const juce::String& svgText);
        /** OBJ: Kanten aus "f"- und "l"-Zeilen. Leer bei Fehler. */
        Wireframe fromObj (const juce::String& objText);
        /** Datei laden (.svg oder .obj), errorOut bekommt einen Schlüssel des Wörterbuchs. */
        Wireframe load (const juce::File&, juce::String& errorKey);

        /** Aus Ecken und Kanten Linienzüge bauen (Kanten verketten, Sprünge minimieren). */
        Wireframe fromEdges (const std::vector<Vec3>& vertices, const std::vector<std::pair<int, int>>& edges);

        /** Umrisse eines juce::Path (y nach oben), auf höchstens maxPoints Punkte. */
        Wireframe fromPath (const juce::Path&, int maxPoints = 3000);

        /** Linienzüge so ordnen (und umdrehen), dass die Sprünge zwischen ihnen kurz sind. */
        void orderStrokes (Wireframe&);
    }
}
