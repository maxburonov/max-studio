#pragma once
#include "Project.h"
#include "MacKeys.h"

//==============================================================================
// (2026-11-25, TODO 370) Glass pop-up windows: the window itself is see-through and blurs what is behind it (macOS);
// we paint only a tint, the controls and the text on top. Where glass is not possible (not a Mac, or switched off in
// Settings > Appearance) the same window is solid in the theme's colour.
// Not glass (decided): plug-in windows, the main working surfaces, the Settings window.
namespace Glass
{
    // enabled() / attachPane(): Common.h (the look and feel needs them too)

    inline Colour violet()  { return P().accent; }        // (2026-12-22: no violet any more; the old name stays)
    inline Colour ink()     { return Colour (0xffe6e6e6); }       // text on glass (the glass is always dark)
    inline Colour inkDim()  { return Colour (0xffa4a4a4); }

    // the tint over the blurred backdrop; solid theme colour when glass is off
    inline void paintBackdrop (Graphics& g, Rectangle<int> r, bool glass)
    {
        if (! glass) { g.fillAll (P().bg2); return; }
        g.setGradientFill (ColourGradient (Colour::fromFloatRGBA (0.30f, 0.30f, 0.30f, 0.44f), 0.0f, 0.0f,
                                           Colour::fromFloatRGBA (0.16f, 0.16f, 0.16f, 0.52f), 0.0f, (float) r.getHeight(), false));
        g.fillRect (r);
        g.setColour (Colours::white.withAlpha (0.10f));
        g.fillRect (r.getX(), r.getY(), r.getWidth(), 1);                 // the lit top edge
    }

    inline void closeLater (Component* w)
    {
        if (w == nullptr) return;
        MessageManager::callAsync ([sp = Component::SafePointer<Component> (w)] { delete sp.getComponent(); });
    }

    //==========================================================================
    // a small non-modal window with the system's own title bar and the three dots (close works; Esc closes)
    class Window : public DocumentWindow
    {
    public:
        Window (const String& title, Component* content, Component* parent)
            : DocumentWindow (title, enabled() ? Colours::transparentBlack : P().bg2, DocumentWindow::closeButton, true),
              glass (enabled())
        {
            setUsingNativeTitleBar (true);
            setContentOwned (content, true);
            setResizable (false, false);
            getProperties().set ("maxDialog", true);
            if (glass) getProperties().set ("maxGlass", true);
            if (parent != nullptr) centreAroundComponent (parent, getWidth(), getHeight());
            setVisible (true);
            if (glass) if (auto* peer = getPeer()) maxSetGlass (peer->getNativeHandle(), true);
            toFront (true);
        }

        void paint (Graphics& g) override { paintBackdrop (g, getLocalBounds(), glass); }
        void closeButtonPressed() override { closeLater (this); }
        bool keyPressed (const KeyPress& k) override
        {
            if (k == KeyPress::escapeKey) { closeLater (this); return true; }
            return DocumentWindow::keyPressed (k);
        }

    private:
        bool glass = false;
    };

    //==========================================================================
    // the glass version of a modal dialog (what showInWindow opens): a real DialogWindow (the content closes it with
    // exitModalState as before), the system's title bar and dots, glass instead of a solid colour. The content must paint its
    // background with Glass::fillBackground, not fillAll.
    class Dialog : public DialogWindow
    {
    public:
        Dialog (const String& title, Component* content, Component* parent, bool resizable)
            : DialogWindow (title, Colours::transparentBlack, true, true)
        {
            getProperties().set ("maxDialog", true);
            getProperties().set ("maxGlass", true);
            setUsingNativeTitleBar (true);
            setContentOwned (content, true);
            setResizable (resizable, false);
            if (parent != nullptr) centreAroundComponent (parent, getWidth(), getHeight());
            setVisible (true);
            if (auto* peer = getPeer()) maxSetGlass (peer->getNativeHandle(), true);
            enterModalState (true, nullptr, true);          // deleted when it is dismissed
        }
        void paint (Graphics& g) override { paintBackdrop (g, getLocalBounds(), true); }
        void closeButtonPressed() override { exitModalState (0); }
    };

    // opens a glass window around `content` (owned by it); the window closes itself, or with closeLater()
    inline Component* show (const String& title, Component* content, Component* parent)
    {
        return new Window (title, content, parent);
    }

    // the window a component sits in
    inline void closeWindowOf (Component& c)
    {
        if (auto* w = c.findParentComponentOfClass<Window>()) closeLater (w);
    }

    //==========================================================================
    // controls drawn by us (the system's would paint opaque plates)
    class Check : public Component
    {
    public:
        String text;
        Colour swatch = Colours::transparentBlack;
        bool on = false;
        std::function<void()> onChange;

        Check (const String& t, Colour sw = Colours::transparentBlack) : text (t), swatch (sw) { setMouseCursor (MouseCursor::PointingHandCursor); }

        void paint (Graphics& g) override
        {
            const float cy = (float) getHeight() * 0.5f;
            Rectangle<float> box (0.0f, cy - 9.0f, 18.0f, 18.0f);
            if (on)
            {
                g.setColour (violet()); g.fillRoundedRectangle (box, 4.0f);        // (2026-12-26, design-24: square, as every tick box)
                Path t; t.startNewSubPath (box.getX() + 5.0f, cy); t.lineTo (box.getX() + 8.0f, cy + 3.5f); t.lineTo (box.getX() + 13.5f, cy - 3.5f);
                g.setColour (Colours::white); g.strokePath (t, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
            }
            else
            {
                g.setColour (Colours::black.withAlpha (0.25f)); g.fillRoundedRectangle (box, 4.0f);
                g.setColour (Colours::white.withAlpha (0.35f)); g.drawRoundedRectangle (box.reduced (0.5f), 4.0f, 1.0f);
            }
            float x = 28.0f;
            if (swatch.getAlpha() > 0)
            {
                g.setColour (swatch); g.fillRoundedRectangle (x, cy - 4.5f, 9.0f, 9.0f, 2.0f);
                x += 19.0f;
            }
            g.setColour (isEnabled() ? ink() : inkDim());
            g.setFont (FontOptions (UI::fs (13.0f)));
            g.drawText (text, (int) x, 0, getWidth() - (int) x, getHeight(), Justification::centredLeft);
        }

        void mouseUp (const MouseEvent& e) override
        {
            if (! isEnabled() || ! getLocalBounds().contains (e.getPosition())) return;
            on = ! on; repaint();
            if (onChange) onChange();
        }
    };

    // a pill with a few choices, one selected
    class Seg : public Component
    {
    public:
        StringArray items;
        int selected = 0;
        std::function<void()> onChange;

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (Colours::white.withAlpha (0.14f)); g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
            g.setColour (Colours::white.withAlpha (0.18f)); g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);
            const int n = jmax (1, items.size());
            const float w = r.getWidth() / (float) n;
            for (int i = 0; i < items.size(); ++i)
            {
                Rectangle<float> cell (r.getX() + w * (float) i, r.getY(), w, r.getHeight());
                if (i == selected)
                {
                    g.setColour (P().neutralOn); g.fillRoundedRectangle (cell.reduced (2.0f), (r.getHeight() - 4.0f) * 0.5f);      // (design-16)
                }
                g.setColour (i == selected ? P().onNeutral() : ink().withAlpha (0.8f));
                g.setFont (FontOptions (UI::fs (13.0f), i == selected ? Font::bold : Font::plain));
                g.drawText (items[i], cell.toNearestInt(), Justification::centred);
            }
        }

        void mouseUp (const MouseEvent& e) override
        {
            if (items.isEmpty() || ! getLocalBounds().contains (e.getPosition())) return;
            const int i = jlimit (0, items.size() - 1, e.x * items.size() / jmax (1, getWidth()));
            if (i == selected) return;
            selected = i; repaint();
            if (onChange) onChange();
        }
    };

    // a capsule button; `main` = the default action (violet)
    class Capsule : public Component
    {
    public:
        String text;
        bool main = false;
        std::function<void()> onClick;

        Capsule (const String& t, bool isMain = false) : text (t), main (isMain) { setMouseCursor (MouseCursor::PointingHandCursor); }

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            const float a = ! isEnabled() ? 0.4f : 1.0f;
            const float lift = down ? -0.08f : over ? 0.06f : 0.0f;
            if (main)
            {
                g.setColour (violet().withMultipliedBrightness (1.0f + lift).withAlpha (a));
                g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
                g.setColour (Colours::white.withAlpha (0.32f * a)); g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);
            }
            else
            {
                g.setColour (Colours::white.withAlpha ((0.14f + lift) * a)); g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
                g.setColour (Colours::white.withAlpha (0.18f * a)); g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);
            }
            g.setColour ((main ? Colours::white : ink()).withAlpha (a));
            g.setFont (FontOptions (UI::fs (13.0f), main ? Font::bold : Font::plain));
            g.drawText (text, getLocalBounds(), Justification::centred);
        }
        void mouseEnter (const MouseEvent&) override { over = true; repaint(); }
        void mouseExit (const MouseEvent&) override { over = false; down = false; repaint(); }
        void mouseDown (const MouseEvent&) override { down = true; repaint(); }
        void mouseUp (const MouseEvent& e) override
        {
            down = false; repaint();
            if (isEnabled() && getLocalBounds().contains (e.getPosition()) && onClick) onClick();
        }

    private:
        bool over = false, down = false;
    };
}
