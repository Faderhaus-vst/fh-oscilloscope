#include "Shapes.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace scope
{
    using namespace juce;

    int Wireframe::numPoints() const
    {
        int n = 0;
        for (auto& s : strokes)
            n += (int) s.size();
        return n;
    }

    void Wireframe::normalise()
    {
        float lo[3] { 1e30f, 1e30f, 1e30f }, hi[3] { -1e30f, -1e30f, -1e30f };
        for (auto& s : strokes)
            for (auto& p : s)
            {
                const float v[3] { p.x, p.y, p.z };
                for (int k = 0; k < 3; ++k)
                {
                    lo[k] = std::min (lo[k], v[k]);
                    hi[k] = std::max (hi[k], v[k]);
                }
            }
        if (lo[0] > hi[0])
            return;
        const float c[3] { 0.5f * (lo[0] + hi[0]), 0.5f * (lo[1] + hi[1]), 0.5f * (lo[2] + hi[2]) };
        // flach: größte Ausdehnung = 1; räumlich: größter Abstand von der Mitte = 1 (bleibt beim Drehen in -1..1)
        float extent = std::max ({ hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], 1.0e-6f }) * 0.5f;
        if (! flat)
        {
            float r2 = 1.0e-12f;
            for (auto& s : strokes)
                for (auto& p : s)
                    r2 = std::max (r2, (p.x - c[0]) * (p.x - c[0]) + (p.y - c[1]) * (p.y - c[1]) + (p.z - c[2]) * (p.z - c[2]));
            extent = std::sqrt (r2);
        }
        for (auto& s : strokes)
            for (auto& p : s)
                p = { (p.x - c[0]) / extent, (p.y - c[1]) / extent, (p.z - c[2]) / extent };
    }

    String Wireframe::toText() const
    {
        String out ("w1");
        out << (flat ? "f" : "d");
        for (auto& s : strokes)
        {
            out << "|";
            for (size_t i = 0; i < s.size(); ++i)
                out << (i > 0 ? " " : "") << String (s[i].x, 4) << "," << String (s[i].y, 4) << "," << String (s[i].z, 4);
        }
        return out;
    }

    Wireframe Wireframe::fromText (const String& text)
    {
        Wireframe w;
        if (! text.startsWith ("w1"))
            return w;
        w.flat = text.substring (2, 3) == "f";
        auto parts = StringArray::fromTokens (text.substring (3), "|", {});
        for (auto& part : parts)
        {
            std::vector<Vec3> stroke;
            for (auto& token : StringArray::fromTokens (part, " ", {}))
            {
                auto xyz = StringArray::fromTokens (token, ",", {});
                if (xyz.size() == 3)
                    stroke.push_back ({ xyz[0].getFloatValue(), xyz[1].getFloatValue(), xyz[2].getFloatValue() });
            }
            if (stroke.size() >= 2)
                w.strokes.push_back (std::move (stroke));
        }
        return w;
    }

    namespace shapes
    {
        namespace
        {
            float dist (const Vec3& a, const Vec3& b)
            {
                return std::sqrt ((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
            }

            std::vector<Vec3> circle (Vec3 centre, float r, int axis, int segments)
            {
                std::vector<Vec3> c;
                for (int i = 0; i <= segments; ++i)
                {
                    const float a = MathConstants<float>::twoPi * (float) i / (float) segments;
                    const float u = r * std::cos (a), v = r * std::sin (a);
                    if (axis == 0)      c.push_back ({ centre.x, centre.y + u, centre.z + v });   // Ebene y/z
                    else if (axis == 1) c.push_back ({ centre.x + u, centre.y, centre.z + v });   // Ebene x/z
                    else                c.push_back ({ centre.x + u, centre.y + v, centre.z });   // Ebene x/y
                }
                return c;
            }
        }

        void orderStrokes (Wireframe& w)
        {
            if (w.strokes.size() < 2)
                return;
            std::vector<std::vector<Vec3>> rest = std::move (w.strokes), ordered;
            ordered.push_back (std::move (rest.front()));
            rest.erase (rest.begin());
            while (! rest.empty())
            {
                const Vec3 end = ordered.back().back();
                size_t best = 0;
                bool reverse = false;
                float bestD = 1e30f;
                for (size_t i = 0; i < rest.size(); ++i)
                {
                    const float a = dist (end, rest[i].front()), b = dist (end, rest[i].back());
                    if (a < bestD) { bestD = a; best = i; reverse = false; }
                    if (b < bestD) { bestD = b; best = i; reverse = true; }
                }
                auto s = std::move (rest[best]);
                rest.erase (rest.begin() + (std::ptrdiff_t) best);
                if (reverse)
                    std::reverse (s.begin(), s.end());
                ordered.push_back (std::move (s));
            }
            w.strokes = std::move (ordered);
        }

        Wireframe fromEdges (const std::vector<Vec3>& v, const std::vector<std::pair<int, int>>& edges)
        {
            Wireframe w;
            const int nv = (int) v.size();
            std::vector<std::vector<int>> adj ((size_t) nv);
            std::vector<bool> used (edges.size(), false);
            for (size_t e = 0; e < edges.size(); ++e)
            {
                const auto [a, b] = edges[e];
                if (a < 0 || b < 0 || a >= nv || b >= nv || a == b)
                {
                    used[e] = true;
                    continue;
                }
                adj[(size_t) a].push_back ((int) e);
                adj[(size_t) b].push_back ((int) e);
            }

            auto freeEdgeAt = [&] (int vertex) -> int
            {
                for (int e : adj[(size_t) vertex])
                    if (! used[(size_t) e])
                        return e;
                return -1;
            };

            int current = -1;
            for (;;)
            {
                // Start: am nächsten Punkt mit freien Kanten, bevorzugt ungerader Grad (weniger Sprünge)
                int start = -1;
                float bestD = 1e30f;
                for (int i = 0; i < nv; ++i)
                {
                    int freeCount = 0;
                    for (int e : adj[(size_t) i])
                        freeCount += used[(size_t) e] ? 0 : 1;
                    if (freeCount == 0)
                        continue;
                    float d = current < 0 ? 0.0f : dist (v[(size_t) current], v[(size_t) i]);
                    if (freeCount % 2 == 1)
                        d -= 0.001f;
                    if (d < bestD)
                    {
                        bestD = d;
                        start = i;
                    }
                }
                if (start < 0)
                    break;

                std::vector<Vec3> stroke { v[(size_t) start] };
                int at = start;
                for (int e = freeEdgeAt (at); e >= 0; e = freeEdgeAt (at))
                {
                    used[(size_t) e] = true;
                    at = edges[(size_t) e].first == at ? edges[(size_t) e].second : edges[(size_t) e].first;
                    stroke.push_back (v[(size_t) at]);
                }
                current = at;
                w.strokes.push_back (std::move (stroke));
            }
            return w;
        }

        Wireframe cube()
        {
            std::vector<Vec3> v;
            for (int i = 0; i < 8; ++i)
                v.push_back ({ (i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f, (i & 4) ? 1.0f : -1.0f });
            std::vector<std::pair<int, int>> e;
            for (int i = 0; i < 8; ++i)
                for (int bit = 1; bit < 8; bit <<= 1)
                    if ((i & bit) == 0)
                        e.push_back ({ i, i | bit });
            auto w = fromEdges (v, e);
            w.normalise();
            return w;
        }

        Wireframe pyramid()
        {
            std::vector<Vec3> v { { -1, -0.8f, -1 }, { 1, -0.8f, -1 }, { 1, -0.8f, 1 }, { -1, -0.8f, 1 }, { 0, 1.0f, 0 } };
            std::vector<std::pair<int, int>> e { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, { 0, 4 }, { 1, 4 }, { 2, 4 }, { 3, 4 } };
            auto w = fromEdges (v, e);
            w.normalise();
            return w;
        }

        Wireframe sphere()
        {
            Wireframe w;
            // Breitenkreise
            for (int i = -2; i <= 2; ++i)
            {
                const float lat = (float) i * 0.5f;   // rad
                w.strokes.push_back (circle ({ 0, std::sin (lat), 0 }, std::cos (lat), 1, 40));
            }
            // Längenkreise
            for (int i = 0; i < 4; ++i)
            {
                const float lon = MathConstants<float>::pi * (float) i / 4.0f;
                std::vector<Vec3> m;
                for (int k = 0; k <= 48; ++k)
                {
                    const float a = MathConstants<float>::twoPi * (float) k / 48.0f;
                    m.push_back ({ std::cos (a) * std::cos (lon), std::sin (a), std::cos (a) * std::sin (lon) });
                }
                w.strokes.push_back (std::move (m));
            }
            orderStrokes (w);
            w.normalise();
            return w;
        }

        Wireframe car()
        {
            // Seitenprofil (x = Länge, Front bei +x; y = Höhe), an beiden Seiten (z = +-0.42) und quer verbunden
            const std::vector<std::pair<float, float>> profile {
                { -1.00f, -0.18f }, { -1.00f, 0.08f }, { -0.80f, 0.14f }, { -0.48f, 0.16f }, { -0.36f, 0.44f },
                { 0.16f, 0.46f }, { 0.42f, 0.18f }, { 0.96f, 0.10f }, { 1.00f, -0.18f },
                { 0.84f, -0.18f }, { 0.40f, -0.18f }, { -0.40f, -0.18f }, { -0.84f, -0.18f } };
            const float zs[2] { -0.42f, 0.42f };
            std::vector<Vec3> v;
            std::vector<std::pair<int, int>> e;
            const int np = (int) profile.size();
            for (int side = 0; side < 2; ++side)
                for (int i = 0; i < np; ++i)
                {
                    v.push_back ({ profile[(size_t) i].first, profile[(size_t) i].second, zs[side] });
                    e.push_back ({ side * np + i, side * np + (i + 1) % np });
                }
            for (int i : { 0, 1, 2, 3, 4, 5, 6, 7, 8 })   // Querkanten an den Ecken oben
                e.push_back ({ i, np + i });

            // Seitenfenster
            const std::vector<std::pair<float, float>> window { { -0.30f, 0.40f }, { 0.12f, 0.41f }, { 0.32f, 0.20f }, { -0.38f, 0.19f } };
            for (int side = 0; side < 2; ++side)
            {
                const int base = (int) v.size();
                for (auto& p : window)
                    v.push_back ({ p.first, p.second, zs[side] * 1.001f });
                for (int i = 0; i < 4; ++i)
                    e.push_back ({ base + i, base + (i + 1) % 4 });
            }

            auto w = fromEdges (v, e);
            // Räder: Kreise an beiden Seiten
            for (float x : { -0.62f, 0.62f })
                for (float z : zs)
                {
                    w.strokes.push_back (circle ({ x, -0.18f, z * 1.02f }, 0.2f, 2, 28));
                    w.strokes.push_back (circle ({ x, -0.18f, z * 1.02f }, 0.09f, 2, 16));
                }
            orderStrokes (w);
            w.normalise();
            return w;
        }

        Wireframe fromPath (const Path& path, int maxPoints)
        {
            Wireframe w;
            w.flat = true;
            const auto bounds = path.getBounds();
            const float size = std::max ({ bounds.getWidth(), bounds.getHeight(), 1.0e-3f });
            for (float tolerance = size * 0.002f; tolerance < size; tolerance *= 1.6f)
            {
                w.strokes.clear();
                std::vector<Vec3> stroke;
                PathFlatteningIterator it (path, {}, tolerance);
                while (it.next())
                {
                    if (stroke.empty() || it.subPathIndex == 0 || stroke.back().x != it.x1 || stroke.back().y != -it.y1)
                    {
                        if (stroke.size() >= 2)
                            w.strokes.push_back (std::move (stroke));
                        stroke.clear();
                        stroke.push_back ({ it.x1, -it.y1, 0.0f });
                    }
                    stroke.push_back ({ it.x2, -it.y2, 0.0f });
                    if (it.closesSubPath)
                    {
                        if (stroke.size() >= 2)
                            w.strokes.push_back (std::move (stroke));
                        stroke.clear();
                    }
                }
                if (stroke.size() >= 2)
                    w.strokes.push_back (std::move (stroke));
                if (w.numPoints() <= maxPoints)
                    break;
            }
            orderStrokes (w);
            w.normalise();
            return w;
        }

        Wireframe text (const String& text)
        {
            const auto t = text.trim().substring (0, 24);
            if (t.isEmpty())
                return {};
            GlyphArrangement glyphs;
            glyphs.addLineOfText (Font (FontOptions ("Arial", 100.0f, Font::bold)), t, 0.0f, 0.0f);
            Path p;
            glyphs.createPath (p);
            return fromPath (p, 2400);
        }

        Wireframe fromSvg (const String& svgText)
        {
            auto drawable = Drawable::createFromSVGString (svgText);
            if (drawable == nullptr)
                return {};
            auto path = drawable->getOutlineAsPath();
            if (path.isEmpty())
                return {};
            return fromPath (path, 3000);
        }

        Wireframe fromObj (const String& objText)
        {
            std::vector<Vec3> v;
            std::set<std::pair<int, int>> edgeSet;
            auto index = [&v] (const String& token) -> int
            {
                const int i = token.upToFirstOccurrenceOf ("/", false, false).getIntValue();
                return i > 0 ? i - 1 : (int) v.size() + i;
            };
            for (auto line : StringArray::fromLines (objText))
            {
                line = line.trim();
                auto tokens = StringArray::fromTokens (line, " \t", {});
                tokens.removeEmptyStrings();
                if (tokens.isEmpty())
                    continue;
                if (tokens[0] == "v" && tokens.size() >= 4)
                    v.push_back ({ tokens[1].getFloatValue(), tokens[2].getFloatValue(), tokens[3].getFloatValue() });
                else if ((tokens[0] == "f" || tokens[0] == "l") && tokens.size() >= 3)
                {
                    const bool closed = tokens[0] == "f";
                    const int n = tokens.size() - 1;
                    for (int k = 0; k < (closed ? n : n - 1); ++k)
                    {
                        int a = index (tokens[1 + k]), b = index (tokens[1 + (k + 1) % n]);
                        if (a > b)
                            std::swap (a, b);
                        edgeSet.insert ({ a, b });
                    }
                }
            }
            if (v.empty() || edgeSet.empty() || edgeSet.size() > 6000)
                return {};
            std::vector<std::pair<int, int>> edges (edgeSet.begin(), edgeSet.end());
            auto w = fromEdges (v, edges);
            bool flat = true;
            for (auto& p : v)
                flat = flat && std::abs (p.z - v.front().z) < 1.0e-6f;
            w.flat = flat;
            if (flat)
                for (auto& s : w.strokes)
                    for (auto& p : s)
                        p.z = 0.0f;
            w.normalise();
            return w;
        }

        Wireframe load (const File& file, String& errorKey)
        {
            errorKey = {};
            if (! file.existsAsFile() || file.getSize() > 8 * 1024 * 1024)
            {
                errorKey = "gen.loadFailed";
                return {};
            }
            const auto text = file.loadFileAsString();
            Wireframe w;
            if (file.hasFileExtension ("svg"))
                w = fromSvg (text);
            else if (file.hasFileExtension ("obj"))
                w = fromObj (text);
            if (w.empty())
                errorKey = "gen.loadFailed";
            return w;
        }
    }
}
