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
    // line, K<w> cut a shape and a rim around it (what comes next stands free of what is behind), R<deg> turn the whole.
    inline const std::map<String, const char*>& art()
    {
        static const std::map<String, const char*> m {
            { "drums", "K0:M8 9.5v27 M40 9.5v27|S2:M8 9v27 M40 9v27 M8 35l-4 8 M8 35l4 8 M40 35l-4 8 M40 35l4 8|F:M1 10.2c3-1.6 5.5-1.6 6-2.4h2c.5.8 3 .8 6 2.4-4 1-10 1-14 0Z M33 10.2c3-1.6 5.5-1.6 6-2.4h2c.5.8 3 .8 6 2.4-4 1-10 1-14 0Z|S2:M24 12v12|F:M13 9h9.6v9.5H13z M25.4 9H35v9.5h-9.6z|C1.5:M13 12.2h9.6 M25.4 12.2H35|K3:M14 32a10 10 0 1 0 20 0a10 10 0 1 0-20 0Z|S2.4:M16 40l-4 4 M32 40l4 4|F:M14 32a10 10 0 1 0 20 0a10 10 0 1 0-20 0Z|C1.6:M16.8 32a7.2 7.2 0 1 0 14.4 0a7.2 7.2 0 1 0-14.4 0Z" },
            { "kick", "S3:M11 35l-5 8 M37 35l5 8|F:M6 23a18 18 0 1 0 36 0a18 18 0 1 0-36 0Z|C1.8:M10 23a14 14 0 1 0 28 0a14 14 0 1 0-28 0Z|X:M26.5 28.5a4 4 0 1 0 8 0a4 4 0 1 0-8 0Z" },
            { "snare", "F:M4 20a20 7 0 0 1 40 0v13a20 7 0 0 1-40 0Z|C1.8:M4 20a20 7 0 0 0 40 0|C1.8:M11 29.5v7 M19.5 31.5v7.5 M28.5 31.5v7.5 M37 29.5v7|K2.6:M9 4L27 20 M39 4L21 20|S2.8:M9 4L27 20 M39 4L21 20" },
            { "tom", "F:M8 12a16 5.5 0 0 1 32 0v24a16 5.5 0 0 1-32 0Z|C1.8:M8 12a16 5.5 0 0 0 32 0|C1.8:M15 22v14 M24 23.5v15 M33 22v14|C1.5:M8 29a16 5.5 0 0 0 32 0" },
            { "hihat", "S2.4:M24 3v41 M24 35l-10 9 M24 35l10 9|K1.6:M3 16.5c9-4 17-4 18-7h6c1 3 9 3 18 7-12 2.6-30 2.6-42 0Z M3 21c12-2.4 30-2.4 42 0-9 4.6-16 5.6-21 5.6S12 25.6 3 21Z|F:M3 16.5c9-4 17-4 18-7h6c1 3 9 3 18 7-12 2.6-30 2.6-42 0Z M3 21c12-2.4 30-2.4 42 0-9 4.6-16 5.6-21 5.6S12 25.6 3 21Z" },
            { "machine", "F:M7 8h34a4 4 0 0 1 4 4v24a4 4 0 0 1-4 4H7a4 4 0 0 1-4-4V12a4 4 0 0 1 4-4Z|X:M8 12.5h14v7H8z M26.4 16a2.6 2.6 0 1 0 5.2 0a2.6 2.6 0 1 0-5.2 0Z M34.4 16a2.6 2.6 0 1 0 5.2 0a2.6 2.6 0 1 0-5.2 0Z M8 23.5h6v5H8z M16.7 23.5h6v5h-6z M25.4 23.5h6v5h-6z M34 23.5h6v5h-6z M8 31h6v5H8z M16.7 31h6v5h-6z M25.4 31h6v5h-6z M34 31h6v5h-6z" },
            { "perc", "S2.4:M10 35l-2.5 9 M19 35l2.5 9 M31 36l-2 8 M39 36l2 8|F:M5.5 7a9 3 0 0 1 18 0c2 10 .6 20-3 29h-12c-3.6-9-5-19-3-29Z M27.5 12a8 2.6 0 0 1 16 0c1.6 9 .4 17-2.6 25h-10.8c-3-8-4.2-16-2.6-25Z|C1.7:M5.5 7.6a9 3 0 0 0 18 0 M27.5 12.6a8 2.6 0 0 0 16 0|C1.4:M11 15l.6 18 M18 15l-.6 18 M33 20l.4 14 M38 20l-.4 14" },
            { "shaker", "S5:M24 26L36 43|F:M27.6 6.8c4.6 5.3 4.8 13.6.4 18.4s-11.600 4.600-16.200-.7S7 11 11.400 6.200s11.600-4.700 16.200.6Z|C1.8:M10 20.500c6.500 2 14-2 19-8.500|S2.4:M37 9l6-3 M38.500 16.500h7 M37 24l6 3" },
            { "clap", "S5.4:M15 26V13 M21.3 24V8.500 M27.600 24V9.500 M33.800 26V14 M14 35L7 26|F:M12.300 24h24.200v8.500C36.500 39.500 31.500 44 25.500 44h-2C17.500 44 12.300 40 12.300 32Z|C1.500:M18.150 13v13 M24.450 10v16 M30.700 11v15|S2.4:M38 8l3-4.500 M41 13.500l5-2.500 M42 20h4.500" },
            { "doira", "F:M4 24a20 20 0 1 0 40 0a20 20 0 1 0-40 0Z|C1.8:M8.500 24a15.500 15.500 0 1 0 31 0a15.500 15.500 0 1 0-31 0Z|K1.6:M21 5.500a3 3 0 1 0 6 0a3 3 0 1 0-6 0Z M21 42.500a3 3 0 1 0 6 0a3 3 0 1 0-6 0Z M2.500 24a3 3 0 1 0 6 0a3 3 0 1 0-6 0Z M39.500 24a3 3 0 1 0 6 0a3 3 0 1 0-6 0Z M7.900 10.900a3 3 0 1 0 6 0a3 3 0 1 0-6 0Z M34.100 10.900a3 3 0 1 0 6 0a3 3 0 1 0-6 0Z M7.900 37.100a3 3 0 1 0 6 0a3 3 0 1 0-6 0Z M34.100 37.100a3 3 0 1 0 6 0a3 3 0 1 0-6 0Z|F:M21.800 5.500a2.200 2.200 0 1 0 4.400 0a2.200 2.200 0 1 0-4.400 0Z M21.800 42.500a2.200 2.200 0 1 0 4.400 0a2.200 2.200 0 1 0-4.400 0Z M3.300 24a2.200 2.200 0 1 0 4.400 0a2.200 2.200 0 1 0-4.400 0Z M40.300 24a2.200 2.200 0 1 0 4.400 0a2.200 2.200 0 1 0-4.400 0Z M8.700 10.900a2.200 2.200 0 1 0 4.400 0a2.200 2.200 0 1 0-4.400 0Z M34.900 10.900a2.200 2.200 0 1 0 4.400 0a2.200 2.200 0 1 0-4.400 0Z M8.700 37.100a2.200 2.200 0 1 0 4.400 0a2.200 2.200 0 1 0-4.400 0Z M34.900 37.100a2.200 2.200 0 1 0 4.400 0a2.200 2.200 0 1 0-4.400 0Z" },
            { "guitar", "R40|S3.4:M24 24V4|F:M20.800-3h6.400l.6 8h-7.600Z|F:M24 20c-3 0-4.500 1.200-7 1.200-3.500 0-5.200 2.800-4.700 5.600.4 2.200 1.200 3.200-.6 5.600-3.200 4.200-3 11 2 13.600 2.800 1.500 6.800 1.600 10.300 1.600s7.500-.1 10.300-1.600c5-2.600 5.200-9.400 2-13.600-1.800-2.400-1-3.400-.6-5.600.5-2.800-1.200-5.600-4.700-5.600-2.500 0-4-1.200-7-1.200Z|X:M20 29.500a4 4 0 1 0 8 0a4 4 0 1 0-8 0Z|C2:M19 40h10|C1.1:M24 33v7" },
            { "eguitar", "R40|F:M20 23c-3-1-5.500-5.500-8-5.500-2.300 0-2.400 3.200-1.800 6 .6 3 1.200 4.300-.4 7-2.400 4-3 10.500 1.700 13.500C14.300 45.800 20 46.500 24 46.500s9.700-.7 12.500-2.500c4.700-3 4.100-9.500 1.700-13.500-1.600-2.700-1-4-.4-7 .6-2.800.5-6-1.800-6-2.500 0-5 4.500-8 5.500Z|K1.500:M24 27V2|S3.600:M24 28V2|F:M21.800 3l.4-7 7 2.200-2.800 5Z|C2:M19 31.500h10 M19 35.500h10|C1.800:M20.500 40h7|X:M31.600 39a1.500 1.500 0 1 0 3 0a1.500 1.500 0 1 0-3 0Z" },
            { "bass", "R40|F:M20 27c-3-1-4.500-6.500-7.500-6.500-2.500 0-2.500 4-1.800 6.500.7 2.700 1.200 3.800-.2 6-2.300 3.600-2.500 9.300 1.700 12 2.800 1.800 7.800 2.500 11.800 2.500s8.500-.7 11.300-2.500c4.200-2.700 4-8.400 1.700-12-1.400-2.200-.9-3.300-.2-6 .6-2.300 0-4.500-1.800-4.500-2.500 0-4 3.500-7 4.500Z|K1.500:M24 31V0|S4:M24 31V0|F:M21.600 1l-1-8h6.800l-1 8Z|S1.800:M17.500-5.500h4 M17.500-1.500h4 M26.500-5.500h4 M26.500-1.500h4|C2.400:M19 36h10|C1.800:M20.500 42h7" },
            { "dutar", "R40|F:M24 21c-2.500 4-9.500 9-9.500 16.500C14.500 43.500 19 47 24 47s9.500-3.500 9.500-9.500C33.500 30 26.500 25 24 21Z|S2.800:M24 24V-9|S1.800:M20.500-7.500h7 M20.500-4h7|C1.100:M23 26v15 M25 26v15|C1.800:M20.500 41.500h7" },
            { "keys", "F:M7 9h34a4 4 0 0 1 4 4v22a4 4 0 0 1-4 4H7a4 4 0 0 1-4-4V13a4 4 0 0 1 4-4Z|X:M9.200 13h4.600v14H9.200z M17.500 13h4.600v14h-4.600z M30.100 13h4.600v14h-4.600z|C1.600:M11.500 26v13 M19.800 26v13 M27.500 13v26 M36 26v13" },
            { "organ", "F:M7 5h34a3 3 0 0 1 3 3v32a3 3 0 0 1-3 3H7a3 3 0 0 1-3-3V8a3 3 0 0 1 3-3Z|C2:M9.500 9v4 M14.300 9v6 M19.100 9v3 M23.900 9v6 M28.700 9v4 M33.500 9v3 M38.300 9v6|C1.700:M4 19h40 M4 31h40|C1.500:M10 23v8 M16 23v8 M22 23v8 M28 23v8 M34 23v8 M40 23v8 M10 35v8 M16 35v8 M22 35v8 M28 35v8 M34 35v8 M40 35v8" },
            { "synth", "F:M6 10h36a3 3 0 0 1 3 3v22a3 3 0 0 1-3 3H6a3 3 0 0 1-3-3V13a3 3 0 0 1 3-3Z|X:M6.700 16.500a2.300 2.300 0 1 0 4.600 0a2.300 2.300 0 1 0-4.600 0Z M13.900 16.500a2.300 2.300 0 1 0 4.600 0a2.300 2.300 0 1 0-4.600 0Z M21.100 16.500a2.300 2.300 0 1 0 4.600 0a2.300 2.300 0 1 0-4.600 0Z|C2:M31 13.500v6 M36 13.500v6 M41 13.500v6|C1.700:M3 23h42|X:M7.200 23h3.800v7.500H7.200z M13.200 23H17v7.500h-3.800z M25.200 23H29v7.500h-3.800z M31.200 23H35v7.500h-3.800z M37.200 23H41v7.500h-3.800z|C1.300:M9.100 30v8 M15.100 30v8 M21.100 23v15 M27.100 30v8 M33.100 30v8 M39.100 30v8" },
            { "pad", "S4.4:M4 14c7-8 13 8 20 0s13 8 20 0 M4 25c7-8 13 8 20 0s13 8 20 0 M4 36c7-8 13 8 20 0s13 8 20 0" },
            { "strings", "R35|S2.8:M24 22V2|F:M21 1a3 3 0 1 0 6 0a3 3 0 1 0-6 0Z|S1.800:M19.500 5.500h9 M19.500 9h9|F:M24 17c-3 0-4.500 1.200-6.500 1.200-3 0-4.600 2.300-4 5 .4 2 2.300 2.900 2.300 5s-2.700 3.300-3.400 6C11.200 39 15 45 24 45s12.800-6 11.600-10.800c-.7-2.700-3.400-3.900-3.400-6s1.900-3 2.300-5c.6-2.700-1-5-4-5C28.500 18.200 27 17 24 17Z|C1.700:M19 28.500c2.200 1 .200 4.500 1.700 6 M29 28.500c-2.200 1-.2 4.500-1.700 6|C1.700:M24 20v7 M24 37v5|S2:M41 5v36" },
            { "harp", "S4:M10 42V7c6 0 9 7.500 15 7.500S33 10 37 5|S5.500:M11 42L36 9|S1.700:M16.500 14v20 M22 17v10 M27.500 16v5|F:M5 40h13v4.500H5z" },
            { "brass", "S3.200:M4 20h30|F:M1.500 16.500h3.500v7H1.500z M31 18.400c6-.4 9.500-4 14-10.400v24c-4.500-6.400-8-10-14-10.400Z|S2.800:M10 20v7a6 6 0 0 0 6 6h12a6 6 0 0 0 6-6v-7|K1.300:M16.500 12v18 M22 12v18 M27.500 12v18|S3.400:M16.500 12v18 M22 12v18 M27.500 12v18" },
            { "sax", "S3.200:M10 9.500c2-5 9-6 10 0|S5.500:M20 9v18|F:M17 24h6.500c0 8 1.500 11.500 5 11.500 3 0 4.500-2.500 4.500-7V24l12-4.500c-.5 4-2.500 6.500-5 8.500V31c0 8-4.500 13-11.500 13C20.500 44 17 37 17 24Z|X:M18.600 14a1.500 1.500 0 1 0 3 0a1.500 1.500 0 1 0-3 0Z M18.600 19a1.500 1.500 0 1 0 3 0a1.500 1.500 0 1 0-3 0Z M18.700 24a1.500 1.500 0 1 0 3 0a1.500 1.500 0 1 0-3 0Z M19.500 29.500a1.500 1.500 0 1 0 3 0a1.500 1.500 0 1 0-3 0Z" },
            { "flute", "S5.600:M5 38L43 10|X:M12.500 32.500a1.500 1.500 0 1 0 3 0a1.500 1.500 0 1 0-3 0Z M17.500 28.800a1.500 1.500 0 1 0 3 0a1.500 1.500 0 1 0-3 0Z M22.500 25.100a1.500 1.500 0 1 0 3 0a1.500 1.500 0 1 0-3 0Z M33 17.400a2 1.600 0 1 0 4 0a2 1.600 0 1 0-4 0Z|C1.500:M28 17.500l3.500 4.800" },
            { "fx", "F:M22 3l4.500 13L40 20.500 26.500 25 22 38l-4.500-13L4 20.500 17.500 16Z M38 29l2 5.500 5.500 2-5.500 2L38 44l-2-5.500-5.500-2 5.500-2Z M39 3l1.300 3.700L44 8l-3.700 1.300L39 13l-1.300-3.700L34 8l3.700-1.300Z" },
            { "riser", "F:M3 42C20 40 34 28 45 5v37Z|C2:M13 34v9 M21.500 30v13 M30 20v23 M38 10v33" },
            { "vinyl", "F:M4 24a20 20 0 1 0 40 0a20 20 0 1 0-40 0Z|C1.300:M8 24a16 16 0 1 0 32 0a16 16 0 1 0-32 0Z M12 24a12 12 0 1 0 24 0a12 12 0 1 0-24 0Z|C1.800:M17 24a7 7 0 1 0 14 0a7 7 0 1 0-14 0Z|X:M22.400 24a1.600 1.600 0 1 0 3.200 0a1.600 1.600 0 1 0-3.200 0Z" },
            { "vocal", "F:M24 3a8.500 8.500 0 0 1 8.500 8.500V22a8.500 8.500 0 0 1-17 0V11.500A8.500 8.500 0 0 1 24 3Z|C1.600:M15.500 11.500h6 M26.500 11.500h6 M15.500 16h6 M26.500 16h6 M15.500 20.500h6 M26.500 20.500h6|S3:M10.500 21v1.500a13.500 13.500 0 0 0 27 0V21 M24 36v7 M16 43.500h16" },
            { "singer", "F:M10.500 13a8.500 9.500 0 1 0 17 0a8.500 9.500 0 1 0-17 0Z M2 44c0-11 7-17.500 17-17.500S36 33 36 44Z|K2:M35 16.500a4.800 4.800 0 1 0 9.600 0a4.800 4.800 0 1 0-9.600 0Z M39.800 21v22|F:M35.500 16.500a4.300 4.300 0 1 0 8.600 0a4.300 4.300 0 1 0-8.600 0Z|S3.200:M39.800 23v20" },
            { "choir", "F:M5.500 15a5.500 6 0 1 0 11 0a5.500 6 0 1 0-11 0Z M1 39c0-9 4-14.500 10-14.500S21 30 21 39Z M31.500 15a5.500 6 0 1 0 11 0a5.500 6 0 1 0-11 0Z M27 39c0-9 4-14.500 10-14.500S47 30 47 39Z|K2.800:M17 17.500a7 7.500 0 1 0 14 0a7 7.500 0 1 0-14 0Z M11 44c0-10 5-15.500 13-15.500S37 34 37 44Z|F:M17 17.500a7 7.500 0 1 0 14 0a7 7.500 0 1 0-14 0Z M11 44c0-10 5-15.500 13-15.500S37 34 37 44Z" },
            { "amp", "F:M7 5h34a3 3 0 0 1 3 3v32a3 3 0 0 1-3 3H7a3 3 0 0 1-3-3V8a3 3 0 0 1 3-3Z|C1.700:M4 15h40|X:M8 10a1.700 1.700 0 1 0 3.400 0a1.700 1.700 0 1 0-3.400 0Z M14 10a1.700 1.700 0 1 0 3.400 0a1.700 1.700 0 1 0-3.400 0Z M20 10a1.700 1.700 0 1 0 3.400 0a1.700 1.700 0 1 0-3.400 0Z|C2:M33 10h6|C1.800:M13 29a11 11 0 1 0 22 0a11 11 0 1 0-22 0Z M19.500 29a4.500 4.500 0 1 0 9 0a4.500 4.500 0 1 0-9 0Z" },
            { "bus", "S4.200:M4 11c11 0 12 13 22 13h8 M4 37c11 0 12-13 22-13|F:M32 14.500L46 24 32 33.500Z" },
            { "folder", "F:M4 12a4 4 0 0 1 4-4h9.500l4.500 5H40a4 4 0 0 1 4 4v19a4 4 0 0 1-4 4H8a4 4 0 0 1-4-4Z|C1.800:M4 19h40" },
            { "midi", "F:M4 24a20 20 0 1 0 40 0a20 20 0 1 0-40 0Z|X:M9.500 25a2.500 2.500 0 1 0 5 0a2.500 2.500 0 1 0-5 0Z M33.500 25a2.500 2.500 0 1 0 5 0a2.500 2.500 0 1 0-5 0Z M13 16a2.500 2.500 0 1 0 5 0a2.500 2.500 0 1 0-5 0Z M30 16a2.500 2.500 0 1 0 5 0a2.500 2.500 0 1 0-5 0Z M21.500 12.500a2.500 2.500 0 1 0 5 0a2.500 2.500 0 1 0-5 0Z M19 37h10v8H19z" },
            { "audio", "S4.200:M5 21v6 M11.300 15v18 M17.600 8v32 M24 14v20 M30.400 5v38 M36.700 15v18 M43 21v6" },
            { "bass808", "F:M6 11h36a5 5 0 0 1 5 5v16a5 5 0 0 1-5 5H6a5 5 0 0 1-5-5V16a5 5 0 0 1 5-5Z|C2.400:M7.600 20a2.900 2.900 0 1 0 5.800 0a2.900 2.900 0 1 0-5.800 0Z M7.200 27.400a3.300 3.300 0 1 0 6.600 0a3.300 3.300 0 1 0-6.600 0Z M19.800 24c0-4.800 1.600-7 4.200-7s4.200 2.200 4.200 7-1.600 7-4.200 7-4.200-2.200-4.200-7Z M34.600 20a2.900 2.900 0 1 0 5.800 0a2.900 2.900 0 1 0-5.800 0Z M34.200 27.400a3.300 3.300 0 1 0 6.600 0a3.300 3.300 0 1 0-6.600 0Z" },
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
                t = AffineTransform::translation (-24.0f, -22.0f).scaled (0.86f).rotated (degreesToRadians (step.substring (1).getFloatValue())).translated (24.0f, 24.0f).followedBy (t);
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
