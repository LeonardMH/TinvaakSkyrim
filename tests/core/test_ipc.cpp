// SPDX-License-Identifier: MIT
#include <doctest/doctest.h>

#include "shared/ipc/messages.h"

using namespace tvk::ipc;

namespace {

template <class T>
T RoundTrip(const T& in)
{
    auto parsed = FromJson(ToJson(Message{ in }));
    REQUIRE(parsed);
    REQUIRE(std::holds_alternative<T>(*parsed));
    return std::get<T>(*parsed);
}

}  // namespace

TEST_CASE("ipc: every message round trips")
{
    auto h = RoundTrip(Hello{ kProtocolVersion, "sherpa-transducer", "zipformer-small", "0.1.0", 16000 });
    CHECK(h.engine == "sherpa-transducer");
    CHECK(h.protocol == kProtocolVersion);
    auto v = RoundTrip(SetVocabulary{ 7, { "fireball", "fus ro dah" } });
    CHECK(v.generation == 7);
    CHECK(v.phrases.size() == 2);
    auto l = RoundTrip(SetListening{ true, false, 0.7f });
    CHECK(l.pushToTalk);
    CHECK_FALSE(l.active);
    CHECK(RoundTrip(PushToTalk{ true }).down);
    Utterance u;
    u.generation = 3;
    u.hypotheses = { { "fireball", 0.92f }, { "fire ball", 0.6f } };
    u.latencyMs = 180;
    u.source = "mic";
    auto u2 = RoundTrip(u);
    REQUIRE(u2.hypotheses.size() == 2);
    CHECK(u2.hypotheses[0].confidence == doctest::Approx(0.92f));
    CHECK(u2.source == "mic");
    CHECK(RoundTrip(Level{ 0.25f, true }).speech);
    CHECK(RoundTrip(SetLevelMeter{ true }).enabled);
    CHECK(RoundTrip(Heartbeat{ 42 }).seq == 42);
    CHECK(RoundTrip(Error{ "model", "missing" }).text == "missing");
    CHECK(RoundTrip(Shutdown{ "bye" }).reason == "bye");
    CHECK(RoundTrip(InjectClip{ "C:/clips/a.wav" }).path == "C:/clips/a.wav");
    CHECK(RoundTrip(TeachStart{ "k", 3 }).takes == 3);
    CHECK(RoundTrip(TeachResult{ "k", { "a", "b" }, true, "" }).transcripts.size() == 2);
    RoundTrip(ListDevices{});
    CHECK(RoundTrip(Devices{ { "Mic A", "Mic B" }, "Mic A" }).names.size() == 2);
    CHECK(RoundTrip(SetDevice{ "Mic B" }).name == "Mic B");
    const auto take = RoundTrip(TeachTake{ "k", 2, 3, "gaul tour" });
    CHECK(take.take == 2);
    CHECK(take.text == "gaul tour");
    const auto mic = RoundTrip(MicStatus{ false, "muted in Windows" });
    CHECK_FALSE(mic.ok);
    CHECK(mic.text == "muted in Windows");
}

TEST_CASE("ipc: bad input is rejected with a reason")
{
    std::string err;
    CHECK_FALSE(FromJson("{", &err));
    CHECK_FALSE(err.empty());
    CHECK_FALSE(FromJson(R"({"type":"Nope"})", &err));
    CHECK(err.find("Nope") != std::string::npos);
    CHECK_FALSE(FromJson("[]", &err));
    auto lenient = FromJson(R"({"type":"Utterance","hypotheses":[{"text":"x","confidence":"bad"}]})");
    REQUIRE(lenient);
    CHECK(std::get<Utterance>(*lenient).hypotheses[0].confidence == doctest::Approx(1.0f));
}

TEST_CASE("ipc: frames survive being split and joined")
{
    const auto a = Frame(Heartbeat{ 1 });
    const auto b = Frame(SetVocabulary{ 2, { "oakflesh" } });
    const std::string stream = a + b;
    FrameReader r;
    for (char c : stream) {
        r.Append(&c, 1);
    }
    auto first = r.Next();
    auto second = r.Next();
    REQUIRE(first);
    REQUIRE(second);
    CHECK_FALSE(r.Next());
    CHECK(std::holds_alternative<Heartbeat>(*FromJson(*first)));
    CHECK(std::get<SetVocabulary>(*FromJson(*second)).phrases[0] == "oakflesh");

    FrameReader big;
    const char huge[4] = { '\xff', '\xff', '\xff', '\x7f' };
    big.Append(huge, 4);
    CHECK_FALSE(big.Next());
    CHECK(big.Broken());
}
