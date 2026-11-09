// Max Plugin Lab: a picture of a window on Windows (the plugin's own panel draws into child windows, often with the
// GPU, which a component snapshot cannot see). The window is kept on top while it is taken, so the screen pixels under
// it are its own; PrintWindow is the fallback when the screen copy comes out black.
#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <vector>
 #ifndef PW_RENDERFULLCONTENT
  #define PW_RENDERFULLCONTENT 0x00000002
 #endif

bool maxlabCaptureWindow (void* handle, int& w, int& h, std::vector<unsigned char>& bgra)
{
    auto wnd = (HWND) handle;
    RECT r {};
    if (wnd == nullptr || ! GetClientRect (wnd, &r)) return false;
    w = r.right - r.left; h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return false;
    POINT origin { 0, 0 };
    ClientToScreen (wnd, &origin);

    BITMAPINFO bi {};
    bi.bmiHeader.biSize = sizeof (BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;      // top-down
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;

    HDC screen = GetDC (nullptr);
    HDC mem = CreateCompatibleDC (screen);
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection (screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (bmp != nullptr && bits != nullptr)
    {
        auto old = SelectObject (mem, bmp);
        ok = BitBlt (mem, 0, 0, w, h, screen, origin.x, origin.y, SRCCOPY | CAPTUREBLT) != 0;
        GdiFlush();
        auto* px = (const unsigned char*) bits;
        bool allBlack = true;
        for (size_t i = 0; i < (size_t) w * (size_t) h * 4 && allBlack; i += 4 * 97)
            if (px[i] > 8 || px[i + 1] > 8 || px[i + 2] > 8) allBlack = false;
        if (! ok || allBlack)
        {
            ok = PrintWindow (wnd, mem, PW_CLIENTONLY | PW_RENDERFULLCONTENT) != 0;
            GdiFlush();
        }
        if (ok) bgra.assign (px, px + (size_t) w * (size_t) h * 4);
        SelectObject (mem, old);
        DeleteObject (bmp);
    }
    DeleteDC (mem);
    ReleaseDC (nullptr, screen);
    return ok;
}
#endif
