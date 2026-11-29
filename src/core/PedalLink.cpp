#include "PedalLink.h"
#include <cstdio>
#include <cstdlib>

namespace pilot
{
PedalLink::PedalLink() = default;
PedalLink::~PedalLink() { close(); }

Bytes PedalLink::command (const Bytes& body)
{
    Bytes m { 0xf0, 0x52, 0x00, deviceId };
    m.insert (m.end(), body.begin(), body.end());
    m.push_back (0xf7);
    return m;
}

juce::String PedalLink::open()
{
    close();
    auto pick = [] (const juce::Array<juce::MidiDeviceInfo>& list) -> std::optional<juce::MidiDeviceInfo>
    {
        for (auto& d : list)
            if (d.name.containsIgnoreCase ("ZOOM MS"))
                return d;
        return std::nullopt;
    };
    const auto in = pick (juce::MidiInput::getAvailableDevices());
    const auto out = pick (juce::MidiOutput::getAvailableDevices());
    if (! in || ! out)
        return "The pedal is not connected over USB.";

    input = juce::MidiInput::openDevice (in->identifier, this);
    output = juce::MidiOutput::openDevice (out->identifier);
    if (input == nullptr || output == nullptr)
    {
        close();
        return "Could not open the pedal's MIDI port. Close other editors that use it and try again.";
    }
    name = in->name;
    input->start();
    return {};
}

void PedalLink::close()
{
    if (input != nullptr)
        input->stop();
    input.reset();
    output.reset();
}

void PedalLink::send (const Bytes& m)
{
    std::lock_guard<std::mutex> g (sendLock);
    if (output == nullptr || m.empty())
        return;
    if (m[0] == 0xf0)
        output->sendMessageNow (juce::MidiMessage::createSysExMessage (m.data() + 1, (int) m.size() - 2));
    else
        output->sendMessageNow (juce::MidiMessage (m.data(), (int) m.size()));
}

void PedalLink::sendCommand (const Bytes& body) { send (command (body)); }

std::optional<Bytes> PedalLink::ask (const Bytes& message, const Match& match, int timeoutMs)
{
    std::unique_lock<std::mutex> l (lock);
    answer.reset();
    waiting = match;
    l.unlock();
    send (message);
    l.lock();
    answered.wait_for (l, std::chrono::milliseconds (timeoutMs), [this] { return answer.has_value(); });
    waiting = nullptr;
    if (! answer && std::getenv ("PILOT_DEBUG") != nullptr)
        std::fprintf (stderr, "timeout after %d ms: %s\n", timeoutMs, toHex (message).substr (0, 60).c_str());
    auto result = std::move (answer);
    answer.reset();
    return result;
}

std::optional<Bytes> PedalLink::askCommand (const Bytes& body, int timeoutMs)
{
    return ask (command (body), [] (const Bytes& m) { return isFromPedal (m); }, timeoutMs);
}

void PedalLink::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& msg)
{
    Bytes m (msg.getRawData(), msg.getRawData() + msg.getRawDataSize());
    if (m.empty() || m[0] == 0xfe || m[0] == 0xf8)
        return;
    {
        std::lock_guard<std::mutex> g (lock);
        if (waiting && ! answer && waiting (m))
        {
            answer = std::move (m);
            answered.notify_all();
            return;
        }
    }
    if (onUnsolicited)
        onUnsolicited (m);
}
} // namespace pilot
