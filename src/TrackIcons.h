#pragma once
// Track icon library (right-click a track header → Icon). Vector drawn, theme aware.

namespace TrackIcons
{
    struct Item { const char* key; const char* label; const char* category; };

    // grouped like a reference DAW's icon library
    inline const std::vector<Item>& all()
    {
        static const std::vector<Item> items {
            { "drums", "Drum kit", "Drums" }, { "kick", "Kick", "Drums" }, { "snare", "Snare", "Drums" }, { "tom", "Tom", "Drums" }, { "hihat", "Hi-hat / Cymbal", "Drums" }, { "machine", "Drum machine", "Drums" },
            { "perc", "Percussion", "Percussion" }, { "shaker", "Shaker", "Percussion" }, { "clap", "Clap", "Percussion" }, { "doira", "Doira", "Percussion" },
            { "bass", "Bass guitar", "Bass" }, { "bass808", "808 / Sub", "Bass" },
            { "guitar", "Guitar", "Guitar" }, { "eguitar", "Electric guitar", "Guitar" }, { "dutar", "Dutar", "Guitar" }, { "amp", "Amplifier", "Guitar" },
            { "keys", "Piano / Keys", "Keyboards" }, { "organ", "Organ", "Keyboards" }, { "synth", "Synth", "Keyboards" }, { "pad", "Pad", "Keyboards" },
            { "strings", "Strings", "Strings" }, { "harp", "Harp", "Strings" },
            { "brass", "Brass", "Wind" }, { "sax", "Saxophone", "Wind" }, { "flute", "Flute", "Wind" },
            { "fx", "FX / Sound design", "Sound Effects" }, { "riser", "Riser / Sweep", "Sound Effects" }, { "vinyl", "Vinyl / Texture", "Sound Effects" },
            { "vocal", "Vocals", "Other" }, { "singer", "Singer", "Other" }, { "choir", "Choir / Backing vocals", "Other" }, { "bus", "Bus / Return", "Other" },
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

    // (user 2026-12-22 21:12) solid glyphs instead of line drawings: a filled shape with its details cut out of it, one tone in the
    // track's colour. Our own drawings, 48 x 48 units. Each is a list of steps: F fill, S<w> line, X cut out a shape, C<w> cut a
    // line, K<w> cut a shape and a rim around it (what comes next stands free of what is behind), R turn the whole.
    // (21:38: "not close enough") second drawing: true proportions, hoops and lugs, guitars at 45 degrees, hairline cuts
    inline const std::map<String, const char*>& art()
    {
        static const std::map<String, const char*> m {
            { "drums", "S1.3:M7.5 8.5L10 43 M40.5 8.5L38 43 M10 38.5l-4.5 5 M10 38.5l3.5 5 M9 33v5 M24 9v8|F:M.8 10C4 7.6 11 6.3 14.5 6.7 12 9.3 4.5 11 .8 10Z M47.2 10C44 7.6 37 6.3 33.5 6.7 36 9.3 43.5 11 47.2 10Z|K.9:M33.5 25.5h11v14h-11Z|F:M14 11.5h9.4v1.6h-9.4Z M14.5 14h8.4v6.4h-8.4Z M14 21.3h9.4v1.5h-9.4Z M24.6 11.5h9.4v1.6h-9.4Z M25.1 14h8.4v6.4h-8.4Z M24.6 21.3h9.4v1.5h-9.4Z M33.5 25.5h11v1.7h-11Z M34 28.1h10v9h-10Z M33.5 38h11v1.6h-11Z M3 25.5h11.5v1.6h-11.5Z M3.5 28h10.5v3.6h-10.5Z M3 32.5h11.5v1.5h-11.5Z|S1.4:M35 39.5v4.5 M43 39.5v4.5|K1.3:M14.2 33.5a9.8 9.8 0 1 0 19.6 0a9.8 9.8 0 1 0-19.6 0Z|S1.8:M17 40.5l-2.5 4 M31 40.5l2.5 4|F:M14.2 33.5a9.8 9.8 0 1 0 19.6 0a9.8 9.8 0 1 0-19.6 0Z|C1.1:M16 33.5a8 8 0 1 0 16 0a8 8 0 1 0-16 0Z" },
            { "kick", "S1.7:M12.5 36L7.5 45 M35.5 36L40.5 45|F:M6.4 22.5a17.6 17.6 0 1 0 35.2 0a17.6 17.6 0 1 0-35.2 0Z|C1.2:M8.4 22.5a15.6 15.6 0 1 0 31.2 0a15.6 15.6 0 1 0-31.2 0Z|S1.9:M37.12 27.93L40.08 29.16 M29.43 35.62L30.66 38.58 M18.57 35.62L17.34 38.58 M10.88 27.93L7.92 29.16 M10.88 17.07L7.92 15.84 M18.57 9.38L17.34 6.42 M29.43 9.38L30.66 6.42 M37.12 17.07L40.08 15.84|X:M26.6 28a2.9 2.9 0 1 0 5.8 0a2.9 2.9 0 1 0-5.8 0Z|K1.1:M20.5 45l2-9.5h3l2 9.5Z|F:M20.5 45l2-8h3l2 8Z M21.9 33.4a2.1 2.1 0 1 0 4.2 0a2.1 2.1 0 1 0-4.2 0Z" },
            { "snare", "F:M4 15.5a20 5.6 0 0 1 40 0v3.2a20 5.6 0 0 1-40 0Z M4.9 20a20 5.6 0 0 0 38.2 0V32.5a20 5.6 0 0 1-38.2 0Z M4 33.8a20 5.6 0 0 0 40 0v3.2a20 5.6 0 0 1-40 0Z|C1.1:M4 15.5a20 5.6 0 0 0 40 0|X:M7.6 27.17h1.6v5.16h-1.6Z M13.84 28.62h1.6v5.16h-1.6Z M20.08 29.2h1.6v5.16h-1.6Z M26.32 29.2h1.6v5.16h-1.6Z M32.56 28.62h1.6v5.16h-1.6Z M38.8 27.17h1.6v5.16h-1.6Z|K1:M12 3.5L30 17.5 M36 3.5L18 17.5|S1.9:M12 3.5L30 17.5 M36 3.5L18 17.5" },
            { "tom", "F:M8 9a16 4.8 0 0 1 32 0v3.2a16 4.8 0 0 1-32 0Z M8.9 13.5a16 4.8 0 0 0 30.2 0V36.5a16 4.8 0 0 1-30.2 0Z M8 37.8a16 4.8 0 0 0 32 0v3.2a16 4.8 0 0 1-32 0Z|C1.1:M8 9a16 4.8 0 0 0 32 0|X:M10.72 24.16h1.6v7.68h-1.6Z M16.96 25.58h1.6v7.68h-1.6Z M23.2 25.96h1.6v7.68h-1.6Z M29.44 25.58h1.6v7.68h-1.6Z M35.68 24.16h1.6v7.68h-1.6Z" },
            { "hihat", "S1.4:M24 2.5V44|S2.4:M24 24v13|F:M4.5 15C12 13 19 12.6 20.5 9.8h7C29 12.6 36 13 43.5 15 36 16.5 12 16.5 4.5 15Z M4.5 17.9c7.5-1.3 31.5-1.3 39 0C36 19.8 29 20.2 27.5 22.5h-7C19 20.2 12 19.8 4.5 17.9Z M22.7 5.6h2.6v3.4h-2.6Z|S1.7:M24 33L13 44.5 M24 33L35 44.5" },
            { "machine", "F:M6 8h36a2 2 0 0 1 2 2v27a2 2 0 0 1-2 2h-36a2 2 0 0 1-2-2v-27a2 2 0 0 1 2-2Z|X:M7 12h12.5v6.5h-12.5Z M7.1 22.6a1.5 1.5 0 1 0 3 0a1.5 1.5 0 1 0-3 0Z M11.7 22.6a1.5 1.5 0 1 0 3 0a1.5 1.5 0 1 0-3 0Z M16.3 22.6a1.5 1.5 0 1 0 3 0a1.5 1.5 0 1 0-3 0Z M23 12.5h3.8v4.4h-3.8Z M23 18.2h3.8v4.4h-3.8Z M23 23.9h3.8v4.4h-3.8Z M23 29.6h3.8v4.4h-3.8Z M27.9 12.5h3.8v4.4h-3.8Z M27.9 18.2h3.8v4.4h-3.8Z M27.9 23.9h3.8v4.4h-3.8Z M27.9 29.6h3.8v4.4h-3.8Z M32.8 12.5h3.8v4.4h-3.8Z M32.8 18.2h3.8v4.4h-3.8Z M32.8 23.9h3.8v4.4h-3.8Z M32.8 29.6h3.8v4.4h-3.8Z M37.7 12.5h3.8v4.4h-3.8Z M37.7 18.2h3.8v4.4h-3.8Z M37.7 23.9h3.8v4.4h-3.8Z M37.7 29.6h3.8v4.4h-3.8Z|C1.2:M8.6 27v8.5 M13.2 27v8.5 M17.8 27v8.5" },
            { "perc", "S1.5:M8.5 33l-2 11 M19.5 33l2 11|F:M6 6a8 2.2 0 0 1 16 0v2a8 2.2 0 0 1-16 0Z M6.5 10a8 2.2 0 0 0 15 0c2 7 1.6 15.5-1.6 24.5-1.4.9-10.4.9-11.8 0C4.9 25.5 4.5 17 6.5 10Z|C1:M5.3 20a10 2.3 0 0 0 17.4 0|X:M9.6 12.9h1.5v5.5h-1.5Z M16.9 12.9h1.5v5.5h-1.5Z|S1.5:M28.5 36l-2 8 M39.5 36l2 8|F:M26 9a8 2.2 0 0 1 16 0v2a8 2.2 0 0 1-16 0Z M26.5 13a8 2.2 0 0 0 15 0c2 7 1.6 15.5-1.6 24.5-1.4.9-10.4.9-11.8 0C24.9 28.5 24.5 20 26.5 13Z|C1:M25.3 23a10 2.3 0 0 0 17.4 0|X:M29.6 15.9h1.5v5.5h-1.5Z M36.9 15.9h1.5v5.5h-1.5Z" },
            { "shaker", "R42,.86,24|F:M24 1c5.2 0 8.8 4.2 8.8 9.8 0 5.2-2.7 9-6.3 11.2h-5C17.9 19.8 15.2 16 15.2 10.8 15.2 5.2 18.8 1 24 1Z M21.5 23.2h5l-.5 3h-4Z M22.3 27.4h3.4l1.1 17a2.8 2.2 0 0 1-5.6 0Z|C1:M15.3 13.8q8.7 3 17.4 0" },
            { "clap", "R18,.98,25|S3.9:M15.6 26V13.5 M21.2 24V7.8 M26.8 24V7 M32.4 26V11 M17 35L8.5 25.5|F:M13.65 24.5h20.7v9c0 4-2.3 6.5-5 7.8h-10C16 39.5 13.65 37 13.65 33Z M19.5 42.5h9.5V47h-9.5Z" },
            { "doira", "F:M3.5 24a20.5 20.5 0 1 0 41 0a20.5 20.5 0 1 0-41 0Z|C1.1:M8.1 24a15.9 15.9 0 1 0 31.8 0a15.9 15.9 0 1 0-31.8 0Z|X:M40.75 24a1.45 1.45 0 1 0 2.9 0a1.45 1.45 0 1 0-2.9 0Z M38.31 33.1a1.45 1.45 0 1 0 2.9 0a1.45 1.45 0 1 0-2.9 0Z M31.65 39.76a1.45 1.45 0 1 0 2.9 0a1.45 1.45 0 1 0-2.9 0Z M22.55 42.2a1.45 1.45 0 1 0 2.9 0a1.45 1.45 0 1 0-2.9 0Z M13.45 39.76a1.45 1.45 0 1 0 2.9 0a1.45 1.45 0 1 0-2.9 0Z M6.79 33.1a1.45 1.45 0 1 0 2.9 0a1.45 1.45 0 1 0-2.9 0Z M4.35 24a1.45 1.45 0 1 0 2.9 0a1.45 1.45 0 1 0-2.9 0Z M6.79 14.9a1.45 1.45 0 1 0 2.9 0a1.45 1.45 0 1 0-2.9 0Z M13.45 8.24a1.45 1.45 0 1 0 2.9 0a1.45 1.45 0 1 0-2.9 0Z M22.55 5.8a1.45 1.45 0 1 0 2.9 0a1.45 1.45 0 1 0-2.9 0Z M31.65 8.24a1.45 1.45 0 1 0 2.9 0a1.45 1.45 0 1 0-2.9 0Z M38.31 14.9a1.45 1.45 0 1 0 2.9 0a1.45 1.45 0 1 0-2.9 0Z" },
            { "bass", "R45,.66,14.5|F:M26.3 27c.2-4 1.5-7.5 4-8.5 2.3-.8 3.7 1 3.3 3.5-.4 2.8-1.6 4.5-.8 7 .9 3 3 5 3 9.7 0 6.5-5.2 10.3-11.8 10.3S12.2 45.2 12.2 38.7c0-4.6 2.7-6.5 3.3-9.7.5-3-2.2-6-2.8-10-.4-3 1.4-5.3 4-4.3 3.2 1.3 4.6 6 4.9 12.3Z|X:M19.5 32.5h9v2.6h-9Z M20.4 41h7.2v2.6h-7.2Z M30.1 38.5a1.3 1.3 0 1 0 2.6 0a1.3 1.3 0 1 0-2.6 0Z M29.7 42.4a1.3 1.3 0 1 0 2.6 0a1.3 1.3 0 1 0-2.6 0Z|K.9:M22.2 22h3.6v9h-3.6Z|F:M22.5 -12h3l.5 42h-4Z|C.8:M21.5 -6.8h5 M21.5 -2h5 M21.5 2.4h5 M21.5 6.4h5 M21.5 10h5 M21.5 13.1h5 M21.5 15.8h5 M21.5 18.1h5|F:M22.3-12.5l-1.5-8.5 2.2-1.5h3.2l1 1.5-1.5 8.5Z|S1.7:M17.7-19.5h2.8 M18-15.5h3.2 M27.5-19.5h2.8 M27-15.5h3.2" },
            { "bass808", "F:M4 11h40a2 2 0 0 1 2 2v22a2 2 0 0 1-2 2h-40a2 2 0 0 1-2-2v-22a2 2 0 0 1 2-2Z|X:M5.5 30.5h1.6v3.5h-1.6Z M7.9 30.5h1.6v3.5h-1.6Z M10.3 30.5h1.6v3.5h-1.6Z M12.7 30.5h1.6v3.5h-1.6Z M15.1 30.5h1.6v3.5h-1.6Z M17.5 30.5h1.6v3.5h-1.6Z M19.9 30.5h1.6v3.5h-1.6Z M22.3 30.5h1.6v3.5h-1.6Z M24.7 30.5h1.6v3.5h-1.6Z M27.099999999999998 30.5h1.6v3.5h-1.6Z M29.5 30.5h1.6v3.5h-1.6Z M31.9 30.5h1.6v3.5h-1.6Z M34.3 30.5h1.6v3.5h-1.6Z M36.7 30.5h1.6v3.5h-1.6Z M39.1 30.5h1.6v3.5h-1.6Z M41.5 30.5h1.6v3.5h-1.6Z|C1.9:M10.7 18.1a2.3 2.3 0 1 0 4.6 0a2.3 2.3 0 1 0-4.6 0Z M10.2 24.2a2.8 2.8 0 1 0 5.6 0a2.8 2.8 0 1 0-5.6 0Z M32.7 18.1a2.3 2.3 0 1 0 4.6 0a2.3 2.3 0 1 0-4.6 0Z M32.2 24.2a2.8 2.8 0 1 0 5.6 0a2.8 2.8 0 1 0-5.6 0Z M20.5 21.2c0-4 1.3-5.7 3.5-5.7s3.5 1.7 3.5 5.7-1.3 5.7-3.5 5.7-3.5-1.7-3.5-5.7Z" },
            { "guitar", "R45,.76,18.5|F:M24 23.5c-2.6 0-4 .9-6 .9-3 0-4.7 2.6-4.3 5.3.3 2.1 1.3 3.2.3 5.3-1.6 2.8-3.5 4.3-3.5 7.5 0 5 5.5 7.5 13.5 7.5s13.5-2.5 13.5-7.5c0-3.2-1.9-4.7-3.5-7.5-1-2.1 0-3.2.3-5.3.4-2.7-1.3-5.3-4.3-5.3-2 0-3.4-.9-6-.9Z|C1:M19.5 33.5a4.5 4.5 0 1 0 9 0a4.5 4.5 0 1 0-9 0Z|X:M21.1 33.5a2.9 2.9 0 1 0 5.8 0a2.9 2.9 0 1 0-5.8 0Z M18.5 42h11v1.7h-11Z|K.8:M22.4 20h3.2v8h-3.2Z|F:M22.75 -3h2.5l.5 29.5h-3.5Z|C.8:M21.5 1.5h5 M21.5 5.5h5 M21.5 9.3h5 M21.5 12.7h5 M21.5 15.7h5 M21.5 18.4h5|F:M21.6-12.5l.8-1h3.2l.8 1-.6 8.5h-3.6Z|S1.3:M19.6-11h1.8 M19.6-8.5h1.8 M19.6-6h1.8 M26.6-11h1.8 M26.6-8.5h1.8 M26.6-6h1.8" },
            { "eguitar", "R45,.76,18.5|F:M26.5 26c.3-3.5 1.5-6 3.6-6.8 2.2-.8 3.3.8 3 3-.3 2.6-1.6 4-.9 6.6.8 3 3.6 5.2 3.6 10.2 0 6.5-5.3 10-11.8 10S12.2 45.5 12.2 39c0-4.5 3-6.6 3.5-10 .4-2.7-1.6-5-2.1-8-.5-2.6 1.3-4.8 3.6-4 2.8 1 4 4.5 4.3 9Z|X:M19.8 30.5h8.4v1.6h-8.4Z M19.8 34.6h8.4v1.6h-8.4Z M20.6 39.5h6.8v2.2h-6.8Z M30 40a1.2 1.2 0 1 0 2.4 0a1.2 1.2 0 1 0-2.4 0Z M28.6 43.6a1.2 1.2 0 1 0 2.4 0a1.2 1.2 0 1 0-2.4 0Z|C.9:M16.5 29.5c1.5 3 1 6-.5 9|K.8:M22.4 22h3.2v7h-3.2Z|F:M22.75 -3h2.5l.5 31.5h-3.5Z|C.8:M21.5 1.8h5 M21.5 6.3h5 M21.5 10.3h5 M21.5 14h5 M21.5 17.3h5 M21.5 20.2h5|F:M22.6-3.5L21.5-13c1.8-2.2 5.3-1.4 5.3 1.2l-1.3 8.3Z|S1.2:M19.2-12h1.8 M19.3-9.8h1.9 M19.5-7.6h1.9 M19.7-5.4h1.9" },
            { "dutar", "R45,.66,14.5|F:M24 23.5c-1.6 5.5-8.5 9.5-8.5 17 0 5.5 3.7 9 8.5 9s8.5-3.5 8.5-9c0-7.5-6.9-11.5-8.5-17Z|C.8:M22.6 32v11 M25.4 32v11|X:M20.5 43h7v1.5h-7Z|F:M22.85 -17h2.3l.5 44h-3.3Z|C.8:M21.5 -12.1h5 M21.5 -7.5h5 M21.5 -3.3h5 M21.5 0.4h5 M21.5 3.8h5 M21.5 6.8h5 M21.5 9.3h5 M21.5 11.5h5 M21.5 13.3h5|F:M22.5-17.5l-.3-4.5h3.6l-.3 4.5Z|S1.9:M18.5-20.5h3.5 M26-18.5h3.5" },
            { "amp", "S1.6:M17 6V3.5h14V6|F:M5.5 6h37a1.5 1.5 0 0 1 1.5 1.5v33a1.5 1.5 0 0 1-1.5 1.5h-37a1.5 1.5 0 0 1-1.5-1.5v-33a1.5 1.5 0 0 1 1.5-1.5Z M7.5 42h4v2h-4Z M36.5 42h4v2h-4Z|C1:M4 14h40|X:M6.75 10a1.25 1.25 0 1 0 2.5 0a1.25 1.25 0 1 0-2.5 0Z M10.75 10a1.25 1.25 0 1 0 2.5 0a1.25 1.25 0 1 0-2.5 0Z M14.75 10a1.25 1.25 0 1 0 2.5 0a1.25 1.25 0 1 0-2.5 0Z M18.75 10a1.25 1.25 0 1 0 2.5 0a1.25 1.25 0 1 0-2.5 0Z M22.75 10a1.25 1.25 0 1 0 2.5 0a1.25 1.25 0 1 0-2.5 0Z M26.75 10a1.25 1.25 0 1 0 2.5 0a1.25 1.25 0 1 0-2.5 0Z M36 8.8h4.5v2.4h-4.5Z|C1:M7 17h34v22H7Z|C.7:M7 17l22 22 M11.25 17l22 22 M15.5 17l22 22 M41 17l-22 22 M36.75 17l-22 22 M32.5 17l-22 22 M7 21.25L24.75 39 M7 25.5L20.5 39 M7 29.75L16.25 39 M7 34l5 5 M19.75 17L41 38.25 M24 17l17 17 M28.25 17L41 29.75 M32.5 17l8.5 8.5 M36.75 17L41 21.25 M41 21.25L23.25 39 M41 25.5L27.5 39 M41 29.75L31.75 39 M41 34l-5 5 M28.25 17L7 38.25 M24 17L7 34 M19.75 17L7 29.75 M15.5 17L7 25.5 M11.25 17L7 21.25" },
            { "keys", "F:M5 5.5h38v2.6h-38Z M6.5 9.3h35v12.7h-35Z M4 23.2h40v7.3H4Z M9 31.8h30v9.4h-30Z M4.6 30.5h2.6v13h-2.6Z M40.8 30.5h2.6v13h-2.6Z M6.5 42.4h35v1.7h-35Z|C.9:M9.5 12h11.5v7.3H9.5Z M27 12h11.5v7.3H27Z M12 34h24|C.9:M7.71 24.6v5.9 M9.43 24.6v5.9 M11.14 24.6v5.9 M12.86 24.6v5.9 M14.57 24.6v5.9 M16.29 24.6v5.9 M18 24.6v5.9 M19.71 24.6v5.9 M21.43 24.6v5.9 M23.14 24.6v5.9 M24.86 24.6v5.9 M26.57 24.6v5.9 M28.29 24.6v5.9 M30 24.6v5.9 M31.71 24.6v5.9 M33.43 24.6v5.9 M35.14 24.6v5.9 M36.86 24.6v5.9 M38.57 24.6v5.9 M40.29 24.6v5.9|X:M7.17 24.6h1.1v3.54h-1.1Z M8.88 24.6h1.1v3.54h-1.1Z M12.31 24.6h1.1v3.54h-1.1Z M14.02 24.6h1.1v3.54h-1.1Z M15.74 24.6h1.1v3.54h-1.1Z M19.17 24.6h1.1v3.54h-1.1Z M20.88 24.6h1.1v3.54h-1.1Z M24.31 24.6h1.1v3.54h-1.1Z M26.02 24.6h1.1v3.54h-1.1Z M27.74 24.6h1.1v3.54h-1.1Z M31.17 24.6h1.1v3.54h-1.1Z M32.88 24.6h1.1v3.54h-1.1Z M36.31 24.6h1.1v3.54h-1.1Z M38.02 24.6h1.1v3.54h-1.1Z M39.74 24.6h1.1v3.54h-1.1Z|F:M21.2 41h1.4v2.2h-1.4Z M25.4 41h1.4v2.2h-1.4Z" },
            { "organ", "F:M5.5 5h37a1.5 1.5 0 0 1 1.5 1.5v24a1.5 1.5 0 0 1-1.5 1.5h-37a1.5 1.5 0 0 1-1.5-1.5v-24a1.5 1.5 0 0 1 1.5-1.5Z M6 33h3v11.5h-3Z M39 33h3v11.5h-3Z M11 37h26v1.8h-26Z|C1:M4 14.5h40 M4 23.3h40|C1.5:M7 7.5v3 M10.4 7.5v5 M13.8 7.5v4 M17.2 7.5v2.5 M20.6 7.5v5 M24 7.5v3.5 M27.4 7.5v4.5 M30.8 7.5v2.5 M34.2 7.5v5 M37.6 7.5v3 M41 7.5v4|C.9:M8.57 15.5v7 M11.14 15.5v7 M13.71 15.5v7 M16.29 15.5v7 M18.86 15.5v7 M21.43 15.5v7 M24 15.5v7 M26.57 15.5v7 M29.14 15.5v7 M31.71 15.5v7 M34.29 15.5v7 M36.86 15.5v7 M39.43 15.5v7|X:M7.75 15.5h1.65v4.2h-1.65Z M10.32 15.5h1.65v4.2h-1.65Z M15.46 15.5h1.65v4.2h-1.65Z M18.03 15.5h1.65v4.2h-1.65Z M20.61 15.5h1.65v4.2h-1.65Z M25.75 15.5h1.65v4.2h-1.65Z M28.32 15.5h1.65v4.2h-1.65Z M33.46 15.5h1.65v4.2h-1.65Z M36.03 15.5h1.65v4.2h-1.65Z M38.61 15.5h1.65v4.2h-1.65Z|C.9:M8.57 24.3v7 M11.14 24.3v7 M13.71 24.3v7 M16.29 24.3v7 M18.86 24.3v7 M21.43 24.3v7 M24 24.3v7 M26.57 24.3v7 M29.14 24.3v7 M31.71 24.3v7 M34.29 24.3v7 M36.86 24.3v7 M39.43 24.3v7|X:M7.75 24.3h1.65v4.2h-1.65Z M10.32 24.3h1.65v4.2h-1.65Z M15.46 24.3h1.65v4.2h-1.65Z M18.03 24.3h1.65v4.2h-1.65Z M20.61 24.3h1.65v4.2h-1.65Z M25.75 24.3h1.65v4.2h-1.65Z M28.32 24.3h1.65v4.2h-1.65Z M33.46 24.3h1.65v4.2h-1.65Z M36.03 24.3h1.65v4.2h-1.65Z M38.61 24.3h1.65v4.2h-1.65Z" },
            { "synth", "F:M3.5 11h41a1.5 1.5 0 0 1 1.5 1.5v23a1.5 1.5 0 0 1-1.5 1.5h-41a1.5 1.5 0 0 1-1.5-1.5v-23a1.5 1.5 0 0 1 1.5-1.5Z|X:M4.65 15.4a1.35 1.35 0 1 0 2.7 0a1.35 1.35 0 1 0-2.7 0Z M9.05 15.4a1.35 1.35 0 1 0 2.7 0a1.35 1.35 0 1 0-2.7 0Z M13.45 15.4a1.35 1.35 0 1 0 2.7 0a1.35 1.35 0 1 0-2.7 0Z M17.85 15.4a1.35 1.35 0 1 0 2.7 0a1.35 1.35 0 1 0-2.7 0Z M22.25 15.4a1.35 1.35 0 1 0 2.7 0a1.35 1.35 0 1 0-2.7 0Z M4.65 20a1.35 1.35 0 1 0 2.7 0a1.35 1.35 0 1 0-2.7 0Z M9.05 20a1.35 1.35 0 1 0 2.7 0a1.35 1.35 0 1 0-2.7 0Z M13.45 20a1.35 1.35 0 1 0 2.7 0a1.35 1.35 0 1 0-2.7 0Z M17.85 20a1.35 1.35 0 1 0 2.7 0a1.35 1.35 0 1 0-2.7 0Z M22.25 20a1.35 1.35 0 1 0 2.7 0a1.35 1.35 0 1 0-2.7 0Z M38 13.8h5.4v3h-5.4Z|C1.1:M28.5 13.8v7.5 M31.5 13.8v7.5 M34.5 13.8v7.5|C1:M2 24h44 M7 24v13|C.9:M10.23 24.6v12.4 M12.86 24.6v12.4 M15.49 24.6v12.4 M18.11 24.6v12.4 M20.74 24.6v12.4 M23.37 24.6v12.4 M26 24.6v12.4 M28.63 24.6v12.4 M31.26 24.6v12.4 M33.89 24.6v12.4 M36.51 24.6v12.4 M39.14 24.6v12.4 M41.77 24.6v12.4|X:M9.39 24.6h1.68v7.44h-1.68Z M12.02 24.6h1.68v7.44h-1.68Z M17.27 24.6h1.68v7.44h-1.68Z M19.9 24.6h1.68v7.44h-1.68Z M22.53 24.6h1.68v7.44h-1.68Z M27.79 24.6h1.68v7.44h-1.68Z M30.42 24.6h1.68v7.44h-1.68Z M35.67 24.6h1.68v7.44h-1.68Z M38.3 24.6h1.68v7.44h-1.68Z M40.93 24.6h1.68v7.44h-1.68Z" },
            { "pad", "S2.6:M3 13c7-7.5 14 7.5 21 0s14 7.5 21 0 M3 24c7-7.5 14 7.5 21 0s14 7.5 21 0 M3 35c7-7.5 14 7.5 21 0s14 7.5 21 0" },
            { "strings", "R45,.78,19.5|F:M24 20c-2.4 0-3.6.8-5.2.9-3 .2-4.7 2.2-4.3 5 .3 2 1.5 3 2.6 4.2l-2 .2c2.6 1.4 2.6 4.4.3 5.8-2.2 1-3.4 3-3.4 5.2 0 4.5 5 7 12 7s12-2.5 12-7c0-2.2-1.2-4.2-3.4-5.2-2.3-1.4-2.3-4.4.3-5.8l-2-.2c1.1-1.2 2.3-2.2 2.6-4.2.4-2.8-1.3-4.8-4.3-5-1.6-.1-2.8-.9-5.2-.9Z|C1.1:M19.8 29.5c-1.7 1 .8 5-1.1 6.8 M28.2 29.5c1.7 1-.8 5 1.1 6.8 M20.8 36h6.4|X:M22.4 38.5h3.2l-.6 7.5h-2Z|K.8:M22.6 15h2.8l.6 17h-4Z|F:M22.9-1h2.2l.8 33h-3.8Z M22.7-1.8l.2-6h2.2l.2 6Z M21.8 -9.3a2.2 2.2 0 1 0 4.4 0a2.2 2.2 0 1 0-4.4 0Z|S1.3:M19.5-6.5h9 M19.5-3.7h9" },
            { "harp", "S2.5:M10.5 42V7.5|F:M9 8c1-4.5 5-5 7-2.5C18.5 8.8 21 12 25.5 12 31 12 32 5.5 39 5.5v3.2c-5 0-6.5 6.8-13.5 6.8-6 0-8.5-3.5-11-6.3Z M36 8l3.5 1.8L18 42h-7Z M7 42h13v2.8H7Z|S.9:M14 11v27 M17.5 14v19 M21 16v12 M24.5 16.5v7 M28 16.5v2" },
            { "brass", "R-38,.98,22|S1.9:M1 20h34|F:M-1.5 17.6h2.6l1.9 1.5v1.8l-1.9 1.5h-2.6Z M30 19c6-.3 10.5-2.5 14.5-8h1.5v18h-1.5c-4-5.5-8.5-7.7-14.5-8Z|S1.7:M8.5 20v5a4 4 0 0 0 4 4h17a4 4 0 0 0 4-4v-5|K.7:M14.4 13.5h2.8v18h-2.8Z M18.9 13.5h2.8v18h-2.8Z M23.4 13.5h2.8v18h-2.8Z|F:M15.200000000000001 13.5h1.1999999999999997a0.8 0.8 0 0 1 0.8 0.8v16.4a0.8 0.8 0 0 1-0.8 0.8h-1.1999999999999997a0.8 0.8 0 0 1-0.8-0.8v-16.4a0.8 0.8 0 0 1 0.8-0.8Z M19.7 13.5h1.1999999999999997a0.8 0.8 0 0 1 0.8 0.8v16.4a0.8 0.8 0 0 1-0.8 0.8h-1.1999999999999997a0.8 0.8 0 0 1-0.8-0.8v-16.4a0.8 0.8 0 0 1 0.8-0.8Z M24.2 13.5h1.1999999999999997a0.8 0.8 0 0 1 0.8 0.8v16.4a0.8 0.8 0 0 1-0.8 0.8h-1.1999999999999997a0.8 0.8 0 0 1-0.8-0.8v-16.4a0.8 0.8 0 0 1 0.8-0.8Z M14.6 10.8h2.4a0.5 0.5 0 0 1 0.5 0.5v0.30000000000000004a0.5 0.5 0 0 1-0.5 0.5h-2.4a0.5 0.5 0 0 1-0.5-0.5v-0.30000000000000004a0.5 0.5 0 0 1 0.5-0.5Z M19.099999999999998 10.8h2.4a0.5 0.5 0 0 1 0.5 0.5v0.30000000000000004a0.5 0.5 0 0 1-0.5 0.5h-2.4a0.5 0.5 0 0 1-0.5-0.5v-0.30000000000000004a0.5 0.5 0 0 1 0.5-0.5Z M23.599999999999998 10.8h2.4a0.5 0.5 0 0 1 0.5 0.5v0.30000000000000004a0.5 0.5 0 0 1-0.5 0.5h-2.4a0.5 0.5 0 0 1-0.5-0.5v-0.30000000000000004a0.5 0.5 0 0 1 0.5-0.5Z|S1:M15.8 11v3 M20.3 11v3 M24.8 11v3" },
            { "sax", "S2.1:M19.2 11.5V8.5C19.2 4.5 14.5 3.5 11.5 6L7.5 9.5|F:M17.5 11h3.6L23 28c.4 5.8 1.7 8.3 4.6 8.3s4-2.3 4-6.3v-5c0-2.2-.9-4-2.4-5.4l11.8-1.6c-1.8 1.8-2.9 4-2.9 7v6c0 8-4.2 12.5-10.5 12.5C20.6 43.5 17 38 16.7 29Z|C.9:M31.6 25.5l6.5-.8|X:M18.4 15a1 1 0 1 0 2 0a1 1 0 1 0-2 0Z M18.6 18.2a1 1 0 1 0 2 0a1 1 0 1 0-2 0Z M18.8 21.4a1 1 0 1 0 2 0a1 1 0 1 0-2 0Z M19 24.6a1 1 0 1 0 2 0a1 1 0 1 0-2 0Z M19.6 29a1 1 0 1 0 2 0a1 1 0 1 0-2 0Z M20.8 33a1 1 0 1 0 2 0a1 1 0 1 0-2 0Z|S1.1:M24 13.5v9 M14.5 26v8|F:M23.5 13a1.1 1.1 0 1 0 2.2 0a1.1 1.1 0 1 0-2.2 0Z M23.7 17.5a1.1 1.1 0 1 0 2.2 0a1.1 1.1 0 1 0-2.2 0Z M23.9 22a1.1 1.1 0 1 0 2.2 0a1.1 1.1 0 1 0-2.2 0Z" },
            { "flute", "R45,.86,24|F:M23.4 -3h1.2000000000000002a1 1 0 0 1 1 1v11a1 1 0 0 1-1 1h-1.2000000000000002a1 1 0 0 1-1-1v-11a1 1 0 0 1 1-1Z M22.7 11h2.6v22h-2.6Z M23.7 34h0.6000000000000001a1 1 0 0 1 1 1v14a1 1 0 0 1-1 1h-0.6000000000000001a1 1 0 0 1-1-1v-14a1 1 0 0 1 1-1Z|S1.5:M21.5 11h5 M21.5 33.5h5|X:M23 3.5a1 1 0 1 0 2 0a1 1 0 1 0-2 0Z M23.25 15a0.75 0.75 0 1 0 1.5 0a0.75 0.75 0 1 0-1.5 0Z M23.25 18a0.75 0.75 0 1 0 1.5 0a0.75 0.75 0 1 0-1.5 0Z M23.25 21a0.75 0.75 0 1 0 1.5 0a0.75 0.75 0 1 0-1.5 0Z M23.25 25a0.75 0.75 0 1 0 1.5 0a0.75 0.75 0 1 0-1.5 0Z M23.25 28a0.75 0.75 0 1 0 1.5 0a0.75 0.75 0 1 0-1.5 0Z M23.25 31a0.75 0.75 0 1 0 1.5 0a0.75 0.75 0 1 0-1.5 0Z M23.25 38a0.75 0.75 0 1 0 1.5 0a0.75 0.75 0 1 0-1.5 0Z M23.25 42a0.75 0.75 0 1 0 1.5 0a0.75 0.75 0 1 0-1.5 0Z|F:M25.5 15a1.1 1.1 0 1 0 2.2 0a1.1 1.1 0 1 0-2.2 0Z M25.5 18a1.1 1.1 0 1 0 2.2 0a1.1 1.1 0 1 0-2.2 0Z M25.5 21a1.1 1.1 0 1 0 2.2 0a1.1 1.1 0 1 0-2.2 0Z M25.5 25a1.1 1.1 0 1 0 2.2 0a1.1 1.1 0 1 0-2.2 0Z M25.5 28a1.1 1.1 0 1 0 2.2 0a1.1 1.1 0 1 0-2.2 0Z M25.5 31a1.1 1.1 0 1 0 2.2 0a1.1 1.1 0 1 0-2.2 0Z M25.5 38a1.1 1.1 0 1 0 2.2 0a1.1 1.1 0 1 0-2.2 0Z M25.5 42a1.1 1.1 0 1 0 2.2 0a1.1 1.1 0 1 0-2.2 0Z" },
            { "fx", "F:M8 8h32a4 4 0 0 1 4 4v24a4 4 0 0 1-4 4h-32a4 4 0 0 1-4-4v-24a4 4 0 0 1 4-4Z|X:M22 12.5l2.6 7.9L32.5 23l-7.9 2.6L22 33.5l-2.6-7.9L11.5 23l7.9-2.6Z M34.5 26.5l1.3 3.7 3.7 1.3-3.7 1.3-1.3 3.7-1.3-3.7-3.7-1.3 3.7-1.3Z M34 12l.9 2.6 2.6.9-2.6.9L34 19l-.9-2.6-2.6-.9 2.6-.9Z" },
            { "riser", "F:M8 8h32a4 4 0 0 1 4 4v24a4 4 0 0 1-4 4h-32a4 4 0 0 1-4-4v-24a4 4 0 0 1 4-4Z|X:M8.5 35.5C22 34.5 32 27 39.5 12.5v23Z" },
            { "vinyl", "F:M3.5 24a20.5 20.5 0 1 0 41 0a20.5 20.5 0 1 0-41 0Z|C.8:M6 24a18 18 0 1 0 36 0a18 18 0 1 0-36 0Z M8.4 24a15.6 15.6 0 1 0 31.2 0a15.6 15.6 0 1 0-31.2 0Z M10.8 24a13.2 13.2 0 1 0 26.4 0a13.2 13.2 0 1 0-26.4 0Z M13.2 24a10.8 10.8 0 1 0 21.6 0a10.8 10.8 0 1 0-21.6 0Z|C1.2:M16.4 24a7.6 7.6 0 1 0 15.2 0a7.6 7.6 0 1 0-15.2 0Z|X:M22.7 24a1.3 1.3 0 1 0 2.6 0a1.3 1.3 0 1 0-2.6 0Z" },
            { "vocal", "S1.5:M13.5 15v11.5c0 6.5 4 10.5 10.5 10.5s10.5-4 10.5-10.5V15|S2:M24 37v8|F:M17 10.5a7 7 0 0 1 14 0V19H17Z M17.3 20.3h13.4V31.5a3 3 0 0 1-3 3h-7.4a3 3 0 0 1-3-3Z|C.8:M17 9.5h14 M17 12.5h14 M17 15.5h14 M20.5 4v15 M24 3v16 M27.5 4v15|X:M22.5 25a1.5 1.5 0 1 0 3 0a1.5 1.5 0 1 0-3 0Z|S1.9:M12 19h3 M33 19h3" },
            { "singer", "F:M10.5 12.5c0-5 3.2-8.5 8-8.5s8 3.5 8 8.5c0 4-1.5 7.5-3.8 9.5v3.2c5.3 1.4 11 3.3 11.8 8.3L35.5 44h-34l1-10.5C3.3 28.5 9 26.6 14.3 25.2V22c-2.3-2-3.8-5.5-3.8-9.5Z|K1.5:M36.5 17.5a4 4 0 0 1 8 0V28h-8Z M40.5 26v19|F:M37 17.5a3.5 3.5 0 0 1 7 0V22h-7Z M37 23.2h7V29a1.5 1.5 0 0 1-1.5 1.5h-4A1.5 1.5 0 0 1 37 29Z|C.7:M37 16.5h7 M37 19.2h7|S1.7:M40.5 31v13.5" },
            { "choir", "F:M5.7 12a3.8 4.56 0 1 0 7.6 0a3.8 4.56 0 1 0-7.6 0Z M1.9 28.15c0-7.5 2.09-9.97 7.6-9.97s7.6 2.85 7.6 9.97Z M34.7 12a3.8 4.56 0 1 0 7.6 0a3.8 4.56 0 1 0-7.6 0Z M30.9 28.15c0-7.5 2.09-9.97 7.6-9.97s7.6 2.85 7.6 9.97Z M20.2 9.5a3.8 4.56 0 1 0 7.6 0a3.8 4.56 0 1 0-7.6 0Z M16.4 25.65c0-7.5 2.09-9.97 7.6-9.97s7.6 2.85 7.6 9.97Z|K1.3:M12.1 25a4.4 5.28 0 1 0 8.8 0a4.4 5.28 0 1 0-8.8 0Z M7.7 43.7c0-7.5 2.42-11.55 8.8-11.55s8.8 3.3 8.8 11.55Z M27.1 25a4.4 5.28 0 1 0 8.8 0a4.4 5.28 0 1 0-8.8 0Z M22.7 43.7c0-7.5 2.42-11.55 8.8-11.55s8.8 3.3 8.8 11.55Z|F:M12.3 25a4.2 5.04 0 1 0 8.4 0a4.2 5.04 0 1 0-8.4 0Z M8.1 42.85c0-7.5 2.31-11.03 8.4-11.03s8.4 3.15 8.4 11.03Z|K.8:M27.3 25a4.2 5.04 0 1 0 8.4 0a4.2 5.04 0 1 0-8.4 0Z M23.1 42.85c0-7.5 2.31-11.03 8.4-11.03s8.4 3.15 8.4 11.03Z|F:M27.3 25a4.2 5.04 0 1 0 8.4 0a4.2 5.04 0 1 0-8.4 0Z M23.1 42.85c0-7.5 2.31-11.03 8.4-11.03s8.4 3.15 8.4 11.03Z" },
            { "bus", "F:M8 8h32a4 4 0 0 1 4 4v24a4 4 0 0 1-4 4h-32a4 4 0 0 1-4-4v-24a4 4 0 0 1 4-4Z|C2:M8 16.5c9 0 9 7.5 17 7.5h7 M8 31.5c9 0 9-7.5 17-7.5|X:M31 18.5l9 5.5-9 5.5Z" },
            { "audio", "F:M8 8h32a4 4 0 0 1 4 4v24a4 4 0 0 1-4 4h-32a4 4 0 0 1-4-4v-24a4 4 0 0 1 4-4Z|C1.8:M9 22v4 M12 19.5v9 M15 16.5v15 M18 13v22 M21 17.5v13 M24 14.5v19 M27 12v24 M30 17v14 M33 20v8 M36 18v12 M39 21.5v5" },
            { "folder", "F:M4 11.5A2.5 2.5 0 0 1 6.5 9H17l3.5 4h21a2.5 2.5 0 0 1 2.5 2.5V18H4Z M4 19.5h40v17A2.5 2.5 0 0 1 41.5 39h-35A2.5 2.5 0 0 1 4 36.5Z" },
            { "midi", "F:M3.5 24a20.5 20.5 0 1 0 41 0a20.5 20.5 0 1 0-41 0Z|C1:M6.7 24a17.3 17.3 0 1 0 34.6 0a17.3 17.3 0 1 0-34.6 0Z|X:M32.5 24a2 2 0 1 0 4 0a2 2 0 1 0-4 0Z M29.42 16.58a2 2 0 1 0 4 0a2 2 0 1 0-4 0Z M22 13.5a2 2 0 1 0 4 0a2 2 0 1 0-4 0Z M14.58 16.58a2 2 0 1 0 4 0a2 2 0 1 0-4 0Z M11.5 24a2 2 0 1 0 4 0a2 2 0 1 0-4 0Z M20.5 38h7v8h-7Z" },
        };
        return m;
    }

    // the glyph as an opacity mask of side x side pixels (kept: there are few sizes)
    inline const Image& mask (const String& key, int side)
    {
        static std::map<std::pair<String, int>, Image> cache;
        auto& img = cache[{ key, side }];
        if (img.isValid()) return img;
        if (cache.size() > 600) { cache.clear(); return mask (key, side); }
        auto& all = art();
        auto it = all.find (key);
        img = Image (Image::SingleChannel, side, side, true, SoftwareImageType());
        auto t = AffineTransform::scale ((float) side / 48.0f);
        for (auto& step : StringArray::fromTokens (it != all.end() ? it->second : all.at ("audio"), "|", {}))
        {
            const auto kind = step[0];
            if (kind == 'R')
            {
                // R<degrees>,<scale>,<middle y>: drawn upright (a guitar with its real neck is far taller than 48), then turned
                const auto q = StringArray::fromTokens (step.substring (1), ",", {});
                t = AffineTransform::translation (-24.0f, -q[2].getFloatValue()).scaled (q[1].getFloatValue()).rotated (degreesToRadians (q[0].getFloatValue())).translated (24.0f, 24.0f).followedBy (t);
                continue;
            }
            const auto d = step.fromFirstOccurrenceOf (":", false, false);
            const float w = step.substring (1).upToFirstOccurrenceOf (":", false, false).getFloatValue();
            const bool closed = d.containsChar ('Z') || d.containsChar ('z');
            auto p = Drawable::parseSVGPath (d);
            auto paint = [&] (Graphics& g)
            {
                g.setColour (Colours::white);
                if (kind == 'F' || kind == 'X' || (kind == 'K' && closed)) g.fillPath (p, t);
                const float lw = kind == 'K' ? w * 2.0f + (closed ? 0.0f : 3.0f) : w;
                if (lw > 0.0f && kind != 'F' && kind != 'X') g.strokePath (p, PathStrokeType (lw, PathStrokeType::curved, kind == 'C' ? PathStrokeType::butt : PathStrokeType::rounded), t);
            };
            if (kind == 'F' || kind == 'S') { Graphics g (img); paint (g); continue; }
            Image cut (Image::SingleChannel, side, side, true, SoftwareImageType());
            { Graphics g (cut); paint (g); }
            Image::BitmapData a (img, Image::BitmapData::readWrite), b (cut, Image::BitmapData::readOnly);
            for (int y = 0; y < side; ++y)
                for (int x = 0; x < side; ++x)
                { auto* q = a.getPixelPointer (x, y); *q = (uint8) (*q * (255 - *b.getPixelPointer (x, y)) / 255); }
        }
        return img;
    }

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
        // drawn at the screen's own pixels and set on a whole one, so the small cuts stay sharp
        const float px = jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const int side = jlimit (8, 512, roundToInt (jmin (r.getWidth(), r.getHeight()) * px));
        const float s = (float) side / px;
        const float x = std::round ((r.getCentreX() - s * 0.5f) * px) / px, y = std::round ((r.getCentreY() - s * 0.5f) * px) / px;
        g.setColour (ink);
        g.drawImageTransformed (mask (key, side), AffineTransform::scale (1.0f / px).translated (x, y), true);
    }

    // a small flat tile in the track colour with the icon in a light tint of it (mixer strips, as Logic)
    inline void drawTile (Graphics& g, const String& key, Rectangle<float> r, Colour col)
    {
        g.setColour (col);
        g.fillRoundedRectangle (r, r.getWidth() * 0.22f);
        draw (g, key, r.reduced (r.getWidth() * 0.2f), col.interpolatedWith (Colours::white, 0.72f));
    }

    inline std::unique_ptr<Drawable> asDrawable (const String& key, Colour ink)
    {
        Image img (Image::ARGB, 64, 64, true);
        { Graphics g (img); draw (g, key, { 4.0f, 4.0f, 56.0f, 56.0f }, ink); }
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
        // the exact drum by its name (every channel of the rack had the same drum kit)
        auto has = [&n] (std::initializer_list<const char*> w) 
        {
            // at the start of a word ("hat" is not in "what", "ride" not in "bride")
            for (auto x : w)
                for (int at = n.indexOf (x); at >= 0; at = n.indexOf (at + 1, x))
                    if (at == 0 || ! CharacterFunctions::isLetter (n[at - 1])) return true;
            return false;
        };
        if (has ({ "doira", "doyra", "daf" })) return "doira";
        if (has ({ "dutar", "dutor", "tanbur", "rubob", "rubab" })) return "dutar";
        if (has ({ "clap", "snap", "qarsak" })) return "clap";
        if (has ({ "snare", "rim" })) return "snare";
        if (has ({ "kick", "bd " })) return "kick";
        if (has ({ "hat", "hihat", "openhat", "hh", "cymbal", "crash", "ride" })) return "hihat";
        if (has ({ "shaker", "tamb", "maraca" })) return "shaker";
        if (has ({ "perc", "conga", "bongo" })) return "perc";
        if (n.startsWith ("tom") || n.contains (" tom")) return "tom";
        if (TrackHelpers::roleOf (t) == "rackChannel") return "drums";
        if (has ({ "backing", "bvox", "bgv", "choir", "harmon", "ad-lib", "adlib", "bek" })) return "choir";
        if (has ({ "vocal", "vox", "voice", "vokal", "acapella" })) return "vocal";
        if (n.contains ("808")) return "bass808";
        if (n.contains ("bass")) return "bass";
        if (has ({ "electric g", "el gtr", "e-gtr" })) return "eguitar";
        if (has ({ "guitar", "gtr", "gitara" })) return "guitar";
        if (has ({ "bus", "reverb", "delay", "return" })) return "bus";
        if (has ({ "drum", "beat" })) return "drums";
        if (has ({ "organ" })) return "organ";
        if (has ({ "piano", "keys", "rhodes" })) return "keys";
        if (has ({ "string", "violin", "cello", "skripka" })) return "strings";
        if (has ({ "brass", "trumpet", "horn", "karnay" })) return "brass";
        if (n.contains ("sax")) return "sax";
        if (has ({ "flute", "nay" })) return "flute";
        if (n.contains ("harp")) return "harp";
        if (n.contains ("pad")) return "pad";
        if (has ({ "riser", "sweep" })) return "riser";
        if (n.contains ("fx")) return "fx";
        if (has ({ "synth", "lead", "pluck", "arp" })) return "synth";
        if (auto inst = TrackHelpers::findInstrument (&t))
            return inst->getName().containsIgnoreCase ("4osc") || n.contains ("synth") ? "synth" : "keys";
        return "audio";
    }
}
