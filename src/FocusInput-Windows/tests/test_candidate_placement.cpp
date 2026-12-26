#include "tests/test_framework.h"
#include "ui/CandidatePlacement.h"

using namespace focus;

TEST(CandidatePlacement, BottomInputLineRemainsVisible) {
  const RECT work{0, 0, 1920, 1040}, line{200, 995, 202, 1025};
  const SIZE size{600, 42};
  const auto point = CandidateOrigin(line, size, work, 4, WindowPlacement::kAuto);
  EXPECT_TRUE(point.y + size.cy + 4 <= line.top);
  EXPECT_TRUE(point.x == line.left);
}

TEST(CandidatePlacement, NormalLineStaysBelow) {
  const RECT work{0, 0, 1920, 1040}, line{200, 400, 202, 430};
  const auto point = CandidateOrigin(line, {600, 42}, work, 4, WindowPlacement::kAuto);
  EXPECT_TRUE(point.y == line.bottom + 4);
}

TEST(CandidatePlacement, NegativeMonitorAndScaledLine) {
  const RECT work{-1920, -1080, 0, -40}, line{-100, -100, -98, -50};
  const SIZE size{900, 63};
  const auto point = CandidateOrigin(line, size, work, 6, WindowPlacement::kAuto);
  EXPECT_TRUE(point.y + size.cy + 6 <= line.top);
  EXPECT_TRUE(point.x + size.cx <= work.right);
  EXPECT_TRUE(point.x >= work.left);
}

TEST(CandidatePlacement, MultilineCompositionIsNotCovered) {
  const RECT work{0, 0, 1920, 1040}, line{400, 900, 900, 1035};
  const SIZE size{600, 42};
  const auto point = CandidateOrigin(line, size, work, 4, WindowPlacement::kAuto);
  EXPECT_TRUE(point.y + size.cy + 4 <= line.top);
}
