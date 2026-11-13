/*
    ,--.                     ,--.     ,--.  ,--.
  ,-'  '-.,--.--.,--,--.,---.|  |,-.,-'  '-.`--' ,---. ,--,--,      Copyright 2024
  '-.  .-'|  .--' ,-.  | .--'|     /'-.  .-',--.| .-. ||      \   Tracktion Software
    |  |  |  |  \ '-'  \ `--.|  \  \  |  |  |  |' '-' '|  ||  |       Corporation
    `---' `--'   `--`--'`---'`--'`--' `---' `--' `---' `--''--'    www.tracktion.com

    Tracktion Engine uses a GPL/commercial licence - see LICENCE.md for details.
*/

#ifndef T_ARA_DBG
 // [Max Studio] (user 2026-11-13: a Melodyne chorus went back to its original some time after a copy) the ARA
 // copy / paste / restore steps are written to Logs/ara.log on the Max Studio drive (else the app-data folder),
 // message thread only, so the next time it happens the order of events can be read
 namespace tracktion::inline engine
 {
     inline void araLogLine (const juce::String& s)
     {
         if (! juce::MessageManager::existsAndIsCurrentThread()) return;
         static int lines = 0;
         if (++lines > 20000) return;
         juce::File drive ("/Volumes/T9/Max Studio/Logs");
         auto f = drive.isDirectory() ? drive.getChildFile ("ara.log")
                                      : juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Max Studio").getChildFile ("ara.log");
         if (lines == 1) f.appendText ("---- " + juce::Time::getCurrentTime().toString (true, true) + "\n");
         f.appendText (juce::Time::getCurrentTime().toString (false, true, true, true) + "  " + s + "\n");
     }
 }
 #define T_ARA_DBG(x) do { juce::String araDbgLine_; araDbgLine_ << x; tracktion::engine::araLogLine (araDbgLine_); } while (false)
#endif

namespace tracktion::inline engine {

struct ARAClipPlayer;

//==============================================================================
/**
    Manages an ARA plugin instance for an audio clip.

    This class handles the ARA (Audio Random Access) integration, allowing
    plugins like Melodyne to provide advanced audio analysis and manipulation.
*/
/** Max Studio: the last analysis progress any ARA plugin reported (Melodyne's note detection etc).
    state: 0 started, 1 updating, 2 finished; progress 0..1; stamp = ms counter of the last report. */
struct ARAAnalysisStatus
{
    static inline std::atomic<int> state { 2 };
    static inline std::atomic<float> progress { 1.0f };
    static inline std::atomic<juce::uint32> stamp { 0 };
};

class ARAFileReader   : public juce::ReferenceCountedObject,
                        public juce::ChangeBroadcaster
{
public:
    ARAFileReader (Edit&, AudioClipBase&);
    ARAFileReader (Edit&, AudioClipBase&, ARAFileReader& oneToClone);
    ~ARAFileReader();

    using Ptr = juce::ReferenceCountedObjectPtr<ARAFileReader>;

    static void cleanUpOnShutdown();

    //==============================================================================
    /** Parsed info from an ARA audio file chunk embedded in iXML. */
    struct ARAChunkInfo
    {
        juce::String documentArchiveID;
        bool openAutomatically = false;
        juce::String persistentID;
        juce::MemoryBlock archiveData;
        juce::String suggestedPlugInName;
        juce::String manufacturerName;
    };

    /** Reads the raw iXML chunk from a WAV or AIFF file. */
    static juce::String readRawIXMLFromSourceFile (const juce::File&);

    /** Parses ARA audio file chunks from a raw iXML string. */
    static juce::Array<ARAChunkInfo> parseARAAudioFileChunksFromIXML (const juce::String& ixmlString);

    /** Finds an installed ARA plugin whose factory matches the given archive ID.
        If suggestedPlugInName is given (e.g. from an ARA audio file chunk), only
        plugins with that name are considered - this avoids loading the module of
        every installed ARA plugin just to compare archive IDs. */
    static juce::PluginDescription findPluginForARAArchiveID (Engine&, const juce::String& archiveID,
                                                              const juce::String& suggestedPlugInName = {});

    //==============================================================================
    bool isValid() const noexcept                       { return player != nullptr; }

    ExternalPlugin* getPlugin();
    void showPluginWindow();
    void hidePluginWindow();

    /** Sends the clip's playback regions and region sequence as the current view
        selection to every instance bound to the same document whose plugin UI is
        currently showing (other clips' instances and e.g. the browser panel
        instance). Call when the arrangement selection changes so open plugin UIs
        can follow it. */
    void notifyViewSelection();

    /** Returns the number of ARA playback regions currently created for the clip
        (one per loop repeat for looping clips). */
    int getNumPlaybackRegions() const;

    bool isAnalysingContent();
    juce::MidiMessageSequence getAnalysedMIDISequence();

    void sourceClipChanged();

    /** Notifies that the ARA content has changed (e.g. notes edited in Melodyne).
        This re-reads the content and broadcasts a change message. */
    void contentHasChanged();

    /** Store a partial ARA archive of this clip's plugin edits for copy/paste.
        Returns an empty MemoryBlock if ARA is not active. */
    juce::MemoryBlock storeARAArchiveForCopy();

    /** Restore a partial ARA archive into this clip after paste.
        @param data            The archive data (from storeARAArchiveForCopy)
        @param archivedSourceID  The audio source persistent ID from when the archive was created
        @param archivedModID     The audio modification persistent ID from when the archive was created
    */
    void restoreARAArchiveForPaste (const juce::MemoryBlock& data,
                                    const juce::String& archivedSourceID,
                                    const juce::String& archivedModID,
                                    const juce::String& documentArchiveID = {});

    /** Returns the persistent ID of the current audio source, or empty if ARA is not active. */
    juce::String getAudioSourcePersistentID() const;

    /** Returns the persistent ID of the current audio modification, or empty if ARA is not active. */
    juce::String getAudioModificationPersistentID() const;

    /** Returns the document archive ID from the ARA factory, or empty if ARA is not active. */
    juce::String getDocumentArchiveID() const;

    /** Returns extra time before the playback region start reported by the ARA plugin. */
    TimeDuration getHead() const;

    /** Returns extra time after the playback region end reported by the ARA plugin. */
    TimeDuration getTail() const;

    /** Serialises audio-thread rendering of the plugin against message-thread renderer
        deactivation (ARA playback-region changes require the plugin to not be in
        render-state). The audio thread try-locks this and outputs silence if held. */
    juce::CriticalSection& getProcessLock() noexcept    { return processLock; }

private:
    std::unique_ptr<ARAClipPlayer> player;
    juce::MidiBuffer midiBuffer;
    juce::CriticalSection processLock;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ARAFileReader)
};

/** @deprecated Use ARAFileReader instead */
using MelodyneFileReader = ARAFileReader;

//==============================================================================
/** Result of detecting ARA iXML chunks in an audio file. */
struct ARAIXMLResult
{
    juce::PluginDescription pluginDescription;
    juce::MemoryBlock archiveData;
    juce::String persistentID;
    juce::String documentArchiveID;
    bool isValid() const { return pluginDescription.name.isNotEmpty(); }
};

/** Scans a source audio file for ARA iXML chunks and returns the first
    matching installed plugin description along with archive data. */
ARAIXMLResult detectARAFromIXMLChunks (Engine&, const juce::File& sourceFile);


//==============================================================================
/** RAII wrapper for an ARA document-controller binding created by
    ARADocumentHolder::bindPluginToDocument, owned by the bound ExternalPlugin
    (see ExternalPlugin::setARADocumentBinding). It's destroyed - unregistering
    from the ARA document - just before the plugin's instance is deleted, which
    is when the bind itself actually ends. */
class ARAPluginBinding
{
public:
    ~ARAPluginBinding();

private:
    friend struct ARADocumentHolder;
    struct Impl;
    explicit ARAPluginBinding (std::unique_ptr<Impl>);

    std::unique_ptr<Impl> impl;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ARAPluginBinding)
};

//==============================================================================
struct ARADocumentHolder
{
    ARADocumentHolder (Edit&, const juce::ValueTree&);
    ~ARADocumentHolder();

    void flushStateToValueTree();

    /** Binds an already-loaded, ARA-capable ExternalPlugin to this Edit's ARA document
        controller for the given description (lazily creating the document), putting the
        plugin into ARA mode. No audio source, playback region or musical context is created.

        The plugin takes ownership of the binding (ExternalPlugin::setARADocumentBinding),
        which lasts for the lifetime of its loaded instance - if the plugin is already
        bound (e.g. it came back from the PluginCache), the existing binding is kept.

        Returns false if the plugin isn't ARA-capable, its instance isn't loaded yet, or
        the binding fails. */
    bool bindPluginToDocument (ExternalPlugin&, const juce::PluginDescription&);

    /** Notifies every existing ARA document that the edit's tempo/key/chord content
        has changed so the plugins re-read their musical contexts. Called from
        Edit::sendTempoOrPitchSequenceChangedUpdates so it also covers documents with
        no clips (e.g. a browser/panel-only instance - QA 16550). Doesn't trigger
        document creation. */
    void musicalContextContentChanged();

    struct Pimpl;
    Pimpl* getPimpl();

private:
    Edit& edit;
    juce::ValueTree lastState;
    std::unique_ptr<Pimpl> pimpl;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ARADocumentHolder)
};

} // namespace tracktion::inline engine
