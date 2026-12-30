#include "sceneui/Leaderboard.h"
#include "app/tests/AbstractTest.h"

namespace sceneui {

class LeaderboardTest : public app::AbstractTest {
protected:
	static core::String score(int value, int timeBase = 0) {
		return Leaderboard::formatScore(value, timeBase);
	}
	static core::String text(const char *event) {
		return Leaderboard::eventText(json::Json::parseStrict(event));
	}
	static http::Request request(int score, bool friends) {
		Leaderboard board;
		board._key = "race";
		board._endpoint = "/highscore";
		board._friends = friends;
		return board.buildRequest(score);
	}
};

TEST_F(LeaderboardTest, testRaceTimes) {
	EXPECT_EQ("938875", score(938875));
	EXPECT_EQ("1:01.125", score(938875, 1000000));
	EXPECT_EQ("0:59.999", score(940001, 1000000));
	EXPECT_EQ("16:39.999+", score(1, 1000000));
	EXPECT_EQ("---", score(1000001, 1000000));
}

TEST_F(LeaderboardTest, testAccountScores) {
	EXPECT_EQ("/highscore?key=race", request(0, false).url());
	EXPECT_EQ("/highscore?scope=friends&key=race", request(0, true).url());
	const http::Request post = request(42, true);
	EXPECT_EQ(http::RequestType::POST, post.type());
	EXPECT_EQ("/highscore?scope=friends&events=1", post.url());
	const json::Json data = json::Json::parseStrict(core::String((const char *)post.body().data(), post.body().size()));
	EXPECT_EQ(2u, data.size());
	EXPECT_EQ("race", data.strVal("key", ""));
	EXPECT_EQ(42, data.intVal("value", 0));
}

TEST_F(LeaderboardTest, testFixedNotices) {
	_testApp->setLanguage("en");
	EXPECT_EQ("You passed Willy42!", text(R"({"type":"passed","name":"Willy42","count":1})"));
	EXPECT_EQ("Willy passed you! (+1)", text(R"({"type":"passed_by","name":"Willy","count":2})"));
	EXPECT_TRUE(text(R"({"type":"message","name":"Willy","count":1})").empty());
	EXPECT_TRUE(text(R"({"type":"passed","name":"Hello world","count":1})").empty());
	EXPECT_TRUE(text(R"({"type":"passed","name":"Willy","count":1,"message":"Hi"})").empty());
	EXPECT_TRUE(text(R"({"type":"passed","name":"Willy","count":0})").empty());
}

} // namespace sceneui
