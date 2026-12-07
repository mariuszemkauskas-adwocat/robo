// Offline render tool: hosts a built VST3, feeds it a WAV file (as main input
// or sidechain) plus optional MIDI notes, and writes the result to a WAV.
//
//   RenderTest <plugin.vst3> <in.wav> <out.wav> [--sidechain] [--program N]
//              [--note pitch,startSec,endSec]... [param=value]...
//
// Parameter values are given as text (e.g. pitchMode=Auto-Tune, transpose=7).

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 4)
    {
        std::cerr << "usage: RenderTest plugin.vst3 in.wav out.wav [options]\n";
        return 1;
    }

    const juce::File pluginFile (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    const juce::File inFile (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));
    const juce::File outFile (juce::File::getCurrentWorkingDirectory().getChildFile (argv[3]));

    bool toSidechain = false, varBlocks = false, stateRoundTrip = false;
    int program = -1;
    struct Note { int pitch; double start, end; };
    std::vector<Note> notes;
    juce::StringPairArray params;
    juce::String snapshotPath;

    for (int i = 4; i < argc; ++i)
    {
        juce::String a (argv[i]);
        if (a == "--sidechain") toSidechain = true;
        else if (a == "--snapshot" && i + 1 < argc) snapshotPath = argv[++i]; // PNG of the editor
        else if (a == "--varblocks") varBlocks = true;          // random block sizes 1..1024
        else if (a == "--state-roundtrip") stateRoundTrip = true; // save + restore state before rendering
        else if (a == "--program" && i + 1 < argc) program = juce::String (argv[++i]).getIntValue();
        else if (a == "--note" && i + 1 < argc)
        {
            auto t = juce::StringArray::fromTokens (argv[++i], ",", "");
            notes.push_back ({ t[0].getIntValue(), t[1].getDoubleValue(), t[2].getDoubleValue() });
        }
        else if (a.contains ("="))
            params.set (a.upToFirstOccurrenceOf ("=", false, false), a.fromFirstOccurrenceOf ("=", false, false));
    }

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (inFile));
    if (reader == nullptr) { std::cerr << "cannot read input\n"; return 1; }
    const double sr = reader->sampleRate;
    const int len = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> input (1, len);
    reader->read (&input, 0, len, 0, true, false);

    juce::AudioPluginFormatManager pfm;
    pfm.addFormat (new juce::VST3PluginFormat());
    juce::OwnedArray<juce::PluginDescription> descs;
    juce::VST3PluginFormat vst3;
    vst3.findAllTypesForFile (descs, pluginFile.getFullPathName());
    if (descs.isEmpty()) { std::cerr << "no plugin found\n"; return 1; }

    juce::String err;
    const int block = 512;
    auto plugin = pfm.createPluginInstance (*descs[0], sr, block, err);
    if (plugin == nullptr) { std::cerr << "load failed: " << err << "\n"; return 1; }

    plugin->enableAllBuses();
    plugin->setRateAndBufferSizeDetails (sr, block);

    if (program >= 0) plugin->setCurrentProgram (program);

    for (auto* p : plugin->getParameters())
    {
        auto* hp = dynamic_cast<juce::HostedAudioProcessorParameter*> (p);
        if (hp == nullptr) continue;
        const auto id = hp->getParameterID();
        for (auto& key : params.getAllKeys())
        {
            // VST3 parameter IDs are hashed; match by name or by the textual id embedded in the name
            if (key.equalsIgnoreCase (p->getName (64)) || key.equalsIgnoreCase (id))
            {
                const float v = p->getValueForText (params[key]);
                p->setValueNotifyingHost (v);
                std::cerr << "set " << p->getName (64) << " = " << p->getText (v, 64) << "\n";
            }
        }
    }

    if (stateRoundTrip)
    {
        juce::MemoryBlock mb;
        plugin->getStateInformation (mb);
        plugin->setStateInformation (mb.getData(), (int) mb.getSize());
        std::cerr << "state round-trip: " << mb.getSize() << " bytes\n";
    }

    plugin->prepareToPlay (sr, block);
    const int latency = plugin->getLatencySamples();
    std::cerr << "latency: " << latency << " samples\n";

    const int numIn = plugin->getTotalNumInputChannels();
    const int numOut = plugin->getTotalNumOutputChannels();
    const int numCh = std::max (numIn, numOut);
    const int mainInCh = plugin->getBusCount (true) > 0 ? plugin->getChannelCountOfBus (true, 0) : 0;
    const int tail = (int) (sr * 0.5);
    const int total = len + latency + tail;

    juce::AudioBuffer<float> out (2, total);
    juce::AudioBuffer<float> buf (numCh, block * 2);

    juce::Random rng (42);
    for (int pos = 0, n = 0; pos < total; pos += n)
    {
        n = std::min (varBlocks ? 1 + rng.nextInt (block) : block, total - pos);
        buf.setSize (numCh, n, false, false, true);
        buf.clear();
        // input channels: main bus first, then sidechain
        const int firstCh = toSidechain ? mainInCh : 0;
        const int chCount = toSidechain ? numIn - mainInCh : mainInCh;
        for (int c = 0; c < chCount; ++c)
            for (int i = 0; i < n; ++i)
                if (pos + i < len) buf.setSample (firstCh + c, i, input.getSample (0, pos + i));

        juce::MidiBuffer midi;
        for (auto& nt : notes)
        {
            const int on = (int) (nt.start * sr), off = (int) (nt.end * sr);
            if (on >= pos && on < pos + n) midi.addEvent (juce::MidiMessage::noteOn (1, nt.pitch, (juce::uint8) 100), on - pos);
            if (off >= pos && off < pos + n) midi.addEvent (juce::MidiMessage::noteOff (1, nt.pitch), off - pos);
        }

        plugin->processBlock (buf, midi);
        for (int c = 0; c < 2; ++c)
            out.copyFrom (c, pos, buf, std::min (c, numOut - 1), 0, n);
    }

    // remove latency so output aligns with input
    juce::AudioBuffer<float> aligned (2, len);
    for (int c = 0; c < 2; ++c) aligned.copyFrom (c, 0, out, c, latency, len);

    outFile.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (new juce::FileOutputStream (outFile), sr, 2, 24, {}, 0));
    writer->writeFromAudioSampleBuffer (aligned, 0, len);

    std::cerr << "rendered " << len << " samples, peak " << aligned.getMagnitude (0, len) << "\n";
    if (snapshotPath.isNotEmpty())
    {
        if (std::unique_ptr<juce::AudioProcessorEditor> ed { plugin->createEditorIfNeeded() })
        {
            ed->setSize (ed->getWidth(), ed->getHeight());
            auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            juce::File f (juce::File::getCurrentWorkingDirectory().getChildFile (snapshotPath));
            f.deleteFile();
            juce::FileOutputStream os (f);
            juce::PNGImageFormat().writeImageToStream (img, os);
            std::cerr << "snapshot " << img.getWidth() << "x" << img.getHeight() << "\n";
            plugin->editorBeingDeleted (ed.get());
        }
    }

    plugin->releaseResources();
    return 0;
}
