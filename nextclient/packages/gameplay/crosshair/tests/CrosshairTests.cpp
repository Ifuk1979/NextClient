#include <gtest/gtest.h>

#include <crosshair/crosshair.h>

TEST(CrosshairSize, ResolvesNamesInAnyCase)
{
    EXPECT_EQ(crosshair::SizeIndex("auto"), crosshair::kSizeAuto);
    EXPECT_EQ(crosshair::SizeIndex("small"), 1);
    EXPECT_EQ(crosshair::SizeIndex("MEDIUM"), 2);
    EXPECT_EQ(crosshair::SizeIndex("Large"), 3);
    EXPECT_EQ(crosshair::SizeIndex("extra_small"), 4);
}

TEST(CrosshairSize, ResolvesNumbersTheWayTheStockClientDoes)
{
    EXPECT_EQ(crosshair::SizeIndex("0"), crosshair::kSizeAuto);
    EXPECT_EQ(crosshair::SizeIndex("1"), 1);
    EXPECT_EQ(crosshair::SizeIndex("3"), 3);
    EXPECT_EQ(crosshair::SizeIndex("4"), 4);
}

TEST(CrosshairSize, FallsBackToAutoForAnythingElse)
{
    EXPECT_EQ(crosshair::SizeIndex(nullptr), crosshair::kSizeAuto);
    EXPECT_EQ(crosshair::SizeIndex(""), crosshair::kSizeAuto);
    EXPECT_EQ(crosshair::SizeIndex("huge"), crosshair::kSizeAuto);
    EXPECT_EQ(crosshair::SizeIndex("7"), crosshair::kSizeAuto);
    EXPECT_EQ(crosshair::SizeIndex("smaller"), crosshair::kSizeAuto);
}

TEST(CrosshairSize, AutoPicksTheBaseFromTheScreenWidth)
{
    EXPECT_EQ(crosshair::ScaleBase(crosshair::kSizeAuto, 1920), 640);
    EXPECT_EQ(crosshair::ScaleBase(crosshair::kSizeAuto, 1024), 640);
    EXPECT_EQ(crosshair::ScaleBase(crosshair::kSizeAuto, 800), 800);
    EXPECT_EQ(crosshair::ScaleBase(crosshair::kSizeAuto, 640), 1024);
}

TEST(CrosshairSize, NamedSizesKeepTheirBaseWhateverTheScreen)
{
    EXPECT_EQ(crosshair::ScaleBase(1, 640), 1024);
    EXPECT_EQ(crosshair::ScaleBase(2, 1920), 800);
    EXPECT_EQ(crosshair::ScaleBase(3, 320), 640);
    EXPECT_EQ(crosshair::ScaleBase(4, 1920), 1400);
}

TEST(CrosshairSpread, DecaysFasterWhileWide)
{
    EXPECT_FLOAT_EQ(crosshair::Decay(10.0f, 0.1f), 7.7f);
    EXPECT_FLOAT_EQ(crosshair::Decay(4.0f, 0.1f), 2.48f);
}

TEST(CrosshairSpread, BarGrowsWithTheOpenedGapAndScalesToTheScreen)
{
    EXPECT_EQ(crosshair::BarSize(4.0f, crosshair::kRifleGap), 5);
    EXPECT_EQ(crosshair::BarSize(15.0f, crosshair::kRifleGap), 10);

    EXPECT_FLOAT_EQ(crosshair::ScaledDistance(10.0f, 1920, 640), 30.0f);
    EXPECT_EQ(crosshair::ScaledBarSize(5, 1920, 640), 15);
    EXPECT_EQ(crosshair::ScaledBarSize(5, 640, 640), 5);
}

TEST(CrosshairStyle, OffsetsClampAtZero)
{
    EXPECT_FLOAT_EQ(crosshair::AdjustedDistance(4.0f, -8), 0.0f);
    EXPECT_FLOAT_EQ(crosshair::AdjustedDistance(4.0f, 3), 7.0f);
    EXPECT_EQ(crosshair::AdjustedBarSize(4.0f, crosshair::kRifleGap, -5), 0);
    EXPECT_EQ(crosshair::AdjustedBarSize(4.0f, crosshair::kRifleGap, 4), 9);
}

TEST(CrosshairStyle, DefaultBarsMatchTheStockLayout)
{
    crosshair::Rect rects[crosshair::kMaxRects];
    int count = crosshair::BuildBars(100, 50, 4, 5, crosshair::Style{}, false, rects);

    ASSERT_EQ(count, 4);
    EXPECT_EQ(rects[0].x, 92);
    EXPECT_EQ(rects[0].y, 50);
    EXPECT_EQ(rects[1].x, 104);
    EXPECT_EQ(rects[2].y, 42);
    EXPECT_EQ(rects[3].y, 54);
}

TEST(CrosshairStyle, ThickOutlinedTWithDotDrawsOutlineFirst)
{
    crosshair::Style style;
    style.thickness = 3;
    style.outline = 1;
    style.dot = 3;

    crosshair::Rect rects[crosshair::kMaxRects];
    int count = crosshair::BuildBars(100, 50, 4, 5, style, true, rects);

    ASSERT_EQ(count, 8);
    EXPECT_TRUE(rects[0].outline);
    EXPECT_EQ(rects[0].x, 90);
    EXPECT_EQ(rects[0].y, 48);
    EXPECT_EQ(rects[0].wide, 7);
    EXPECT_EQ(rects[0].tall, 5);
    EXPECT_FALSE(rects[4].outline);
    EXPECT_EQ(rects[7].x, 99);
    EXPECT_EQ(rects[7].y, 49);
    EXPECT_EQ(rects[7].wide, 3);
}

TEST(CrosshairStyle, FixedAlphaOverridesTheFiringFade)
{
    EXPECT_EQ(crosshair::EffectiveAlpha(0, 120), 120);
    EXPECT_EQ(crosshair::EffectiveAlpha(200, 120), 200);
    EXPECT_EQ(crosshair::EffectiveAlpha(999, 120), 255);
}
