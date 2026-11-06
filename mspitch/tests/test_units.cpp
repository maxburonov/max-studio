#include <catch_amalgamated.hpp>
#include "mspitch/core/Units.h"
using Catch::Approx;

TEST_CASE ("Hz and cents convert both ways", "[units]")
{
    CHECK (mspitch::hzToCents (440.0) == Approx (6900.0));
    CHECK (mspitch::hzToCents (880.0) == Approx (8100.0));
    CHECK (mspitch::centsToHz (6000.0) == Approx (261.6256).epsilon (1e-6));
    for (double c : { 2400.0, 4537.25, 6914.0, 8150.5 })
        CHECK (mspitch::hzToCents (mspitch::centsToHz (c)) == Approx (c).margin (1e-9));
}

TEST_CASE ("cents fold to the shorter way round", "[units]")
{
    CHECK (mspitch::wrapCents (50.0) == Approx (50.0));
    CHECK (mspitch::wrapCents (1150.0) == Approx (-50.0));
    CHECK (mspitch::wrapCents (-700.0) == Approx (500.0));
}

TEST_CASE ("names show the cents off 12-TET", "[units]")
{
    CHECK (mspitch::centsToName (6900.0) == "A4");
    CHECK (mspitch::centsToName (6914.0) == "A4 +14");
    CHECK (mspitch::centsToName (6553.0) == "F#4 -47");    // nearer F#4 - 47 than F4 + 53
}
