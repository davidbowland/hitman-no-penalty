#include "doctest.h"

#include "NpLogTopics.h"

#include <algorithm>
#include <set>
#include <string_view>

TEST_CASE("nopenalty log topics: every topic has its own log_ key and starts on") {
    std::set<std::string_view> keys;

    for (const np::LogTopic topic : np::kLogTopics) {
        const std::string_view key = np::LogTopicKey(topic);
        CAPTURE(key);
        CHECK(key.substr(0, 4) == "log_");
        CHECK(keys.insert(key).second);
        CHECK(np::LogTopicOn(topic));
    }

    CHECK(keys.size() == np::kLogTopicCount);
}

TEST_CASE("nopenalty log topics: the tool lists have their own switch") {
    CHECK(np::LogTopicKey(np::LogTopic::Tools) == "log_tools");
    CHECK(std::find(np::kLogTopics.begin(), np::kLogTopics.end(), np::LogTopic::Tools) != np::kLogTopics.end());
}

TEST_CASE("nopenalty log topics: the Freelancer shortcut has its own switch") {
    CHECK(np::LogTopicKey(np::LogTopic::QuickStart) == "log_quick_start");
    CHECK(std::find(np::kLogTopics.begin(), np::kLogTopics.end(), np::LogTopic::QuickStart) != np::kLogTopics.end());
}

TEST_CASE("nopenalty log topics: a switch turns only its own topic off") {
    np::SetLogTopicOn(np::LogTopic::GameEvents, false);
    CHECK_FALSE(np::LogTopicOn(np::LogTopic::GameEvents));
    CHECK(np::LogTopicOn(np::LogTopic::Exit));

    np::SetLogTopicOn(np::LogTopic::GameEvents, true);
    CHECK(np::LogTopicOn(np::LogTopic::GameEvents));
}
