#pragma once
#include <cstdint>

constexpr std::uint32_t kProtocolMagic = 0x574f4c46U;
enum class MessageType : std::uint32_t { Hello = 1, Round = 2, Roll = 3, Status = 4, Stop = 5 };
struct Message {
    std::uint32_t magic{kProtocolMagic};
    MessageType type{MessageType::Hello};
    std::int32_t client_id{0};
    std::int32_t round{0};
    std::int32_t value{0};
    std::int32_t alive{1};
    std::int32_t process_id{0};
};
