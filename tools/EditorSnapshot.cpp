// Outil de developpement : rend l'editeur dans un PNG, sans ecran.
//   EditorSnapshot sortie.png [open]
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    PlexisOdsProcessor proc;
    auto set = [&] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
    set ("od_on", 1); set ("volume", 6.5f); set ("treble", 6); set ("middle", 4); set ("bass", 5.5f);
    set ("od_level", 7.5f); set ("od_ratio", 4); set ("master", 8); set ("presence", 3); set ("rock_jazz", 1); set ("power_50w", 0);

    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    if (argc > 2 && juce::String (argv[2]) == "open")
        if (auto* e = dynamic_cast<PlexisOdsEditor*> (ed.get())) e->setInternalsOpen (true);

    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    juce::File out (argc > 1 ? argv[1] : "snapshot.png");
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat().writeImageToStream (img, os);
    return 0;
}
