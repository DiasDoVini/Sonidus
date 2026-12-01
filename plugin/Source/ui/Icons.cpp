#include "Icons.h"

namespace sonidus::Icons
{

namespace
{
    struct Shape
    {
        juce::Path stroke; // outlined
        juce::Path fill;   // solid
    };

    void line (juce::Path& p, float x1, float y1, float x2, float y2)
    {
        p.startNewSubPath (x1, y1);
        p.lineTo (x2, y2);
    }

    void poly (juce::Path& p, std::initializer_list<float> xy, bool close = false)
    {
        auto it = xy.begin();
        p.startNewSubPath (it[0], it[1]);
        for (size_t i = 2; i + 1 < xy.size(); i += 2)
            p.lineTo (it[i], it[i + 1]);
        if (close)
            p.closeSubPath();
    }

    void circle (juce::Path& p, float cx, float cy, float r) { p.addEllipse (cx - r, cy - r, r * 2, r * 2); }

    void note (juce::Path& s, juce::Path& f, float x, float y)
    {
        // A quaver: head at (x, y), stem up to y - 12, flag.
        f.addEllipse (x - 3.2f, y - 2.4f, 6.4f, 4.8f);
        line (s, x + 3.0f, y, x + 3.0f, y - 13.0f);
        s.startNewSubPath (x + 3.0f, y - 13.0f);
        s.quadraticTo (x + 4.0f, y - 9.0f, x + 8.0f, y - 8.0f);
    }

    Shape make (const juce::String& n)
    {
        Shape sh;
        auto& s = sh.stroke;
        auto& f = sh.fill;

        if (n == "home")
        {
            poly (s, { 3, 11, 12, 4, 21, 11 });
            poly (s, { 5, 9.5f, 5, 20, 10, 20, 10, 14, 14, 14, 14, 20, 19, 20, 19, 9.5f });
        }
        else if (n == "library")
        {
            line (s, 4, 6, 20, 6);
            line (s, 4, 12, 20, 12);
            line (s, 4, 18, 14, 18);
        }
        else if (n == "studio")
        {
            s.addRoundedRectangle (3.0f, 4.0f, 18.0f, 16.0f, 2.5f);
            line (s, 7, 9, 7, 15);
            line (s, 11, 7, 11, 17);
            line (s, 15, 10, 15, 14);
            line (s, 18.5f, 8.5f, 18.5f, 15.5f);
        }
        else if (n == "queue")
        {
            circle (s, 12, 12, 9);
            poly (s, { 12, 7, 12, 12, 15.5f, 14.5f });
        }
        else if (n == "tools")
        {
            s.addRoundedRectangle (4.0f, 4.0f, 7.0f, 7.0f, 1.5f);
            s.addRoundedRectangle (13.0f, 4.0f, 7.0f, 7.0f, 1.5f);
            s.addRoundedRectangle (4.0f, 13.0f, 7.0f, 7.0f, 1.5f);
            s.addRoundedRectangle (13.0f, 13.0f, 7.0f, 7.0f, 1.5f);
        }
        else if (n == "settings")
        {
            circle (s, 12, 12, 3.2f);
            for (int i = 0; i < 8; ++i)
            {
                auto a = juce::MathConstants<float>::twoPi * (float) i / 8.0f;
                line (s, 12 + std::cos (a) * 6.5f, 12 + std::sin (a) * 6.5f, 12 + std::cos (a) * 9.0f, 12 + std::sin (a) * 9.0f);
            }
            circle (s, 12, 12, 6.5f);
        }
        else if (n == "search")
        {
            circle (s, 11, 11, 6.5f);
            line (s, 16, 16, 20.5f, 20.5f);
        }
        else if (n == "play")
        {
            poly (f, { 8, 5, 19, 12, 8, 19 }, true);
        }
        else if (n == "pause")
        {
            f.addRoundedRectangle (6.5f, 5.0f, 4.0f, 14.0f, 1.0f);
            f.addRoundedRectangle (13.5f, 5.0f, 4.0f, 14.0f, 1.0f);
        }
        else if (n == "stop")
        {
            f.addRoundedRectangle (6.5f, 6.5f, 11.0f, 11.0f, 1.5f);
        }
        else if (n == "toStart")
        {
            line (s, 6, 6, 6, 18);
            poly (f, { 18, 6, 9, 12, 18, 18 }, true);
        }
        else if (n == "plus")
        {
            line (s, 12, 5, 12, 19);
            line (s, 5, 12, 19, 12);
        }
        else if (n == "minus")
        {
            line (s, 5, 12, 19, 12);
        }
        else if (n == "fit")
        {
            poly (s, { 4, 9, 4, 4, 9, 4 });
            poly (s, { 15, 4, 20, 4, 20, 9 });
            poly (s, { 20, 15, 20, 20, 15, 20 });
            poly (s, { 9, 20, 4, 20, 4, 15 });
        }
        else if (n == "more")
        {
            circle (f, 5.5f, 12, 1.8f);
            circle (f, 12, 12, 1.8f);
            circle (f, 18.5f, 12, 1.8f);
        }
        else if (n == "upload")
        {
            line (s, 12, 16, 12, 4);
            poly (s, { 7, 9, 12, 4, 17, 9 });
            line (s, 4, 20, 20, 20);
        }
        else if (n == "midi")
        {
            note (s, f, 8.0f, 18.0f);
            s.addRoundedRectangle (14.0f, 12.0f, 6.0f, 2.0f, 0.5f);
            s.addRoundedRectangle (16.0f, 17.0f, 5.0f, 2.0f, 0.5f);
        }
        else if (n == "live")
        {
            line (s, 7, 17, 17, 7);
            poly (s, { 9, 7, 17, 7, 17, 15 });
        }
        else if (n == "folder")
        {
            poly (s, { 3, 7, 3, 19, 21, 19, 21, 9, 11, 9, 9, 6, 3, 6, 3, 7 });
        }
        else if (n == "wave")
        {
            s.startNewSubPath (3, 12);
            for (int i = 0; i < 4; ++i)
            {
                auto x = 3.0f + (float) i * 4.5f;
                s.quadraticTo (x + 1.1f, i % 2 == 0 ? 5.0f : 19.0f, x + 2.25f, 12.0f);
                s.quadraticTo (x + 3.4f, i % 2 == 0 ? 19.0f : 5.0f, x + 4.5f, 12.0f);
            }
        }
        else if (n == "sharp")
        {
            line (s, 9, 4, 8, 20);
            line (s, 16, 4, 15, 20);
            line (s, 4.5f, 9, 20, 9);
            line (s, 4, 15, 19.5f, 15);
        }
        else if (n == "metronome")
        {
            poly (s, { 8, 4, 16, 4, 20, 20, 4, 20 }, true);
            line (s, 12, 16, 17, 6);
            line (s, 6, 16, 18, 16);
        }
        else if (n == "score")
        {
            for (int i = 0; i < 5; ++i)
                line (s, 3, 6.0f + (float) i * 3.0f, 21, 6.0f + (float) i * 3.0f);
            f.addEllipse (8.0f, 12.0f, 5.0f, 3.6f);
            f.addEllipse (14.0f, 9.0f, 5.0f, 3.6f);
        }
        else if (n == "export")
        {
            poly (s, { 8, 10, 5, 10, 5, 20, 19, 20, 19, 10, 16, 10 });
            line (s, 12, 14, 12, 3);
            poly (s, { 8.5f, 6.5f, 12, 3, 15.5f, 6.5f });
        }
        else if (n == "refresh")
        {
            s.addCentredArc (12, 12, 7.5f, 7.5f, 0.0f, 0.6f, juce::MathConstants<float>::twoPi - 0.3f, true);
            poly (s, { 12.5f, 1.8f, 12, 4.5f, 14.8f, 6.4f });
        }
        else if (n == "check")
        {
            poly (s, { 5, 12.5f, 10, 17.5f, 19, 7 });
        }
        else if (n == "close")
        {
            line (s, 6, 6, 18, 18);
            line (s, 18, 6, 6, 18);
        }
        else if (n == "left")  poly (s, { 15, 5, 8, 12, 15, 19 });
        else if (n == "right") poly (s, { 9, 5, 16, 12, 9, 19 });
        else if (n == "up")    poly (s, { 5, 15, 12, 8, 19, 15 });
        else if (n == "down")  poly (s, { 5, 9, 12, 16, 19, 9 });
        else if (n == "spark")
        {
            poly (f, { 12, 2.5f, 14, 10, 21.5f, 12, 14, 14, 12, 21.5f, 10, 14, 2.5f, 12, 10, 10 }, true);
        }
        else if (n == "drums")
        {
            s.addEllipse (4.0f, 8.0f, 16.0f, 6.0f);
            poly (s, { 4, 11, 4, 17 });
            poly (s, { 20, 11, 20, 17 });
            s.startNewSubPath (4, 17);
            s.quadraticTo (12, 23, 20, 17);
            line (s, 8, 3, 11, 8.5f);
            line (s, 17, 3, 14, 8.5f);
        }
        else if (n == "keys")
        {
            s.addRoundedRectangle (3.0f, 5.0f, 18.0f, 14.0f, 2.0f);
            line (s, 9, 13, 9, 19);
            line (s, 15, 13, 15, 19);
            f.addRectangle (7.6f, 5.0f, 2.8f, 8.0f);
            f.addRectangle (13.6f, 5.0f, 2.8f, 8.0f);
        }
        else if (n == "bass" || n == "guitar")
        {
            s.addEllipse (3.5f, 12.5f, 8.0f, 8.0f);
            line (s, 10, 14, 19, 5);
            line (s, 17.5f, 3.5f, 20.5f, 6.5f);
            circle (f, 7.5f, 16.5f, 1.4f);
        }
        else if (n == "voice")
        {
            s.addRoundedRectangle (9.0f, 3.0f, 6.0f, 11.0f, 3.0f);
            s.startNewSubPath (6, 11);
            s.quadraticTo (6, 17, 12, 17);
            s.quadraticTo (18, 17, 18, 11);
            line (s, 12, 17, 12, 21);
        }
        else if (n == "file")
        {
            poly (s, { 6, 3, 14, 3, 19, 8, 19, 21, 6, 21 }, true);
            poly (s, { 14, 3, 14, 8, 19, 8 });
        }
        else if (n == "keyboard")
        {
            s.addRoundedRectangle (2.5f, 6.0f, 19.0f, 12.0f, 2.0f);
            for (int i = 0; i < 4; ++i)
                circle (f, 6.5f + (float) i * 3.7f, 10.0f, 0.9f);
            line (s, 7, 14.5f, 17, 14.5f);
        }
        else if (n == "trash")
        {
            line (s, 4, 6.5f, 20, 6.5f);
            poly (s, { 9, 6.5f, 9, 4, 15, 4, 15, 6.5f });
            poly (s, { 6, 6.5f, 7, 20, 17, 20, 18, 6.5f });
        }
        return sh;
    }

    const Shape* find (const juce::String& name)
    {
        static std::map<juce::String, Shape> cache;
        auto it = cache.find (name);
        if (it == cache.end())
        {
            auto shape = make (name);
            if (shape.stroke.isEmpty() && shape.fill.isEmpty())
                return nullptr;
            it = cache.emplace (name, std::move (shape)).first;
        }
        return &it->second;
    }
}

bool exists (const juce::String& name)
{
    return find (name) != nullptr;
}

void draw (juce::Graphics& g, const juce::String& name, juce::Rectangle<float> area, juce::Colour colour, float strokeWidth)
{
    auto* shape = find (name);
    if (shape == nullptr || area.isEmpty())
        return;
    auto side = juce::jmin (area.getWidth(), area.getHeight());
    auto scale = side / 24.0f;
    auto t = juce::AffineTransform::scale (scale).translated (area.getCentreX() - side * 0.5f, area.getCentreY() - side * 0.5f);
    g.setColour (colour);
    if (! shape->fill.isEmpty())
        g.fillPath (shape->fill, t);
    if (! shape->stroke.isEmpty())
        g.strokePath (shape->stroke, juce::PathStrokeType (juce::jmax (1.2f, strokeWidth * scale),
                                                           juce::PathStrokeType::curved, juce::PathStrokeType::rounded), t);
}

} // namespace sonidus::Icons
