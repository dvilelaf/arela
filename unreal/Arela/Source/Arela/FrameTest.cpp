#include "Frame.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFrameTest, "Arela.Frame",
                                 EAutomationTestFlags_ApplicationContextMask |
                                     EAutomationTestFlags::EngineFilter)

bool FFrameTest::RunTest(const FString &) {
    const arela::Vec3 East{1, 0, 0}, North{0, 1, 0}, Up{0, 0, 1};

    // Contract of docs/formats.md: UE.X = north*100, UE.Y = east*100, UE.Z = up*100.
    TestEqual("point", Frame::ToUnreal({3, 5, 7}), FVector(500, 300, 700));
    TestEqual("round trip", Frame::ToUnreal(Frame::ToCore(FVector(12, -34, 56))),
              FVector(12, -34, 56));

    // Flying north and level, the right wing points east.
    const FQuat Level = Frame::Rotation(North, Up);
    TestEqual("nose", Level.GetForwardVector(), FVector(1, 0, 0));
    TestEqual("right wing", Level.GetRightVector(), Frame::Direction(East));

    // Climbing 45 degrees to the east: positive pitch, yaw 90.
    const FRotator Climb = Frame::Rotation({1, 0, 1}, {-1, 0, 1}).Rotator();
    TestEqual("pitch", Climb.Pitch, 45.0, 1e-6);
    TestEqual("yaw", Climb.Yaw, 90.0, 1e-6);

    TestEqual("compass west", Frame::Compass(270, 0).Vector(), Frame::Direction({-1, 0, 0}));
    return true;
}
#endif
