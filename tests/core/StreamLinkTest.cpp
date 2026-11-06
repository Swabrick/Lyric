#include "Lyric/core/StreamLink.hpp"

#include <gtest/gtest.h>

using namespace lyric::core::streamlink;

namespace {
const char* const kUrl = "https://rr3---sn-abc.googlevideo.com/videoplayback?expire=1800000000&ip=1.2.3.4&clen=3412345&mime=audio%2Fwebm&itag=251";
}

TEST(StreamLinkTest, ReadsNamedParametersFromTheQuery) {
    EXPECT_EQ(queryParameter(kUrl, "ip"), "1.2.3.4");
    EXPECT_EQ(queryParameter(kUrl, "mime"), "audio%2Fwebm");
    EXPECT_EQ(queryParameter(kUrl, "itag"), "251");
    EXPECT_EQ(queryParameter(kUrl, "nope"), "");
    EXPECT_EQ(queryParameter("https://x.example/a", "ip"), "");
}

TEST(StreamLinkTest, ParameterNamesMatchWholeNamesOnly) {
    EXPECT_EQ(queryParameter("https://x/?xexpire=5&expire=7", "expire"), "7");
    EXPECT_EQ(queryParameter("https://x/?expire=5#expire=9", "expire"), "5");
    EXPECT_EQ(queryParameter("https://x/?flag&a=1", "flag"), "");
}

TEST(StreamLinkTest, ExpiryAndLengthAreNumbersOrNothing) {
    EXPECT_EQ(expiryEpoch(kUrl), 1800000000);
    EXPECT_EQ(contentLength(kUrl), 3412345);
    EXPECT_FALSE(expiryEpoch("https://x/?expire=soon"));
    EXPECT_FALSE(expiryEpoch("https://x/?expire=-5"));
    EXPECT_FALSE(contentLength("https://x/?clen=0"));
    EXPECT_FALSE(contentLength("https://x/"));
}

TEST(StreamLinkTest, AnAddressIsUsableUntilShortlyBeforeItExpires) {
    EXPECT_TRUE(stillUsable(kUrl, 1700000000, 1700000100));
    EXPECT_TRUE(stillUsable(kUrl, 0, 1800000000 - 601));
    EXPECT_FALSE(stillUsable(kUrl, 0, 1800000000 - 599)) << "inside the safety margin: ask again";
    EXPECT_FALSE(stillUsable(kUrl, 0, 1800000001));
}

TEST(StreamLinkTest, AnAddressWithoutAnExpiryIsTrustedForAWhile) {
    EXPECT_TRUE(stillUsable("https://x/a", 1000, 1000 + 3600));
    EXPECT_FALSE(stillUsable("https://x/a", 1000, 1000 + 2 * 60 * 60));
    EXPECT_TRUE(stillUsable("https://x/a", 1000, 1000 + 7000, 600, 8000));
}
