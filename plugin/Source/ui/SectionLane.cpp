#include "SectionLane.h"
#include "I18n.h"

namespace sonidus
{

//==============================================================================
static std::vector<double> toDoubles (const juce::var& v)
{
    std::vector<double> out;
    if (auto* a = v.getArray())
        for (auto& x : *a)
            out.push_back ((double) x);
    return out;
}

bool GuideGrid::load (const juce::File& f)
{
    auto parsed = juce::JSON::parse (f);
    if (! parsed.isObject())
        return false;
    file = f;
    json = parsed;
    beats = toDoubles (json.getProperty ("beats", {}));
    downbeats = toDoubles (json.getProperty ("downbeats", {}));
    timeSignature = juce::jmax (1, (int) json.getProperty ("time_signature", 4));
    bpm = (double) json.getProperty ("bpm", 0.0);
    sections.clear();
    if (auto* a = json.getProperty ("sections", {}).getArray())
        for (auto& s : *a)
            sections.push_back ({ (double) s.getProperty ("time", 0.0), s.getProperty ("label", "").toString() });
    std::sort (sections.begin(), sections.end(), [] (auto& a, auto& b) { return a.time < b.time; });
    dirty = (bool) json.getProperty ("edited", false);
    return true;
}

bool GuideGrid::save()
{
    auto* o = json.getDynamicObject();
    if (o == nullptr)
        return false;
    std::sort (sections.begin(), sections.end(), [] (auto& a, auto& b) { return a.time < b.time; });
    juce::Array<juce::var> secs, dbs;
    for (auto& s : sections)
    {
        auto* so = new juce::DynamicObject();
        so->setProperty ("time", std::round (s.time * 10000.0) / 10000.0);
        so->setProperty ("label", s.label);
        secs.add (juce::var (so));
    }
    for (auto d : downbeats)
        dbs.add (std::round (d * 10000.0) / 10000.0);
    o->setProperty ("sections", secs);
    o->setProperty ("downbeats", dbs);
    // Remembered across sessions: the Studio still offers to re-render after reopening.
    o->setProperty ("edited", dirty);
    auto tmp = file.getSiblingFile (file.getFileName() + ".tmp");
    if (! tmp.replaceWithText (juce::JSON::toString (json), false, false, "\n"))
        return false;
    return tmp.moveFileTo (file);
}

double GuideGrid::snapToBar (double t) const
{
    if (downbeats.empty())
        return t;
    auto it = std::min_element (downbeats.begin(), downbeats.end(),
                                [t] (double a, double b) { return std::abs (a - t) < std::abs (b - t); });
    return *it;
}

void GuideGrid::setDownbeat (double t)
{
    if (beats.empty())
        return;
    auto it = std::min_element (beats.begin(), beats.end(),
                                [t] (double a, double b) { return std::abs (a - t) < std::abs (b - t); });
    auto anchor = (int) std::distance (beats.begin(), it);
    downbeats.clear();
    for (int i = 0; i < (int) beats.size(); ++i)
        if (((i - anchor) % timeSignature + timeSignature) % timeSignature == 0)
            downbeats.push_back (beats[(size_t) i]);
    // Sections move with their bar: to the new "1" nearest to where they were.
    for (auto& s : sections)
        s.time = snapToBar (s.time);
}

juce::StringArray GuideGrid::standardLabels()
{
    return { "Intro", tr ("Verse"), tr ("Pre-chorus"), tr ("Chorus"), tr ("Bridge"), "Solo", tr ("Interlude"), tr ("Outro") };
}

//==============================================================================
namespace
{
    juce::Colour colourFor (const juce::String& label)
    {
        auto l = label.toLowerCase();
        if (l.startsWith ("intro"))        return juce::Colour (0xff5b6b82);
        if (l.startsWith ("pré"_u) || l.startsWith ("pre")) return juce::Colour (0xffb08a2e);
        if (l.startsWith ("refr") || l.startsWith ("chorus"))         return juce::Colour (0xffc2416b);
        if (l.startsWith ("verso") || l.startsWith ("verse"))        return juce::Colour (0xff3d7fb8);
        if (l.startsWith ("ponte") || l.startsWith ("bridge"))        return juce::Colour (0xff7a54c7);
        if (l.startsWith ("solo") || l.startsWith ("interl")) return juce::Colour (0xff2f9e7a);
        if (l.startsWith ("final") || l.startsWith ("outro"))        return juce::Colour (0xff6b5b82);
        return juce::Colour (0xff59657a);
    }
}

SectionLane::SectionLane (Mapping m, int header) : map (std::move (m)), headerWidth (header)
{
    renderButton.setColour (juce::TextButton::buttonColourId, Colours::accent);
    renderButton.setTooltip (tr ("Generates the Click and the Guide again with the sections as they are here"));
    renderButton.onClick = [this] { if (onRender) onRender(); };
    addAndMakeVisible (renderButton);
    setRepaintsOnMouseActivity (false);
}

void SectionLane::setGrid (GuideGrid* g)
{
    grid = g;
    dragging = selected = -1;
    refreshState();
}

void SectionLane::refreshState()
{
    renderButton.setEnabled (grid != nullptr && grid->dirty);
    renderButton.setButtonText (grid != nullptr && grid->dirty ? tr ("Render guides") : tr ("Guides up to date"));
    repaint();
}

void SectionLane::resized()
{
    renderButton.setBounds (juce::Rectangle<int> (0, 0, headerWidth, getHeight()).reduced (8, 5).removeFromRight (128));
}

void SectionLane::paint (juce::Graphics& g)
{
    auto header = getLocalBounds().removeFromLeft (headerWidth);
    g.setColour (Colours::sidebar);
    g.fillRect (header);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (11.5f).withStyle ("Bold"));
    g.drawText (grid != nullptr ? tr ("SECTIONS  ·  ") + juce::String (juce::roundToInt (grid->bpm)) + " BPM" : juce::String (tr ("SECTIONS")),
                header.withTrimmedLeft (10).withTrimmedRight (140), juce::Justification::centredLeft, true);

    auto lane = getLocalBounds().withTrimmedLeft (headerWidth);
    g.setColour (Colours::background.brighter (0.035f));
    g.fillRect (lane);
    g.setColour (Colours::outline);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);
    g.fillRect (headerWidth - 1, 0, 1, getHeight());
    if (grid == nullptr)
        return;

    g.saveState();
    g.reduceClipRegion (lane);
    auto x0 = (float) headerWidth;
    // Bar lines, when they are far enough apart to read.
    if (grid->downbeats.size() > 1)
    {
        auto barPx = map.timeToX (grid->downbeats[1]) - map.timeToX (grid->downbeats[0]);
        if (barPx > 6.0)
        {
            g.setColour (Colours::outline.withAlpha (0.6f));
            for (auto d : grid->downbeats)
            {
                auto x = x0 + (float) map.timeToX (d);
                if (x >= x0 && x <= (float) getWidth())
                    g.drawVerticalLine ((int) x, (float) getHeight() - 7.0f, (float) getHeight() - 1.0f);
            }
        }
    }

    auto& secs = grid->sections;
    for (size_t i = 0; i < secs.size(); ++i)
    {
        auto xs = x0 + (float) map.timeToX (secs[i].time);
        auto xe = i + 1 < secs.size() ? x0 + (float) map.timeToX (secs[i + 1].time) : (float) getWidth() + 10.0f;
        if (xe < x0 || xs > (float) getWidth())
            continue;
        auto block = juce::Rectangle<float> (xs, 4.0f, xe - xs - 1.0f, (float) getHeight() - 10.0f);
        auto c = colourFor (secs[i].label);
        g.setColour (c.withAlpha ((int) i == selected ? 0.75f : 0.45f));
        g.fillRoundedRectangle (block, 4.0f);
        g.setColour (c.brighter (0.4f));
        g.fillRect (xs, 2.0f, 2.0f, (float) getHeight() - 6.0f);
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (12.5f).withStyle ("Bold"));
        auto textArea = block.withTrimmedLeft (7.0f).withLeft (juce::jmax (block.getX() + 7.0f, x0 + 4.0f));
        g.drawText (secs[i].label, textArea.toNearestInt(), juce::Justification::centredLeft, true);
    }
    g.restoreState();
}

int SectionLane::sectionAt (float x) const
{
    if (grid == nullptr || x < (float) headerWidth)
        return -1;
    // A marker (the block's left edge) wins within a few pixels; otherwise the block under the mouse.
    int best = -1;
    for (int i = 0; i < (int) grid->sections.size(); ++i)
    {
        auto xs = (float) headerWidth + (float) map.timeToX (grid->sections[(size_t) i].time);
        if (std::abs (x - xs) <= 5.0f)
            return i;
        if (x >= xs)
            best = i;
    }
    return best;
}

void SectionLane::mouseMove (const juce::MouseEvent& e)
{
    auto i = sectionAt (e.position.x);
    bool onEdge = i >= 0 && std::abs (e.position.x - (float) headerWidth
                                      - (float) map.timeToX (grid->sections[(size_t) i].time)) <= 5.0f;
    setMouseCursor (onEdge ? juce::MouseCursor::LeftRightResizeCursor
                           : e.position.x > (float) headerWidth ? juce::MouseCursor::PointingHandCursor
                                                                : juce::MouseCursor::NormalCursor);
}

void SectionLane::mouseDown (const juce::MouseEvent& e)
{
    if (grid == nullptr || e.position.x < (float) headerWidth)
        return;
    auto t = map.xToTime (e.position.x - (float) headerWidth);
    auto i = sectionAt (e.position.x);
    selected = i;
    repaint();
    if (e.mods.isPopupMenu())
    {
        showMenu (i, t);
        return;
    }
    dragging = i;
    dragOrigin = i >= 0 ? grid->sections[(size_t) i].time : 0.0;
    moved = false;
}

void SectionLane::mouseDrag (const juce::MouseEvent& e)
{
    if (grid == nullptr || dragging < 0 || e.getDistanceFromDragStart() < 4)
        return;
    auto t = grid->snapToBar (map.xToTime (e.position.x - (float) headerWidth));
    auto& s = grid->sections[(size_t) dragging];
    if (std::abs (t - s.time) > 1e-6)
    {
        s.time = t;
        moved = true;
        repaint();
    }
}

void SectionLane::mouseUp (const juce::MouseEvent& e)
{
    if (grid == nullptr)
        return;
    if (dragging >= 0 && moved)
    {
        auto label = grid->sections[(size_t) dragging].label;
        auto t = grid->sections[(size_t) dragging].time;
        // Dropped on another section's bar: the moved one replaces it.
        for (size_t k = 0; k < grid->sections.size(); ++k)
            if ((int) k != dragging && std::abs (grid->sections[k].time - t) < 1e-3)
            {
                grid->sections.erase (grid->sections.begin() + (long) k);
                break;
            }
        changed ("\"" + label + tr ("\" moved"));
    }
    else if (dragging >= 0 && ! e.mods.isPopupMenu() && e.getNumberOfClicks() == 1 && ! moved)
    {
        // A plain click on a section: play from there.
        if (map.seek)
            map.seek (grid->sections[(size_t) dragging].time);
    }
    dragging = -1;
}

void SectionLane::mouseDoubleClick (const juce::MouseEvent& e)
{
    auto i = sectionAt (e.position.x);
    if (i >= 0)
        showMenu (i, grid->sections[(size_t) i].time);
}

void SectionLane::showMenu (int index, double time)
{
    if (grid == nullptr)
        return;
    juce::PopupMenu m;
    auto labels = GuideGrid::standardLabels();
    auto bar = grid->snapToBar (time);

    juce::PopupMenu renameMenu, addMenu;
    for (int k = 0; k < labels.size(); ++k)
    {
        renameMenu.addItem (100 + k, labels[k], true, index >= 0 && grid->sections[(size_t) index].label == labels[k]);
        addMenu.addItem (200 + k, labels[k]);
    }
    renameMenu.addSeparator();
    renameMenu.addItem (99, tr ("Other name…"));
    addMenu.addSeparator();
    addMenu.addItem (199, tr ("Other name…"));

    if (index >= 0)
    {
        m.addSectionHeader (grid->sections[(size_t) index].label);
        m.addSubMenu (tr ("Rename"), renameMenu);
        m.addItem (3, tr ("Delete this section"), grid->sections.size() > 1);
        m.addSeparator();
    }
    m.addSubMenu (tr ("New section at this bar"), addMenu);
    m.addItem (4, tr ("This beat is the 1 of the bar"));

    juce::Component::SafePointer<SectionLane> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                     [safe, index, time, bar, labels] (int r)
    {
        if (safe == nullptr || safe->grid == nullptr || r == 0)
            return;
        auto* g = safe->grid;
        if (r >= 100 && r < 100 + labels.size() && index >= 0)
        {
            g->sections[(size_t) index].label = labels[r - 100];
            safe->changed (tr ("Section renamed to \"") + labels[r - 100] + "\"");
        }
        else if (r == 99 && index >= 0)
        {
            safe->rename (index);
        }
        else if (r == 3 && index >= 0)
        {
            auto label = g->sections[(size_t) index].label;
            g->sections.erase (g->sections.begin() + index);
            safe->selected = -1;
            safe->changed ("\"" + label + tr ("\" deleted"));
        }
        else if (r >= 200 || r == 199)
        {
            // One section per bar: adding on an existing one renames it.
            int existing = -1;
            for (int k = 0; k < (int) g->sections.size(); ++k)
                if (std::abs (g->sections[(size_t) k].time - bar) < 1e-3)
                    existing = k;
            if (existing < 0)
            {
                g->sections.push_back ({ bar, labels[0] });
                std::sort (g->sections.begin(), g->sections.end(), [] (auto& a, auto& b) { return a.time < b.time; });
                for (int k = 0; k < (int) g->sections.size(); ++k)
                    if (std::abs (g->sections[(size_t) k].time - bar) < 1e-3)
                        existing = k;
            }
            safe->selected = existing;
            if (r == 199)
                safe->rename (existing);
            else
            {
                g->sections[(size_t) existing].label = labels[r - 200];
                safe->changed (tr ("New section: ") + labels[r - 200]);
            }
        }
        else if (r == 4)
        {
            g->setDownbeat (time);
            safe->changed (tr ("Bars recounted from this beat"));
        }
    });
}

void SectionLane::rename (int index)
{
    if (grid == nullptr || ! juce::isPositiveAndBelow (index, (int) grid->sections.size()))
        return;
    auto* w = new juce::AlertWindow (tr ("Section name"), tr ("What should the guide call this part?"), juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", grid->sections[(size_t) index].label);
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (tr ("Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<SectionLane> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, index] (int r)
    {
        auto name = w->getTextEditorContents ("name").trim();
        if (safe == nullptr || safe->grid == nullptr || r != 1 || name.isEmpty()
            || ! juce::isPositiveAndBelow (index, (int) safe->grid->sections.size()))
            return;
        safe->grid->sections[(size_t) index].label = name.substring (0, 40);
        safe->changed (tr ("Section renamed to \"") + name + "\"");
    }), true);
}

void SectionLane::changed (const juce::String& message)
{
    if (grid == nullptr)
        return;
    grid->dirty = true;
    const bool ok = grid->save();
    refreshState();
    if (onMessage)
        onMessage (ok ? message + tr (" — click Render guides to hear it")
                      : tr ("Could not save the sections in ") + grid->file.getFileName(), ! ok);
}

} // namespace sonidus
