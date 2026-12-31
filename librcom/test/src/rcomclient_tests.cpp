#include <deque>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "gmock/gmock.h"

#include "rcom/RcomClient.h"
#include "rcom/ConsoleLog.h"

using namespace std;
using namespace testing;
using namespace rcom;

/* A fake link: recv() hands out the queued messages in order and
 * reports a time-out when the queue is empty. Sent messages are
 * recorded. */
class FakeMessageLink : public IMessageLink
{
public:
        struct Incoming {
                RecvStatus status;
                std::string data;
        };

        std::string topic_;
        std::deque<Incoming> incoming_;
        std::vector<std::string> sent_;
        RecvStatus status_;

        FakeMessageLink() : topic_("test"), incoming_(), sent_(), status_(kRecvTimeOut) {}
        ~FakeMessageLink() override = default;

        void push_text(const std::string& s) { incoming_.push_back({kRecvText, s}); }
        void push_binary(const std::string& s) { incoming_.push_back({kRecvBinary, s}); }

        std::string& get_topic() override { return topic_; }

        bool recv(MemBuffer& message, double timeout) override {
                (void) timeout;
                message.clear();
                if (incoming_.empty()) {
                        status_ = kRecvTimeOut;
                        return false;
                }
                Incoming next = incoming_.front();
                incoming_.pop_front();
                message.append(next.data);
                status_ = next.status;
                return true;
        }

        bool send(MemBuffer& message, MessageType type) override {
                (void) type;
                sent_.push_back(message.tostring());
                return true;
        }

        RecvStatus recv_status() override { return status_; }
        bool is_connected() override { return true; }
};

class rcomclient_tests : public ::testing::Test
{
protected:
        ConsoleLog log_;
        FakeMessageLink *link_;
        std::unique_ptr<RcomClient> client_;

        rcomclient_tests() : log_(), link_(nullptr), client_() {}
        ~rcomclient_tests() override = default;
        rcomclient_tests(const rcomclient_tests&) = delete;
        rcomclient_tests& operator=(const rcomclient_tests&) = delete;

        void SetUp() override {
                auto link = std::make_unique<FakeMessageLink>();
                link_ = link.get();
                std::unique_ptr<IMessageLink> base = std::move(link);
                client_ = std::make_unique<RcomClient>(base, 0.1, log_);
        }

        void execute_json(nlohmann::json& result, RPCError& error) {
                nlohmann::json params;
                client_->execute("obj", "method", params, result, error);
        }

        void execute_binary(MemBuffer& result, RPCError& error) {
                nlohmann::json params;
                client_->execute("obj", "method", params, result, error);
        }

        nlohmann::json last_request() {
                return nlohmann::json::parse(link_->sent_.back());
        }
};

TEST_F(rcomclient_tests, requests_carry_increasing_seq)
{
        nlohmann::json result;
        RPCError error;

        link_->push_text(R"({"seq": 1, "result": "a"})");
        execute_json(result, error);
        uint64_t first = last_request()["seq"];

        link_->push_text(R"({"seq": 2, "result": "b"})");
        execute_json(result, error);
        uint64_t second = last_request()["seq"];

        ASSERT_EQ(first, 1u);
        ASSERT_EQ(second, 2u);
        ASSERT_EQ(last_request()["id"], "obj");
}

TEST_F(rcomclient_tests, late_json_reply_is_skipped)
{
        nlohmann::json result;
        RPCError error;

        // First call times out.
        execute_json(result, error);
        ASSERT_EQ(error.code, RPCError::kReceiveTimeout);

        // Its late reply arrives just before the reply to the second call.
        link_->push_text(R"({"seq": 1, "result": "old"})");
        link_->push_text(R"({"seq": 2, "result": "new"})");
        RPCError error2;
        execute_json(result, error2);

        ASSERT_EQ(error2.code, 0);
        ASSERT_EQ(result, "new");
        ASSERT_TRUE(link_->incoming_.empty());
}

TEST_F(rcomclient_tests, late_binary_reply_is_skipped)
{
        MemBuffer result;
        RPCError error;

        // First binary call times out.
        execute_binary(result, error);
        ASSERT_EQ(error.code, RPCError::kReceiveTimeout);

        link_->push_binary("old");
        link_->push_binary("new");
        RPCError error2;
        execute_binary(result, error2);

        ASSERT_EQ(error2.code, 0);
        ASSERT_EQ(result.tostring(), "new");
}

TEST_F(rcomclient_tests, late_binary_reply_is_skipped_by_json_call)
{
        MemBuffer binary_result;
        nlohmann::json result;
        RPCError error;

        execute_binary(binary_result, error);
        ASSERT_EQ(error.code, RPCError::kReceiveTimeout);

        link_->push_binary("old");
        link_->push_text(R"({"seq": 2, "result": "new"})");
        RPCError error2;
        execute_json(result, error2);

        ASSERT_EQ(error2.code, 0);
        ASSERT_EQ(result, "new");
}

TEST_F(rcomclient_tests, json_call_skips_unrelated_binary_message)
{
        nlohmann::json result;
        RPCError error;

        link_->push_binary("broadcast");
        link_->push_text(R"({"seq": 1, "result": "ok"})");
        execute_json(result, error);

        ASSERT_EQ(error.code, 0);
        ASSERT_EQ(result, "ok");
}

TEST_F(rcomclient_tests, reply_without_seq_is_accepted)
{
        // Servers that don't echo seq keep working as before.
        nlohmann::json result;
        RPCError error;

        link_->push_text(R"({"id": "obj", "result": "ok"})");
        execute_json(result, error);

        ASSERT_EQ(error.code, 0);
        ASSERT_EQ(result, "ok");
}

TEST_F(rcomclient_tests, error_reply_with_matching_seq_is_returned)
{
        nlohmann::json result;
        RPCError error;

        link_->push_text(R"({"seq": 1, "error": {"code": -32601, "message": "nope"}})");
        execute_json(result, error);

        ASSERT_EQ(error.code, -32601);
        ASSERT_EQ(error.message, "nope");
}

TEST_F(rcomclient_tests, invalid_json_reply_gives_parse_error)
{
        nlohmann::json result;
        RPCError error;

        link_->push_text("not json");
        execute_json(result, error);

        ASSERT_EQ(error.code, RPCError::kParseError);
}

TEST_F(rcomclient_tests, only_stale_replies_gives_timeout)
{
        nlohmann::json result;
        RPCError error;

        execute_json(result, error);                    // seq 1 times out
        link_->push_text(R"({"seq": 1, "result": "old"})");
        RPCError error2;
        execute_json(result, error2);                   // seq 2

        ASSERT_EQ(error2.code, RPCError::kReceiveTimeout);
}

TEST_F(rcomclient_tests, binary_call_returns_error_from_text_reply)
{
        MemBuffer result;
        RPCError error;

        link_->push_text(R"({"seq": 1, "error": {"code": -32602, "message": "bad params"}})");
        execute_binary(result, error);

        ASSERT_EQ(error.code, RPCError::kInvalidParams);
        ASSERT_EQ(error.message, "bad params");
        ASSERT_EQ(result.size(), 0u);
}

TEST_F(rcomclient_tests, binary_call_treats_text_reply_without_error_as_invalid)
{
        // Older servers sent the text "null" when the handler failed.
        MemBuffer result;
        RPCError error;

        link_->push_text("null");
        execute_binary(result, error);

        ASSERT_EQ(error.code, RPCError::kInvalidResponse);
        ASSERT_EQ(result.size(), 0u);
}

TEST_F(rcomclient_tests, binary_call_returns_binary_data)
{
        MemBuffer result;
        RPCError error;

        link_->push_binary("data");
        execute_binary(result, error);

        ASSERT_EQ(error.code, 0);
        ASSERT_EQ(result.tostring(), "data");
}
