#include "DropZone.h"
#include "SonidusLookAndFeel.h"
#include "../Batch.h"

namespace sonidus
{

// Wildcards are for the file chooser; File::hasFileExtension wants plain extensions (it compares the path's
// ending literally, so "*.wav" would never match).
static const char* audioPatterns = "*.wav;*.mp3;*.flac;*.aif;*.aiff;*.ogg;*.m4a";
static const char* audioExtensions = ".wav;.mp3;.flac;.aif;.aiff;.ogg;.m4a";

DropZone::DropZone (juce::String h) : hint (std::move (h))
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

bool DropZone::isAudioFile (const juce::File& f)
{
    return f.existsAsFile() && f.hasFileExtension (audioExtensions);
}

void DropZone::setFileTypes (juce::String chooserPatterns, juce::String exts, juce::String chooserTitle)
{
    patterns = std::move (chooserPatterns);
    extensions = std::move (exts);
    title = std::move (chooserTitle);
}

bool DropZone::accepts (const juce::File& f) const
{
    return extensions.isEmpty() ? isAudioFile (f) : (f.existsAsFile() && f.hasFileExtension (extensions));
}

void DropZone::setFile (const juce::File& f)
{
    file = f;
    repaint();
}

void DropZone::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (dragOver ? Colours::accentDim.withAlpha (0.35f) : Colours::panel);
    g.fillRoundedRectangle (r, 10.0f);

    juce::Path border;
    border.addRoundedRectangle (r, 10.0f);
    const float dashes[] = { 6.0f, 5.0f };
    juce::Path dashed;
    juce::PathStrokeType (1.4f).createDashedStroke (dashed, border, dashes, 2);
    g.setColour (dragOver ? Colours::accent : Colours::outline.brighter (0.15f));
    g.fillPath (dashed);

    auto content = getLocalBounds().reduced (16, 10);
    if (file == juce::File())
    {
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (15.0f));
        g.drawFittedText (hint, content, juce::Justification::centred, 2);
        return;
    }

    auto top = content.removeFromTop (content.getHeight() / 2);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (16.0f).withStyle ("Bold"));
    g.drawFittedText (file.getFileName(), top, juce::Justification::centredBottom, 1);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (12.5f));
    g.drawFittedText (file.getParentDirectory().getFullPathName() + "   ·   clique para trocar"_u,
                      content.withTrimmedTop (4), juce::Justification::centredTop, 1);
}

void DropZone::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mouseWasClicked())
        return;
    chooser = std::make_unique<juce::FileChooser> (title.isNotEmpty() ? title : "Escolha um arquivo de áudio"_u,
                                                   file.existsAsFile() ? file.getParentDirectory() : juce::File(),
                                                   patterns.isNotEmpty() ? patterns : juce::String (audioPatterns));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (accepts (f))
                              {
                                  setFile (f);
                                  if (onFileChosen)
                                      onFileChosen (f);
                              }
                          });
}

bool DropZone::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (accepts (juce::File (f)) || (onMultipleFiles && juce::File (f).isDirectory()))
            return true;
    return false;
}

void DropZone::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    if (onMultipleFiles)
    {
        if (auto all = collectAudioFiles (files); all.size() > 1)
        {
            repaint();
            onMultipleFiles (all);
            return;
        }
    }
    for (auto& path : files)
    {
        juce::File f (path);
        if (accepts (f))
        {
            setFile (f);
            if (onFileChosen)
                onFileChosen (f);
            break;
        }
    }
    repaint();
}

} // namespace sonidus
