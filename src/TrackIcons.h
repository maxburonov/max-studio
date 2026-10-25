#pragma once
// Track icon library (right-click a track header → Icon). Vector drawn, theme aware.

namespace TrackIcons
{
    struct Item { const char* key; const char* label; const char* category; };

    // grouped like a reference DAW's icon library
    inline const std::vector<Item>& all()
    {
        static const std::vector<Item> items {
            { "drums", "Drum kit", "Drums" }, { "kick", "Kick", "Drums" }, { "snare", "Snare", "Drums" }, { "hihat", "Hi-hat / Cymbal", "Drums" }, { "machine", "Drum machine", "Drums" },
            { "perc", "Percussion", "Percussion" }, { "shaker", "Shaker", "Percussion" }, { "clap", "Clap", "Percussion" },
            { "bass", "Bass guitar", "Bass" }, { "bass808", "808 / Sub", "Bass" },
            { "guitar", "Guitar", "Guitar" }, { "eguitar", "Electric guitar", "Guitar" },
            { "keys", "Piano / Keys", "Keyboards" }, { "organ", "Organ", "Keyboards" }, { "synth", "Synth", "Keyboards" }, { "pad", "Pad", "Keyboards" },
            { "strings", "Strings", "Strings" }, { "harp", "Harp", "Strings" },
            { "brass", "Brass", "Wind" }, { "sax", "Saxophone", "Wind" }, { "flute", "Flute", "Wind" },
            { "fx", "FX / Sound design", "Sound Effects" }, { "riser", "Riser / Sweep", "Sound Effects" }, { "vinyl", "Vinyl / Texture", "Sound Effects" },
            { "vocal", "Vocals", "Other" }, { "choir", "Choir / Backing vocals", "Other" }, { "bus", "Bus / Return", "Other" },
            { "audio", "Audio", "Other" }, { "folder", "Folder", "Other" }, { "midi", "MIDI", "Other" }
        };
        return items;
    }

    inline StringArray categories() { return { "Drums", "Percussion", "Bass", "Guitar", "Keyboards", "Strings", "Wind", "Sound Effects", "Other" }; }

    // Custom icons: any picture you choose, kept in Max Studio's settings folder
    inline File customFolder()
    {
        auto d = File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Max Studio").getChildFile ("Icons");
        d.createDirectory();
        return d;
    }
    inline Array<File> customIcons() { auto a = customFolder().findChildFiles (File::findFiles, false, "*.png;*.jpg;*.jpeg"); a.sort(); return a; }

    inline void draw (Graphics& g, const String& key, Rectangle<float> r, Colour ink)
    {
        if (key.startsWith ("custom:"))
        {
            static std::map<String, Image> cache;
            auto path = key.fromFirstOccurrenceOf ("custom:", false, false);
            auto& img = cache[path];
            if (! img.isValid()) img = ImageFileFormat::loadFrom (File (path));
            if (img.isValid()) { g.drawImage (img, r, RectanglePlacement::centred); return; }
        }
        auto c = r.getCentre();
        auto s = jmin (r.getWidth(), r.getHeight()) * 0.5f;
        PathStrokeType st (jmax (1.2f, s * 0.16f), PathStrokeType::curved, PathStrokeType::rounded);
        g.setColour (ink);
        Path p;
        if (key == "vocal")
        {
            p.addRoundedRectangle (c.x - s * 0.32f, c.y - s * 0.95f, s * 0.64f, s * 1.1f, s * 0.32f);
            g.fillPath (p); p.clear();
            p.addCentredArc (c.x, c.y - s * 0.15f, s * 0.55f, s * 0.55f, 0, MathConstants<float>::pi * 0.5f, MathConstants<float>::pi * 1.5f, true);
            p.startNewSubPath (c.x, c.y + s * 0.4f); p.lineTo (c.x, c.y + s * 0.9f);
            p.startNewSubPath (c.x - s * 0.35f, c.y + s * 0.9f); p.lineTo (c.x + s * 0.35f, c.y + s * 0.9f);
            g.strokePath (p, st);
        }
        else if (key == "drums" || key == "perc")
        {
            p.addEllipse (c.x - s * 0.85f, c.y - s * 0.45f, s * 1.7f, s * 0.55f);
            p.startNewSubPath (c.x - s * 0.85f, c.y - s * 0.17f); p.lineTo (c.x - s * 0.85f, c.y + s * 0.55f);
            p.startNewSubPath (c.x + s * 0.85f, c.y - s * 0.17f); p.lineTo (c.x + s * 0.85f, c.y + s * 0.55f);
            p.addCentredArc (c.x, c.y + s * 0.55f, s * 0.85f, s * 0.28f, 0, MathConstants<float>::pi * 0.5f, MathConstants<float>::pi * 1.5f, true);
            if (key == "drums")
            {
                p.startNewSubPath (c.x - s * 0.2f, c.y - s * 0.6f); p.lineTo (c.x - s * 0.75f, c.y - s * 1.0f);
                p.startNewSubPath (c.x + s * 0.2f, c.y - s * 0.6f); p.lineTo (c.x + s * 0.75f, c.y - s * 1.0f);
            }
            g.strokePath (p, st);
        }
        else if (key == "bass" || key == "guitar")
        {
            auto bodyR = key == "bass" ? 0.42f : 0.5f;
            g.fillEllipse (c.x - s * 0.9f, c.y + s * 0.05f, s * bodyR * 2.0f, s * bodyR * 1.8f);
            p.startNewSubPath (c.x - s * 0.45f, c.y + s * 0.45f); p.lineTo (c.x + s * 0.85f, c.y - s * 0.85f);
            g.strokePath (p, PathStrokeType (s * 0.2f, PathStrokeType::curved, PathStrokeType::rounded));
            g.fillRoundedRectangle (c.x + s * 0.65f, c.y - s * 1.0f, s * 0.35f, s * 0.35f, s * 0.08f);
        }
        else if (key == "keys")
        {
            auto box = Rectangle<float> (c.x - s * 0.95f, c.y - s * 0.65f, s * 1.9f, s * 1.3f);
            g.drawRoundedRectangle (box, s * 0.12f, st.getStrokeThickness());
            for (int i = 1; i < 4; ++i)
            {
                auto x = box.getX() + box.getWidth() * i / 4.0f;
                g.drawLine (x, box.getCentreY(), x, box.getBottom(), st.getStrokeThickness() * 0.8f);
            }
            for (int i : { 1, 2 })
                g.fillRect (box.getX() + box.getWidth() * (i / 4.0f) - s * 0.12f, box.getY(), s * 0.24f, box.getHeight() * 0.55f);
            g.fillRect (box.getX() + box.getWidth() * 0.75f - s * 0.12f, box.getY(), s * 0.24f, box.getHeight() * 0.55f);
        }
        else if (key == "synth")
        {
            p.startNewSubPath (c.x - s, c.y);
            for (int i = 0; i <= 20; ++i)
            {
                auto t = i / 20.0f;
                p.lineTo (c.x - s + t * 2.0f * s, c.y - std::sin (t * MathConstants<float>::twoPi * 1.5f) * s * 0.6f);
            }
            g.strokePath (p, st);
        }
        else if (key == "strings")
        {
            p.addEllipse (c.x - s * 0.5f, c.y - s * 0.1f, s * 1.0f, s * 1.0f);
            p.addEllipse (c.x - s * 0.38f, c.y - s * 0.75f, s * 0.76f, s * 0.75f);
            g.strokePath (p, st); p.clear();
            p.startNewSubPath (c.x - s * 1.0f, c.y + s * 0.9f); p.lineTo (c.x + s * 1.0f, c.y - s * 1.0f);
            g.strokePath (p, PathStrokeType (st.getStrokeThickness() * 0.8f));
        }
        else if (key == "brass")
        {
            p.startNewSubPath (c.x - s * 0.95f, c.y - s * 0.1f); p.lineTo (c.x + s * 0.2f, c.y - s * 0.1f);
            p.lineTo (c.x + s * 0.95f, c.y - s * 0.6f); p.lineTo (c.x + s * 0.95f, c.y + s * 0.6f);
            p.lineTo (c.x + s * 0.2f, c.y + s * 0.15f); p.lineTo (c.x - s * 0.95f, c.y + s * 0.15f);
            g.strokePath (p, st);
        }
        else if (key == "fx")
        {
            for (int i = 0; i < 4; ++i)
            {
                auto a = i * MathConstants<float>::halfPi * 0.5f;
                p.startNewSubPath (c.x - std::cos (a) * s * 0.9f, c.y - std::sin (a) * s * 0.9f);
                p.lineTo (c.x + std::cos (a) * s * 0.9f, c.y + std::sin (a) * s * 0.9f);
            }
            g.strokePath (p, st);
            g.fillEllipse (c.x - s * 0.25f, c.y - s * 0.25f, s * 0.5f, s * 0.5f);
        }
        else if (key == "bus")
        {
            p.startNewSubPath (c.x - s, c.y - s * 0.7f); p.quadraticTo (c.x - s * 0.1f, c.y - s * 0.7f, c.x + s * 0.2f, c.y);
            p.startNewSubPath (c.x - s, c.y + s * 0.7f); p.quadraticTo (c.x - s * 0.1f, c.y + s * 0.7f, c.x + s * 0.2f, c.y);
            p.startNewSubPath (c.x + s * 0.2f, c.y); p.lineTo (c.x + s * 0.95f, c.y);
            p.startNewSubPath (c.x + s * 0.6f, c.y - s * 0.35f); p.lineTo (c.x + s * 0.95f, c.y); p.lineTo (c.x + s * 0.6f, c.y + s * 0.35f);
            g.strokePath (p, st);
        }
        else if (key == "folder")
        {
            p.addRoundedRectangle (c.x - s * 0.95f, c.y - s * 0.5f, s * 1.9f, s * 1.3f, s * 0.15f);
            p.addRoundedRectangle (c.x - s * 0.95f, c.y - s * 0.8f, s * 0.8f, s * 0.4f, s * 0.12f);
            g.strokePath (p, st);
        }
        else if (key == "midi")
        {
            p.addEllipse (c.x - s * 0.9f, c.y - s * 0.9f, s * 1.8f, s * 1.8f);
            g.strokePath (p, st);
            for (int i = 0; i < 5; ++i)
            {
                auto a = MathConstants<float>::pi * (1.15f + i * 0.175f);
                g.fillEllipse (c.x + std::cos (a) * s * 0.55f - s * 0.1f, c.y + std::sin (a) * s * 0.55f - s * 0.1f, s * 0.2f, s * 0.2f);
            }
        }
        else if (key == "kick")
        {
            p.addEllipse (c.x - s * 0.85f, c.y - s * 0.85f, s * 1.7f, s * 1.7f);
            p.addEllipse (c.x - s * 0.35f, c.y - s * 0.35f, s * 0.7f, s * 0.7f);
            g.strokePath (p, st);
        }
        else if (key == "snare")
        {
            p.addEllipse (c.x - s * 0.9f, c.y - s * 0.55f, s * 1.8f, s * 0.6f);
            p.startNewSubPath (c.x - s * 0.9f, c.y - s * 0.25f); p.lineTo (c.x - s * 0.9f, c.y + s * 0.35f);
            p.startNewSubPath (c.x + s * 0.9f, c.y - s * 0.25f); p.lineTo (c.x + s * 0.9f, c.y + s * 0.35f);
            p.addCentredArc (c.x, c.y + s * 0.35f, s * 0.9f, s * 0.3f, 0, MathConstants<float>::pi * 0.5f, MathConstants<float>::pi * 1.5f, true);
            p.startNewSubPath (c.x - s * 0.5f, c.y + s * 0.1f); p.lineTo (c.x + s * 0.5f, c.y + s * 0.1f);
            g.strokePath (p, st);
        }
        else if (key == "hihat")
        {
            p.addCentredArc (c.x, c.y - s * 0.25f, s * 0.95f, s * 0.25f, 0, -MathConstants<float>::halfPi, MathConstants<float>::halfPi, true);
            p.addCentredArc (c.x, c.y + s * 0.05f, s * 0.95f, s * 0.25f, 0, MathConstants<float>::halfPi, MathConstants<float>::pi * 1.5f, true);
            p.startNewSubPath (c.x, c.y - s * 0.55f); p.lineTo (c.x, c.y + s * 0.95f);
            g.strokePath (p, st);
        }
        else if (key == "machine")
        {
            auto box = Rectangle<float> (c.x - s * 0.95f, c.y - s * 0.75f, s * 1.9f, s * 1.5f);
            g.drawRoundedRectangle (box, s * 0.15f, st.getStrokeThickness());
            for (int yy = 0; yy < 2; ++yy) for (int xx = 0; xx < 3; ++xx)
                g.fillRoundedRectangle (box.getX() + s * 0.25f + xx * s * 0.52f, box.getY() + s * 0.3f + yy * s * 0.5f, s * 0.36f, s * 0.36f, s * 0.06f);
        }
        else if (key == "shaker")
        {
            g.fillEllipse (c.x - s * 0.55f, c.y - s * 0.95f, s * 1.1f, s * 1.3f);
            p.startNewSubPath (c.x, c.y + s * 0.3f); p.lineTo (c.x, c.y + s * 0.95f);
            g.strokePath (p, PathStrokeType (s * 0.25f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        else if (key == "clap")
        {
            p.addRoundedRectangle (c.x - s * 0.8f, c.y - s * 0.6f, s * 0.75f, s * 1.4f, s * 0.35f);
            p.addRoundedRectangle (c.x + s * 0.05f, c.y - s * 0.6f, s * 0.75f, s * 1.4f, s * 0.35f);
            g.strokePath (p, st); p.clear();
            for (int i = 0; i < 3; ++i)
            {
                auto a = -MathConstants<float>::halfPi + (i - 1) * 0.6f;
                p.startNewSubPath (c.x + std::cos (a) * s * 0.85f, c.y - s * 0.25f + std::sin (a) * s * 0.85f);
                p.lineTo (c.x + std::cos (a) * s * 1.05f, c.y - s * 0.25f + std::sin (a) * s * 1.05f);
            }
            g.strokePath (p, st);
        }
        else if (key == "bass808")
        {
            g.setFont (FontOptions (s * 1.05f, Font::bold));
            g.drawText ("808", r, Justification::centred);
            return;
        }
        else if (key == "eguitar")
        {
            Path b;
            b.startNewSubPath (c.x - s * 0.95f, c.y + s * 0.2f);
            b.quadraticTo (c.x - s * 0.95f, c.y + s * 0.95f, c.x - s * 0.2f, c.y + s * 0.85f);
            b.quadraticTo (c.x + s * 0.1f, c.y + s * 0.4f, c.x - s * 0.1f, c.y + s * 0.15f);
            b.quadraticTo (c.x - s * 0.5f, c.y - s * 0.3f, c.x - s * 0.95f, c.y + s * 0.2f);
            g.fillPath (b);
            p.startNewSubPath (c.x - s * 0.35f, c.y + s * 0.4f); p.lineTo (c.x + s * 0.9f, c.y - s * 0.85f);
            g.strokePath (p, PathStrokeType (s * 0.18f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        else if (key == "organ")
        {
            for (int i = 0; i < 5; ++i)
            {
                auto h = s * (0.8f + 0.25f * (2 - std::abs (i - 2)));
                g.fillRoundedRectangle (c.x - s * 0.95f + i * s * 0.4f, c.y + s * 0.9f - h * 1.6f, s * 0.28f, h * 1.6f, s * 0.12f);
            }
        }
        else if (key == "pad")
        {
            for (int k = 0; k < 3; ++k)
            {
                Path w; w.startNewSubPath (c.x - s, c.y + (k - 1) * s * 0.45f);
                for (int i = 0; i <= 16; ++i) { auto t = i / 16.0f; w.lineTo (c.x - s + t * 2.0f * s, c.y + (k - 1) * s * 0.45f - std::sin (t * MathConstants<float>::pi) * s * 0.3f); }
                g.setColour (ink.withAlpha (1.0f - k * 0.25f)); g.strokePath (w, st);
            }
            return;
        }
        else if (key == "harp")
        {
            p.startNewSubPath (c.x - s * 0.7f, c.y + s * 0.95f); p.lineTo (c.x - s * 0.7f, c.y - s * 0.95f);
            p.quadraticTo (c.x + s * 0.3f, c.y - s * 0.4f, c.x + s * 0.85f, c.y - s * 0.75f);
            p.lineTo (c.x - s * 0.7f, c.y + s * 0.95f);
            g.strokePath (p, st); p.clear();
            for (int i = 1; i < 4; ++i)
            {
                auto x = c.x - s * 0.7f + i * s * 0.35f;
                p.startNewSubPath (x, c.y - s * 0.75f + i * s * 0.02f); p.lineTo (x, c.y + s * 0.95f - i * s * 0.4f);
            }
            g.strokePath (p, PathStrokeType (st.getStrokeThickness() * 0.6f));
        }
        else if (key == "sax")
        {
            p.startNewSubPath (c.x - s * 0.2f, c.y - s * 0.95f); p.lineTo (c.x - s * 0.2f, c.y + s * 0.4f);
            p.quadraticTo (c.x - s * 0.2f, c.y + s * 0.95f, c.x + s * 0.35f, c.y + s * 0.85f);
            p.lineTo (c.x + s * 0.8f, c.y + s * 0.3f);
            p.startNewSubPath (c.x - s * 0.2f, c.y - s * 0.95f); p.lineTo (c.x - s * 0.65f, c.y - s * 0.7f);
            g.strokePath (p, st);
            for (int i = 0; i < 3; ++i) g.fillEllipse (c.x - s * 0.1f, c.y - s * 0.55f + i * s * 0.35f, s * 0.22f, s * 0.22f);
        }
        else if (key == "flute")
        {
            p.startNewSubPath (c.x - s * 0.95f, c.y + s * 0.6f); p.lineTo (c.x + s * 0.95f, c.y - s * 0.6f);
            g.strokePath (p, PathStrokeType (s * 0.22f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (ink.contrasting (0.8f));
            for (int i = 0; i < 4; ++i) g.fillEllipse (c.x - s * 0.4f + i * s * 0.3f - s * 0.06f, c.y + s * 0.25f - i * s * 0.19f - s * 0.06f, s * 0.12f, s * 0.12f);
            return;
        }
        else if (key == "riser")
        {
            p.startNewSubPath (c.x - s, c.y + s * 0.8f);
            for (int i = 0; i <= 20; ++i) { auto t = i / 20.0f; p.lineTo (c.x - s + t * 2.0f * s, c.y + s * 0.8f - t * t * s * 1.7f + std::sin (t * 30.0f) * s * 0.08f * t); }
            g.strokePath (p, st);
            p.clear(); p.addTriangle (c.x + s * 0.95f, c.y - s * 0.95f, c.x + s * 0.55f, c.y - s * 0.85f, c.x + s * 0.85f, c.y - s * 0.55f);
            g.fillPath (p);
        }
        else if (key == "vinyl")
        {
            p.addEllipse (c.x - s * 0.95f, c.y - s * 0.95f, s * 1.9f, s * 1.9f);
            p.addEllipse (c.x - s * 0.6f, c.y - s * 0.6f, s * 1.2f, s * 1.2f);
            g.strokePath (p, st);
            g.fillEllipse (c.x - s * 0.22f, c.y - s * 0.22f, s * 0.44f, s * 0.44f);
        }
        else if (key == "choir")
        {
            for (int i = -1; i <= 1; ++i)
            {
                auto x = c.x + i * s * 0.6f, y = c.y + (i == 0 ? -s * 0.15f : s * 0.1f);
                g.fillEllipse (x - s * 0.22f, y - s * 0.55f, s * 0.44f, s * 0.44f);
                Path b; b.addCentredArc (x, y + s * 0.6f, s * 0.32f, s * 0.5f, 0, -MathConstants<float>::halfPi, MathConstants<float>::halfPi, true);
                g.fillPath (b);
            }
        }
        else // audio waveform
        {
            for (int i = 0; i < 7; ++i)
            {
                auto h = s * (0.35f + 0.65f * std::abs (std::sin (i * 1.3f + 0.4f)));
                auto x = c.x - s + (i + 0.5f) * (2.0f * s / 7.0f);
                g.drawLine (x, c.y - h, x, c.y + h, st.getStrokeThickness());
            }
        }
    }

    inline std::unique_ptr<Drawable> asDrawable (const String& key, Colour ink)
    {
        Image img (Image::ARGB, 32, 32, true);
        { Graphics g (img); draw (g, key, { 2.0f, 2.0f, 28.0f, 28.0f }, ink); }
        auto d = std::make_unique<DrawableImage>();
        d->setImage (img);
        return d;
    }

    // icon for a track: the one the user picked, otherwise a sensible guess
    inline String keyFor (te::Track& t)
    {
        auto k = t.state.getProperty (IDs::trackIcon).toString();
        if (k.isNotEmpty()) return k;
        auto n = t.getName().toLowerCase();
        if (dynamic_cast<te::FolderTrack*> (&t) != nullptr) return "folder";
        if (TrackHelpers::roleOf (t) == "rackChannel") return n.contains ("perc") || n.contains ("rim") ? "perc" : "drums";
        if (n.contains ("vocal") || n.contains ("vox") || n.contains ("voice") || n.contains ("ad-lib")) return "vocal";
        if (n.contains ("808") || n.contains ("bass")) return "bass";
        if (n.contains ("guitar") || n.contains ("gtr")) return "guitar";
        if (n.contains ("bus") || n.contains ("reverb") || n.contains ("delay") || n.contains ("return")) return "bus";
        if (n.contains ("drum") || n.contains ("kick") || n.contains ("snare")) return "drums";
        if (n.contains ("piano") || n.contains ("keys")) return "keys";
        if (n.contains ("string") || n.contains ("violin")) return "strings";
        if (auto inst = TrackHelpers::findInstrument (&t))
            return inst->getName().containsIgnoreCase ("4osc") || n.contains ("synth") ? "synth" : "keys";
        return "audio";
    }
}
