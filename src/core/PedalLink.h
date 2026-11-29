#pragma once

#include "Bytes.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>

namespace pilot
{
// The USB MIDI connection to the pedal. Requests are synchronous (call them from a worker
// thread, never the message or audio thread); messages nobody waits for go to `onUnsolicited`.
class PedalLink : private juce::MidiInputCallback
{
public:
    static constexpr uint8_t deviceId = 0x61;

    PedalLink();
    ~PedalLink() override;

    // Opens the pedal's MIDI ports. Returns an error text, or empty on success.
    juce::String open();
    void close();
    bool isOpen() const { return output != nullptr && input != nullptr; }
    juce::String portName() const { return name; }

    // Raw MIDI message (SysEx with F0/F7, or a channel message).
    void send (const Bytes& message);
    // Wraps `body` as F0 52 00 61 <body> F7 and sends it.
    void sendCommand (const Bytes& body);

    using Match = std::function<bool (const Bytes&)>;
    // Sends `message` and waits for the first incoming message `match` accepts.
    std::optional<Bytes> ask (const Bytes& message, const Match& match, int timeoutMs);
    // A command whose answer is the next SysEx from the pedal (file and status commands).
    std::optional<Bytes> askCommand (const Bytes& body, int timeoutMs = 1500);

    std::function<void (const Bytes&)> onUnsolicited;

    static Bytes command (const Bytes& body);
    static bool isFromPedal (const Bytes& m) { return m.size() >= 5 && m[0] == 0xf0 && m[1] == 0x52 && m[3] == deviceId; }

private:
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;

    std::unique_ptr<juce::MidiInput> input;
    std::unique_ptr<juce::MidiOutput> output;
    juce::String name;

    std::mutex lock;
    std::condition_variable answered;
    Match waiting;
    std::optional<Bytes> answer;
    std::mutex sendLock;
};
} // namespace pilot
