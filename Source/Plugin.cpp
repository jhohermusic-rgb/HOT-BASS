#include <juce_audio_utils/juce_audio_utils.h>
using namespace juce;

// Ritmos de 1 compas (16 pasos): x nota, X acento, - alarga, . silencio
struct Rhythm { const char* name; const char* steps; };
static const Rhythm rhythms[] = {
 {"Offbeat",        "..X-..X-..X-..X-"}, {"Rolling",        ".xXx.xXx.xXx.xXx"},
 {"Galope",         "..xX..xX..xX..xX"}, {"Doble",          "..Xx..Xx..Xx..Xx"},
 {"Rumble",         ".x-x.x-x.x-x.x-x"}, {"Sincopa",        "..X..x..X.x...X."},
 {"Stab",           "...X..X....X..X."}, {"Triple",         ".XxX.XxX.XxX.XxX"},
 {"Largo",          ".X--.X--.X--.X--"}, {"Rebote",         "..X-.x...xX-..x."},
 {"Acid",           ".xX-.x.X.xX-x.X."}, {"Marcha",         "..x...X...x...Xx"},
 {"Empuje",         ".x.X.x.X.x.X.xXx"}, {"Hueco",          "..X-......X-..xx"},
 {"Peak",           "..XxX.x...XxX.xx"}, {"Final",          ".xXx.xXx..XxXXXX"}
};
// Lineas de notas: semitonos sobre la tonica (frigio), una por tiempo, 4 compases
struct BassLine { const char* name; int n[16]; };
static const BassLine lines[] = {
 {"Tonica",     {0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0}},
 {"Frigia",     {0,0,0,0, 0,0,0,1, 0,0,0,0, 0,0,1,1}},
 {"Oscura",     {0,0,0,0, -4,-4,-4,-4, -2,-2,-2,-2, 0,0,0,1}},
 {"Octavas",    {0,12,0,12, 0,12,0,12, 1,13,1,13, 0,12,0,12}},
 {"Subida",     {0,0,0,0, 3,3,3,3, 5,5,5,5, 7,7,8,10}},
 {"Caida",      {12,12,10,10, 8,8,7,7, 5,5,3,3, 1,1,0,0}},
 {"Tension",    {0,0,1,0, 0,0,3,1, 0,0,1,0, 7,5,3,1}},
 {"Himno",      {0,0,0,0, 8,8,8,8, 3,3,3,3, -2,-2,-2,-2}}
};
static constexpr int numR = 16, numL = 8;

struct Note { int start, len, pitch; bool accent; };
struct Pattern { std::array<Note, 64> notes; int size = 0; };

static Pattern makePattern (int preset, int root, int octave)
{
    Pattern p;
    const auto& r = rhythms[preset / numL];
    const auto& l = lines[preset % numL];
    for (int s = 0; s < 64; ++s)
    {
        const char c = r.steps[s % 16];
        if (c != 'x' && c != 'X') continue;
        int len = 1;
        while ((s % 16) + len < 16 && r.steps[(s % 16) + len] == '-') ++len;
        p.notes[(size_t) p.size++] = { s, len, 24 + 12 * octave + root + l.n[s / 4], c == 'X' };
    }
    return p;
}

class HotBass : public AudioProcessor
{
public:
    AudioProcessorValueTreeState params { *this, nullptr, "STATE", layout() };

    static AudioProcessorValueTreeState::ParameterLayout layout()
    {
        StringArray presets;
        for (int i = 0; i < numR * numL; ++i)
            presets.add (String (i + 1).paddedLeft ('0', 3) + "  " + rhythms[i / numL].name + " - " + lines[i % numL].name);
        AudioProcessorValueTreeState::ParameterLayout l;
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "preset", 1 }, "Preset", presets, 0),
               std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Tonalidad",
                   StringArray { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" }, 5),
               std::make_unique<AudioParameterInt>   (ParameterID { "octave", 1 }, "Octava", -1, 2, 0),
               std::make_unique<AudioParameterFloat> (ParameterID { "gate", 1 }, "Largo", 0.2f, 1.0f, 0.8f),
               std::make_unique<AudioParameterBool>  (ParameterID { "play", 1 }, "Escuchar", false),
               std::make_unique<AudioParameterBool>  (ParameterID { "sound", 1 }, "Sonido interno", true));
        return l;
    }

    HotBass() : AudioProcessor (BusesProperties().withOutput ("Out", AudioChannelSet::stereo(), true)) {}

    float value (const char* id) const { return params.getRawParameterValue (id)->load(); }
    Pattern current() const { return makePattern ((int) value ("preset"), (int) value ("key"), (int) value ("octave")); }

    void prepareToPlay (double sr, int) override { rate = sr; env = lp = 0; freePos = 0; }
    void releaseResources() override {}

    void processBlock (AudioBuffer<float>& audio, MidiBuffer& midi) override
    {
        ScopedNoDenormals noDenormals;
        audio.clear(); midi.clear();

        double bpm = 140.0, ppq = freePos;
        bool host = false;
        if (auto* head = getPlayHead())
            if (auto pos = head->getPosition())
            {
                bpm = pos->getBpm().orFallback (140.0);
                if (pos->getIsPlaying()) { host = true; ppq = pos->getPpqPosition().orFallback (freePos); }
            }
        const bool running = host || value ("play") > 0.5f;
        if (! running) freePos = 0;
        const double inc = bpm / (60.0 * rate);
        const auto pat = current();
        const double gate = value ("gate");
        const bool sound = value ("sound") > 0.5f;

        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            int index = -1;
            if (running)
            {
                double step = std::fmod ((ppq + i * inc) * 4.0, 64.0);
                if (step < 0) step += 64.0;
                for (int n = 0; n < pat.size; ++n)
                {
                    const auto& note = pat.notes[(size_t) n];
                    if (step >= note.start && step < note.start + note.len * gate) { index = n; break; }
                }
            }
            const int pitch = index < 0 ? -1 : pat.notes[(size_t) index].pitch;

            if (index != lastIndex || pitch != lastPitch)
            {
                if (lastPitch >= 0) midi.addEvent (MidiMessage::noteOff (1, lastPitch), i);
                if (pitch >= 0)
                {
                    const bool accent = pat.notes[(size_t) index].accent;
                    midi.addEvent (MidiMessage::noteOn (1, pitch, (uint8) (accent ? 120 : 92)), i);
                    freq = MidiMessage::getMidiNoteInHertz (pitch);
                    env = accent ? 1.0f : 0.75f;
                }
                lastIndex = index; lastPitch = pitch;
            }

            amp += ((lastPitch >= 0 ? 1.0f : 0.0f) - amp) * 0.005f;
            phase = std::fmod (phase + freq / rate, 1.0);
            env *= (float) std::exp (-1.0 / (0.12 * rate));
            const float saw = (float) (2.0 * phase - 1.0);
            lp += (saw - lp) * jmin (1.0f, (float) (MathConstants<double>::twoPi * (150.0 + 2500.0 * env) / rate));
            const float sub = (float) std::sin (MathConstants<double>::twoPi * phase);
            const float out = sound ? std::tanh (2.5f * (lp + 0.7f * sub)) * amp * 0.35f : 0.0f;
            for (int ch = 0; ch < audio.getNumChannels(); ++ch) audio.setSample (ch, i, out);
        }
        if (running && ! host) freePos += audio.getNumSamples() * inc;
    }

    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "Hot Bass"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock& d) override
    {
        if (auto xml = params.copyState().createXml()) copyXmlToBinary (*xml, d);
    }
    void setStateInformation (const void* d, int size) override
    {
        if (auto xml = getXmlFromBinary (d, size)) params.replaceState (ValueTree::fromXml (*xml));
    }

private:
    double rate = 44100, freePos = 0, phase = 0, freq = 50;
    float env = 0, lp = 0, amp = 0;
    int lastIndex = -1, lastPitch = -1;
};

struct DragBox : Component
{
    std::function<void()> drag;
    bool done = false;
    void paint (Graphics& g) override
    {
        g.setColour (Colour (0xffff4d2e)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
        g.setColour (Colours::black); g.setFont (18.0f);
        g.drawText ("ARRASTRA EL MIDI A TU DAW", getLocalBounds(), Justification::centred);
    }
    void mouseDown (const MouseEvent&) override { done = false; }
    void mouseDrag (const MouseEvent& e) override
    {
        if (! done && e.getDistanceFromDragStart() > 6) { done = true; drag(); }
    }
};

class Editor : public AudioProcessorEditor, public DragAndDropContainer
{
    using Combo = AudioProcessorValueTreeState::ComboBoxAttachment;
    using Slide = AudioProcessorValueTreeState::SliderAttachment;
    using Push  = AudioProcessorValueTreeState::ButtonAttachment;
public:
    explicit Editor (HotBass& owner) : AudioProcessorEditor (owner), p (owner)
    {
        fill (preset, "preset"); fill (key, "key");
        for (auto* s : { &octave, &gate })
        {
            s->setSliderStyle (Slider::LinearHorizontal);
            s->setTextBoxStyle (Slider::TextBoxRight, false, 45, 22);
        }
        for (auto* c : std::initializer_list<Component*> { &preset, &prev, &next, &key, &octave, &gate, &play, &sound, &box })
            addAndMakeVisible (c);
        presetA = std::make_unique<Combo> (p.params, "preset", preset);
        keyA    = std::make_unique<Combo> (p.params, "key", key);
        octA    = std::make_unique<Slide> (p.params, "octave", octave);
        gateA   = std::make_unique<Slide> (p.params, "gate", gate);
        playA   = std::make_unique<Push>  (p.params, "play", play);
        soundA  = std::make_unique<Push>  (p.params, "sound", sound);
        prev.onClick = [this] { move (-1); };
        next.onClick = [this] { move (1); };
        box.drag = [this] { exportMidi(); };
        setSize (520, 270);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (Colour (0xff111114));
        g.setColour (Colours::white); g.setFont (26.0f);
        g.drawText ("HOT BASS", 16, 8, 300, 34, Justification::centredLeft);
        g.setFont (13.0f); g.setColour (Colours::grey);
        g.drawText ("Tonalidad", 16, 92, 80, 24, Justification::centredLeft);
        g.drawText ("Octava", 176, 92, 60, 24, Justification::centredLeft);
        g.drawText ("Largo", 346, 92, 50, 24, Justification::centredLeft);
    }

    void resized() override
    {
        prev.setBounds (16, 50, 36, 30); preset.setBounds (58, 50, 404, 30); next.setBounds (468, 50, 36, 30);
        key.setBounds (90, 92, 70, 24); octave.setBounds (226, 92, 110, 24); gate.setBounds (388, 92, 116, 24);
        play.setBounds (16, 132, 120, 28); sound.setBounds (150, 132, 160, 28);
        box.setBounds (16, 178, 488, 72);
    }

private:
    void fill (ComboBox& c, const char* id)
    {
        c.addItemList (static_cast<AudioParameterChoice*> (p.params.getParameter (id))->choices, 1);
    }
    void move (int d)
    {
        preset.setSelectedItemIndex ((preset.getSelectedItemIndex() + d + numR * numL) % (numR * numL));
    }
    void exportMidi()
    {
        const auto pat = p.current();
        const double gateValue = p.value ("gate");
        MidiMessageSequence seq;
        for (int i = 0; i < pat.size; ++i)
        {
            const auto& n = pat.notes[(size_t) i];
            seq.addEvent (MidiMessage::noteOn (1, n.pitch, (uint8) (n.accent ? 120 : 92)), n.start * 240.0);
            seq.addEvent (MidiMessage::noteOff (1, n.pitch), (n.start + n.len * gateValue) * 240.0);
        }
        seq.addEvent (MidiMessage::endOfTrack(), 64 * 240.0);
        seq.updateMatchedPairs();
        MidiFile mf; mf.setTicksPerQuarterNote (960); mf.addTrack (seq);
        auto file = File::getSpecialLocation (File::tempDirectory)
                        .getChildFile ("HotBass " + preset.getText() + " " + key.getText() + ".mid");
        file.deleteFile();
        FileOutputStream os (file);
        if (os.openedOk() && mf.writeTo (os))
        {
            os.flush();
            performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
        }
    }

    HotBass& p;
    ComboBox preset, key;
    TextButton prev { "<" }, next { ">" };
    Slider octave, gate;
    ToggleButton play { "Escuchar" }, sound { "Sonido interno" };
    DragBox box;
    std::unique_ptr<Combo> presetA, keyA;
    std::unique_ptr<Slide> octA, gateA;
    std::unique_ptr<Push> playA, soundA;
};

AudioProcessorEditor* HotBass::createEditor() { return new Editor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new HotBass(); }
