#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace sonidus
{

/** Accepts an audio file dragged from Explorer or Live's browser, or picked with a file chooser. */
class DropZone : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    explicit DropZone (juce::String hint);

    std::function<void (const juce::File&)> onFileChosen;
    /** Optional: several songs or a folder were dropped (the processing queue takes them). */
    std::function<void (const juce::Array<juce::File>&)> onMultipleFiles;

    void setFile (const juce::File& f);
    juce::File getFile() const { return file; }

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override;

    static bool isAudioFile (const juce::File& f);

private:
    juce::String hint;
    juce::File file;
    bool dragOver = false;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace sonidus
