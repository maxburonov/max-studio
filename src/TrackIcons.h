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

    // Line drawings of the instruments (48 x 48 units, stroked with round ends), drawn in the track's colour
    inline const std::map<String, const char*>& lineArt()
    {
        static const std::map<String, const char*> m {
            { "vocal",   "M24 6a6 6 0 0 0-6 6v12a6 6 0 0 0 12 0V12a6 6 0 0 0-6-6Z M13 22v2a11 11 0 0 0 22 0v-2 M24 35v7 M17 42h14 M18.5 14h3 M18.5 19h3 M26.5 14h3 M26.5 19h3" },
            { "choir",   "M12 18a5 5 0 1 0 0.01 0Z M36 18a5 5 0 1 0 0.01 0Z M24 12a6 6 0 1 0 0.01 0Z M3 40c0-6 4-10 9-10 2 0 3.6.5 5 1.5 M45 40c0-6-4-10-9-10-2 0-3.6.5-5 1.5 M13 42c0-7 5-12 11-12s11 5 11 12" },
            { "drums",   "M15 30a9 3 0 1 0 18 0a9 3 0 1 0-18 0Z M15 30v7c0 1.7 4 3 9 3s9-1.3 9-3v-7 M3 24a6 2 0 1 0 12 0a6 2 0 1 0-12 0Z M3 24v5c0 1 2.7 2 6 2 M33 24a6 2 0 1 0 12 0a6 2 0 1 0-12 0Z M45 24v5c0 1-2.7 2-6 2 M6 12h12 M30 10h12 M12 12v12 M36 10v14 M19 40l-4 6 M29 40l4 6" },
            { "kick",    "M24 5a17 17 0 1 0 0.01 0Z M24 15a7 7 0 1 0 0.01 0Z M10 37l-4 7 M38 37l4 7 M24 5v3 M24 39v2" },
            { "snare",   "M6 18a18 6 0 1 0 36 0a18 6 0 1 0-36 0Z M6 18v12c0 3.3 8 6 18 6s18-2.7 18-6V18 M12 33v-9 M18 35v-9 M30 35v-9 M36 33v-9 M14 4l14 12 M34 4l-14 12" },
            { "hihat",   "M6 15c0-2.5 8-4.5 18-4.5s18 2 18 4.5c0 1-8 2-18 2s-18-1-18-2Z M6 20c0-1 8-2 18-2s18 1 18 2c0 2.5-8 4.5-18 4.5S6 22.5 6 20Z M24 6v38 M16 44h16 M24 44l-8-6 M24 44l8-6" },
            { "machine", "M4 10h40v28H4z M10 26h6v6h-6z M21 26h6v6h-6z M32 26h6v6h-6z M10 16h3 M17 16h3 M29 15a2 2 0 1 0 0.01 0Z M37 15a2 2 0 1 0 0.01 0Z" },
            { "perc",    "M10 8h12l-2 30h-8z M26 12h12l-2 26h-8z M10 8a6 2 0 0 0 12 0 M26 12a6 2 0 0 0 12 0 M14 38v6 M18 38v6 M30 38v6 M34 38v6" },
            { "shaker",  "M24 6c6 0 10 6 10 14s-4 12-10 12-10-4-10-12S18 6 24 6Z M24 32v12 M38 10l4-3 M40 18h5 M38 26l4 3 M10 10l-4-3 M8 18H3 M10 26l-4 3" },
            { "clap",    "M14 42c-5-4-7-9-7-15V17a2.5 2.5 0 0 1 5 0v6 M12 23V11a2.5 2.5 0 0 1 5 0v11 M17 13V9a2.5 2.5 0 0 1 5 0v14 M22 12a2.5 2.5 0 0 1 5 0v14c0 8-4 14-11 16 M33 6l2-4 M38 9l4-2 M39 15h5" },
            { "bass",    "M38 5l5 5-3 3-2-.5-11 11 M27 23.5a7 7 0 0 0-8.2 1.3c-1.2 1.2-1.2 3-3 3.7-2 .8-4.6.2-6.3 1.9-3 3-1.3 8.5 2.6 11.4 3.4 2.6 8.2 2.6 10.9-.1 1.8-1.8 1.2-4.3 2-6.3.7-1.8 2.5-1.8 3.7-3a7 7 0 0 0 1.3-8.3 M15 36l4-4 M17 32.5l1.6 1.6" },
            { "guitar",  "M36 4l8 8 M40 8L25 23 M25 23c-2-2-5.5-2-7.5 0-1.5 1.5-1 3.5-2.5 5-1.6 1.6-4.5.8-6.6 2.9-3.4 3.4-2.4 8.4 1 11.8s8.4 4.4 11.8 1c2.1-2.1 1.3-5 2.9-6.6 1.5-1.5 3.5-1 5-2.5 2-2 2-5.5 0-7.5Z M17 31a3 3 0 1 0 0.01 0Z M12 36l3 3" },
            { "eguitar", "M37 4l7 7 M40.5 7.5L26 22 M26 22c-1.5-3-5-4-7-2l-2 2c-1 1-3 .5-5 1-4 1-7 5-7 9 0 6 6 11 12 11 4 0 8-3 9-7 .5-2 0-4 1-5l2-2c2-2 1-5.5-2-7Z M13 34l6-6 M15 37l6-6 M10 30l3 3" },
            { "keys",    "M6 14h36l3 8H3l3-8Z M3 22h42v8H3z M14 22v5 M20 22v5 M28 22v5 M34 22v5 M8 30l-1 13 M40 30l1 13 M17 18h0.01 M22 18h0.01" },
            { "organ",   "M5 8h38v34H5z M5 22h38 M5 32h38 M11 22v5 M17 22v5 M25 22v5 M31 22v5 M37 22v5 M11 32v5 M17 32v5 M25 32v5 M31 32v5 M37 32v5 M12 12v6 M17 12v4 M22 12v7 M27 12v3 M32 12v5 M37 12v6" },
            { "synth",   "M4 12h40v24H4z M4 26h40 M10 26v10 M16 26v10 M22 26v10 M28 26v10 M34 26v10 M40 26v10 M11 17a2 2 0 1 0 0.01 0Z M18 17a2 2 0 1 0 0.01 0Z M25 17v4 M30 17v4 M35 17v4 M40 17v4" },
            { "pad",     "M3 16c7-7 14 7 21 0s14 7 21 0 M3 26c7-7 14 7 21 0s14 7 21 0 M3 36c7-7 14 7 21 0s14 7 21 0" },
            { "strings", "M20 6h8 M24 6v8 M18 14c-2 0-3 2-3 4s2 4 2 5-3 2-3 6c0 6 4 11 10 11s10-5 10-11c0-4-3-5-3-6s2-3 2-5-1-4-3-4c-2 0-3 2-6 2s-4-2-6-2Z M21 24v6 M27 24v6 M24 32v8 M6 44L42 8" },
            { "harp",    "M10 44V6c8 0 12 6 20 6 6 0 8-4 10-6 M10 44L40 6 M16 9v27 M22 11v18 M28 12v10 M34 10v4 M6 44h10" },
            { "brass",   "M4 21h22l14-9v24l-14-9H4z M12 21v-5 M17 21v-5 M22 21v-5 M10 27c0 4 4 6 10 6h6" },
            { "sax",     "M20 4l-6 4 M20 4v24c0 8 3 14 10 14 5 0 8-4 8-9v-5l4-4 M38 28h6 M20 12h4 M20 18h4 M20 24h4" },
            { "flute",   "M4 34L40 10 M40 10l4-2 M14 26.5h0.01 M19 23h0.01 M24 19.8h0.01 M29 16.5h0.01 M34 13.2h0.01 M6 39l2-1.5" },
            { "fx",      "M24 4l3.5 11L38 18l-10.5 3L24 32l-3.5-11L10 18l10.5-3Z M38 30l1.5 4.5L44 36l-4.5 1.5L38 42l-1.5-4.5L32 36l4.5-1.5Z M9 34l1 3 3 1-3 1-1 3-1-3-3-1 3-1Z" },
            { "riser",   "M4 40c14 0 22-6 28-20l4-10 M28 9l8 1 2 8 M4 44h40" },
            { "vinyl",   "M24 4a20 20 0 1 0 0.01 0Z M24 12a12 12 0 1 0 0.01 0Z M24 20a4 4 0 1 0 0.01 0Z M40 6l-8 14" },
            { "bus",     "M4 12c10 0 14 12 22 12 M4 36c10 0 14-12 22-12 M26 24h18 M38 18l6 6-6 6" },
            { "folder",  "M4 12a3 3 0 0 1 3-3h10l4 5h20a3 3 0 0 1 3 3v20a3 3 0 0 1-3 3H7a3 3 0 0 1-3-3Z M4 19h40" },
            { "midi",    "M24 4a20 20 0 1 0 0.01 0Z M12 24h0.01 M36 24h0.01 M15.5 15.5h0.01 M32.5 15.5h0.01 M24 12h0.01 M20 38h8" },
            { "audio",   "M6 21v6 M12 16v16 M18 10v28 M24 14v20 M30 8v32 M36 15v18 M42 20v8" },
        };
        return m;
    }

    inline const Path& lineArtPath (const String& key)
    {
        static std::map<String, Path> cache;
        auto it = cache.find (key);
        if (it != cache.end()) return it->second;
        auto& art = lineArt();
        auto a = art.find (key);
        return cache[key] = Drawable::parseSVGPath (a != art.end() ? a->second : art.at ("audio"));
    }

    // the icon as a line drawing in `ink`; `glow` adds a soft halo of the same colour
    inline void draw (Graphics& g, const String& key, Rectangle<float> r, Colour ink, bool glow = false)
    {
        if (key.startsWith ("custom:"))
        {
            static std::map<String, Image> cache;
            auto path = key.fromFirstOccurrenceOf ("custom:", false, false);
            auto& img = cache[path];
            if (! img.isValid()) img = ImageFileFormat::loadFrom (File (path));
            if (img.isValid()) { g.drawImage (img, r, RectanglePlacement::centred); return; }
        }
        auto side = jmin (r.getWidth(), r.getHeight());
        auto box = r.withSizeKeepingCentre (side, side);
        if (key == "bass808")
        {
            g.setColour (ink);
            g.setFont (FontOptions (side * 0.5f, Font::bold));
            g.drawText ("808", box, Justification::centred);
            return;
        }
        const auto k = side / 48.0f;
        auto p = lineArtPath (key);
        p.applyTransform (AffineTransform::scale (k).translated (box.getX(), box.getY()));
        const float w = jmax (1.1f, 2.6f * k);
        if (glow)
        {
            g.setColour (ink.withAlpha (0.10f)); g.strokePath (p, PathStrokeType (w * 3.2f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (ink.withAlpha (0.16f)); g.strokePath (p, PathStrokeType (w * 1.9f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        g.setColour (ink);
        g.strokePath (p, PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded));
    }

    // a small glass tile in the track colour with the icon in white (mixer strips)
    inline void drawTile (Graphics& g, const String& key, Rectangle<float> r, Colour col)
    {
        const float rad = r.getWidth() * 0.26f;
        g.setGradientFill (ColourGradient (col.brighter (0.18f), r.getX(), r.getY(), col.darker (0.25f), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, rad);
        // the lens: light across the top half
        auto top = r.reduced (r.getWidth() * 0.08f, r.getHeight() * 0.06f).withHeight (r.getHeight() * 0.45f);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.30f), 0.0f, top.getY(), Colours::white.withAlpha (0.0f), 0.0f, top.getBottom(), false));
        g.fillRoundedRectangle (top, rad * 0.8f);
        g.setColour (Colours::white.withAlpha (0.35f)); g.drawRoundedRectangle (r.reduced (0.5f), rad, 0.8f);
        g.setColour (Colours::black.withAlpha (0.35f)); g.drawRoundedRectangle (r.expanded (0.5f), rad + 0.5f, 0.6f);
        draw (g, key, r.reduced (r.getWidth() * 0.18f), Colours::white.withAlpha (0.95f));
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
