#pragma once
// (2026-11-17, design/quickfx_layout.png) Quick FX shows each plug-in by a small picture of its own window. The picture is
// taken here, on the user's machine, the first time the plug-in's window is open (and again when asked: "Retake the
// picture"); until then the tile shows the plug-in's first letter. Pictures live in the app-data folder, PluginThumbs/,
// 360 px wide PNGs, named by a hash of the plug-in's identifier.
#include "Common.h"
#include "MacKeys.h"
#include <map>

namespace PluginThumbs
{
    inline File dir() { return Settings::appDataDir().getChildFile ("PluginThumbs"); }
    inline File fileFor (const String& id) { return dir().getChildFile (String::toHexString (id.hashCode64()) + ".png"); }
    inline std::map<String, Image>& cache() { static std::map<String, Image> c; return c; }
    // the picture (cached; an invalid Image when there is none yet)
    inline Image get (const String& id)
    {
        auto& c = cache();
        if (auto it = c.find (id); it != c.end()) return it->second;
        Image im; const auto f = fileFor (id);
        if (f.existsAsFile()) im = ImageFileFormat::loadFrom (f);
        c[id] = im;
        return im;
    }
    inline bool has (const String& id) { return fileFor (id).existsAsFile(); }
    inline void forget (const String& id) { fileFor (id).deleteFile(); cache().erase (id); }
    inline void store (const String& id, const Image& full)
    {
        if (! full.isValid() || full.getWidth() < 8 || full.getHeight() < 8) return;
        const int w = jmin (360, full.getWidth()), h = jmax (1, roundToInt (full.getHeight() * (double) w / full.getWidth()));
        const auto small = full.rescaled (w, h, Graphics::highResamplingQuality);
        // nearly one colour all over (a view that had not drawn yet): not kept
        const auto c0 = small.getPixelAt (w / 2, h / 2); int same = 0, n = 0;
        for (int y = 2; y < h; y += jmax (1, h / 12)) for (int x = 2; x < w; x += jmax (1, w / 12)) { ++n; if (small.getPixelAt (x, y) == c0) ++same; }
        if (n > 0 && same > n * 9 / 10) return;
        dir().createDirectory();
        const auto f = fileFor (id);
        f.deleteFile();
        FileOutputStream out (f);
        if (out.openedOk() && PNGImageFormat().writeImageToStream (small, out)) { out.flush(); cache()[id] = small; }
    }
    // the picture of a plug-in's editor: from the window server (Mac: plug-in views drawn with Metal / OpenGL too),
    // else the component drawing itself (our own plug-ins)
    inline void capture (Component& editor, const String& id)
    {
        if (! editor.isShowing() || editor.getWidth() < 20 || editor.getHeight() < 20) return;
        Image full;
       #if JUCE_MAC
        if (auto* peer = editor.getPeer())
        {
            const auto r = editor.getScreenBounds();
            const auto tmp = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxthumb.png");
            if (maxSnapshotWindowRect (peer->getNativeHandle(), r.getX(), r.getY(), r.getWidth(), r.getHeight(), tmp.getFullPathName().toRawUTF8()))
                full = ImageFileFormat::loadFrom (tmp);
            tmp.deleteFile();
        }
       #endif
        if (! full.isValid()) full = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
        store (id, full);
    }
}
