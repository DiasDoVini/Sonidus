#pragma once

#include "History.h"
#include "I18n.h"
#include "Session.h"
#include "StudioView.h"
#include "Widgets.h"

namespace sonidus
{

/** What an action runs on: the song open in the Studio and, when one is selected, a lane of it. */
struct ActionContext
{
    const HistoryEntry* song = nullptr;     // root entry (separation or import) open in the Studio
    const StudioView::Track* lane = nullptr; // selected lane, or nullptr
    int laneIndex = -1;

    /** Children of the song (e.g. its Bateria -> MIDI), newest first. */
    std::vector<const HistoryEntry*> derived;

    bool hasLane() const { return lane != nullptr; }
    bool laneIs (const juce::String& stemName) const { return lane != nullptr && lane->name.equalsIgnoreCase (stemName); }
    bool isAudioLane() const { return lane != nullptr && ! lane->isMidi; }
    /** The song's audio output called `name` ("Drums", "Bass", ...), if it exists on disk. */
    juce::File songOutput (const juce::String& name) const;
    /** True if the song already has MIDI for this stem ("Drums", "Bass", "Piano"), its own or from a derived job. */
    bool hasMidiFor (const juce::String& stem) const;
    /** True if a job of `type` derived from this song already exists (optionally with option instrument=...). */
    bool hasDerived (const juce::String& type, const juce::String& instrument = {}) const;
};

/** What the UI offers actions to do. Implemented by the editor. */
class ActionHost
{
public:
    virtual ~ActionHost() = default;

    /** Starts an engine job (type as in engine/sonidus_engine/tasks.py). Shows up in the queue. */
    virtual void submit (const juce::String& type, const juce::File& input, const juce::var& options) = 0;
    /** Shows an action's tool page, optionally with a file already chosen. */
    virtual void openPage (const juce::String& actionId, const juce::File& file = {}) = 0;
    /** Opens a library entry in the Studio. */
    virtual void openSong (const juce::String& entryId) = 0;
    /** Short message at the bottom of the window. */
    virtual void notify (const juce::String& message, bool isError = false) = 0;

    virtual juce::var& getSettings() = 0;  // remembered with the Live set
    virtual double getHostBpm() = 0;       // 0 when unknown
    virtual HistoryStore& getHistory() = 0;
    virtual Session& getSession() = 0;
    virtual StudioView& getStudio() = 0;
};

/** One thing Sonidus can do. The same entry can appear in several places:
      - as a tool page (Ferramentas grid, Ctrl+K) when `page` is set or it is `comingSoon`;
      - in the Studio's Actions panel / lane menu when `forLane` or `forSong` accepts the context;
      - as the "Próximo passo sugerido" card when `suggest` returns text. */
struct Action
{
    juce::String id;          // unique, e.g. "drums2midi"; a later add() with the same id replaces it
    juce::String label;       // "Bateria → MIDI"
    juce::String description; // one line for cards and tooltips
    juce::String icon;        // Icons name
    juce::Colour colour = Colours::accent;
    juce::String group;       // tool grid section: "Separar", "Transcrever", "Montar o VS", "Outros"
    int order = 100;          // within its group / list, ascending

    // Tool page.
    juce::Component* page = nullptr;                    // the form (owned by whoever registers it, or by the registry)
    int pageHeight = 0;                                 // > 0: page gets that height and the results list goes under it
    std::function<void (const juce::File&)> setPageFile; // preselects a file when the page is opened for a song/lane
    bool comingSoon = false;                            // listed, disabled, with an "Em breve" badge

    // In the Studio.
    std::function<bool (const ActionContext&)> forLane; // shown for the selected lane when this returns true
    std::function<bool (const ActionContext&)> forSong; // shown under "Song" when this returns true
    std::function<void (const ActionContext&)> run;     // what clicking it does there
    juce::String contextLabel;                          // label in the Studio lists, if different ("Convert to MIDI")
    juce::KeyPress key;                                 // shortcut in the Studio (when the action is available)

    /** Non-empty = this is a good next step for the song (the text says why). `run` is called with the same
        context when the user accepts, so it must work without a selected lane. */
    std::function<juce::String (const ActionContext&)> suggest;
    juce::String suggestLabel;                          // button text on the suggestion card (defaults to label)
};

/** Every action, in registration order. Message thread only. */
class ActionRegistry
{
public:
    /** Adds or replaces (same id). A comingSoon placeholder never replaces a real action. */
    void add (Action);
    /** Same, and the registry keeps the page component alive. */
    void add (Action, std::unique_ptr<juce::Component> ownedPage);

    const Action* find (const juce::String& id) const;
    const std::vector<Action>& all() const { return actions; }

    std::vector<const Action*> forLane (const ActionContext&) const;
    std::vector<const Action*> forSong (const ActionContext&) const;
    std::vector<const Action*> tools() const; // with a page or coming soon, by group then order

    struct Suggestion { const Action* action = nullptr; juce::String text; };
    /** The first suggestion (by order) whose id is not in `dismissed`. */
    Suggestion suggestionFor (const ActionContext&, const juce::StringArray& dismissed) const;

    static juce::StringArray groupOrder() { return { tr ("Separate"), tr ("Transcribe"), tr ("Build the VS"), tr ("Other") }; }

    //==========================================================================
    /** Feature code registers its actions from its own .cpp, without editing the editor:

            static sonidus::ActionRegistry::Registration reg ([] (sonidus::ActionRegistry& r, sonidus::ActionHost& host)
            {
                sonidus::Action a;
                a.id = "bpm_key"; ...
                r.add (std::move (a), std::make_unique<BpmPanel> (host.getSettings(), host.getHistory()));
            });

        Every registration runs once per editor, after the built-in actions. */
    using Factory = std::function<void (ActionRegistry&, ActionHost&)>;
    struct Registration
    {
        explicit Registration (Factory f) { factories().push_back (std::move (f)); }
    };
    static std::vector<Factory>& factories()
    {
        static std::vector<Factory> list;
        return list;
    }

private:
    std::vector<Action> actions;
    std::vector<std::unique_ptr<juce::Component>> ownedPages;
};

/** The actions that exist today (separate, drums/keys/bass -> MIDI, Live, folders, coming-soon placeholders).
    Pages are the editor's existing panels. */
struct BuiltInPages
{
    juce::Component* separate = nullptr;
    int separateHeight = 0;
    std::function<void (const juce::File&)> separateSetFile;
    juce::Component* drums = nullptr;
    int drumsHeight = 0;
    std::function<void (const juce::File&)> drumsSetFile;
    juce::Component* notes = nullptr;
    int notesHeight = 0;
    std::function<void (const juce::File&)> notesSetFile;
};
void registerBuiltInActions (ActionRegistry&, ActionHost&, const BuiltInPages&);

} // namespace sonidus
