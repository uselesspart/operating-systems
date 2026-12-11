#include "check.hpp"
#include "protocol.h"

#include <cstring>
#include <string>

int main() {
    Message message =
        makeMessage(MessageType::General, 1234, kClientId, kEveryoneId, 7, "привет");
    CHECK(message.type == MessageType::General);
    CHECK_EQ(message.senderPid, 1234);
    CHECK_EQ(message.senderId, kClientId);
    CHECK_EQ(message.recipientId, kEveryoneId);
    CHECK_EQ(message.sequence, 7u);
    CHECK_EQ(std::string(message.text), std::string("привет"));
    CHECK(validMessage(message));
    CHECK_EQ(std::string(messageTypeName(MessageType::General)), std::string("general"));
    CHECK(formatMessage(message).find("привет") != std::string::npos);
    CHECK(formatMessage(message).find("клиент") != std::string::npos);
    CHECK(formatMessage(message).find("общее") != std::string::npos);

    Message privateMessage =
        makeMessage(MessageType::Private, 1, kHostId, kClientId, 8, "секрет");
    CHECK(validMessage(privateMessage));
    CHECK(formatMessage(privateMessage).find("лично") != std::string::npos);
    CHECK(formatMessage(privateMessage).find("хост") != std::string::npos);

    std::string longText(700, 'x');
    Message truncated =
        makeMessage(MessageType::Private, 2, kClientId, kHostId, 9, longText);
    CHECK_EQ(std::strlen(truncated.text), kMessageTextSize - 1);
    CHECK(validMessage(truncated));

    Message empty =
        makeMessage(MessageType::General, 1, kHostId, kEveryoneId, 1, "");
    CHECK(!validMessage(empty));

    Message join = makeMessage(MessageType::Join, 42, kClientId, kHostId, 1, "");
    CHECK(validMessage(join));
    CHECK_EQ(std::string(messageTypeName(MessageType::Join)), std::string("join"));

    Message leave = makeMessage(MessageType::Leave, 42, kClientId, kHostId, 2, "");
    CHECK(validMessage(leave));

    Message invalid = message;
    invalid.type = static_cast<MessageType>(99);
    CHECK(!validMessage(invalid));

    Message badSender = message;
    badSender.senderId = 7;
    CHECK(!validMessage(badSender));

    return finishTests();
}
