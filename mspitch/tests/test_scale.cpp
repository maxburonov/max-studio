#include <catch_amalgamated.hpp>
#include "mspitch/tuning/Scale.h"
#include <filesystem>
using Catch::Approx;

TEST_CASE ("12-TET finds the nearest note in any octave", "[scale]")
{
    auto s = mspitch::Scale::twelveTet (6000.0);
    REQUIRE (s.isValid());
    auto m = s.nearest (6914.0);
    CHECK (s.degrees[(size_t) m.degree].name == "A");
    CHECK (m.targetCents == Approx (6900.0));
    CHECK (m.deviation == Approx (14.0));
    auto low = s.nearest (2390.0);            // just under C1: the nearest is C1 itself
    CHECK (low.targetCents == Approx (2400.0));
    CHECK (low.deviation == Approx (-10.0));
}

TEST_CASE ("a microtonal scale keeps its own centres", "[scale]")
{
    mspitch::Scale s;
    s.id = "test"; s.name = "Test"; s.rootCents = 6200.0;           // D4
    s.degrees = { { "D", 0 }, { "E-", 185 }, { "F+", 350 }, { "G", 500 }, { "A-", 680 } };
    REQUIRE (s.isValid());
    auto m = s.nearest (6538.0);                                    // F4 +38
    CHECK (s.degrees[(size_t) m.degree].name == "F+");
    CHECK (m.targetCents == Approx (6550.0));
    CHECK (m.deviation == Approx (-12.0));
    s.transpose (-200.0);                                           // root C4: everything moves with it
    CHECK (s.nearest (6338.0).targetCents == Approx (6350.0));
    CHECK (s.degreeCents (3, 7000.0) == Approx (6000.0 + 500.0));          // the octave C4..C5 holds 7000
    CHECK (s.degreeCents (3, 7300.0) == Approx (7200.0 + 500.0));
}

TEST_CASE ("bad scales are refused", "[scale]")
{
    mspitch::Scale s; s.degrees = { { "a", 0 }, { "b", 0 } };
    std::string why;
    CHECK_FALSE (s.isValid (&why));
    s.normalise();
    CHECK (s.isValid());
    s.degrees.push_back ({ "c", 1300 });
    CHECK_FALSE (s.isValid());
    s.normalise();                                                  // 1300 folds to 100
    CHECK (s.isValid());
    CHECK (s.degrees.back().cents == Approx (100.0));
    CHECK_FALSE (mspitch::scaleFromJson ("{ nope").has_value());
    CHECK_FALSE (mspitch::scaleFromJson (R"({"format":"mspitch-scale","version":1,"degrees":[{"cents":1500}]})").has_value());
}

TEST_CASE ("JSON save and load round trip", "[scale]")
{
    mspitch::Scale s;
    s.id = "sample-segoh"; s.name = "Segoh (sample)"; s.system = "uzbek-maqom"; s.placeholder = true;
    s.notes = "placeholder values, not confirmed"; s.rootCents = 6200.0;
    s.degrees = { { "1", 0 }, { "2", 185.5 }, { "3", 350.25 } };
    const auto path = (std::filesystem::temp_directory_path() / "mspitch_scale.json").string();
    REQUIRE (mspitch::saveScale (s, path));
    std::string err;
    auto back = mspitch::loadScale (path, &err);
    REQUIRE (back.has_value());
    CHECK (back->id == s.id);
    CHECK (back->placeholder);
    CHECK (back->system == "uzbek-maqom");
    CHECK (back->rootCents == Approx (6200.0));
    REQUIRE (back->degrees.size() == 3);
    CHECK (back->degrees[2].cents == Approx (350.25));
    std::filesystem::remove (path);
}

TEST_CASE ("the shipped profiles load and the unconfirmed ones say so", "[scale][profiles]")
{
    for (auto& e : std::filesystem::directory_iterator (MSPITCH_PROFILES_DIR))
    {
        if (e.path().extension() != ".json") continue;
        std::string err;
        auto s = mspitch::loadScale (e.path().string(), &err);
        INFO (e.path().string() << ": " << err);
        REQUIRE (s.has_value());
        if (s->system != "12tet") CHECK (s->placeholder);   // nothing is confirmed by specialists yet
    }
}
