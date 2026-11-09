// Max Plugin Lab - a separate program that measures effect plugins and collects everything Max Studio's models need
// into one folder (with the presets). The same program is its own helper: "--scan", "--info", "--measure".
#include "LabUI.h"

namespace lab
{
class MainWindow : public DocumentWindow
{
public:
    MainWindow() : DocumentWindow ("Max Plugin Lab", col::bg1, DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new MainComponent(), true);
        setResizable (true, true);
        setResizeLimits (1100, 640, 4000, 3000);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
};

class App : public JUCEApplication
{
public:
    const String getApplicationName() override { return "Max Plugin Lab"; }
    const String getApplicationVersion() override { return appVersion(); }
    bool moreThanOneInstanceAllowed() override { return true; }       // the helpers are instances too

    void initialise (const String& line) override
    {
        auto args = StringArray::fromTokens (line, true);
        for (auto& a : args) a = a.unquoted();
        const auto progress = args.indexOf ("--progress") >= 0 ? File (args[args.indexOf ("--progress") + 1]) : File();
        auto helper = [this] (std::function<int()> work)
        {
            // on the message thread (plugins expect to be opened there), then quit
            MessageManager::callAsync ([this, work]
            {
                exitCode = work();
                setApplicationReturnValue (exitCode);
                quit();
            });
        };
        if (args[0] == "--scan")    { helper ([=] { return scan (File (args[1]), File (args[2]), progress); }); return; }
        if (args[0] == "--info")    { helper ([=] { return info (File (args[1]), File (args[2])); }); return; }
        if (args[0] == "--measure") { helper ([=] { return measure (File (args[1])); }); return; }
        tooltips = std::make_unique<TooltipWindow>();
        window = std::make_unique<MainWindow>();
    }
    void shutdown() override { window.reset(); tooltips.reset(); }
    void systemRequestedQuit() override { quit(); }

private:
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<TooltipWindow> tooltips;
    int exitCode = 0;
};
}

START_JUCE_APPLICATION (lab::App)
