#ifndef NETWORK_ANCHOR_CHATLOG_H
#define NETWORK_ANCHOR_CHATLOG_H
#ifdef __cplusplus

#include <deque>
#include <string>
#include <cstdint>
#include <chrono>
#include <vector>

// A highlighted range of ChatEntry::message (an @mention), in bytes
struct ChatHighlight {
    uint32_t start;
    uint32_t length;
};

struct ChatEntry {
    uint32_t clientId;
    std::string senderName;
    float colorR;
    float colorG;
    float colorB;
    std::string message;
    bool isSystem;
    std::chrono::system_clock::time_point timestamp;

    // Dice rolls (/roll, /dice)
    bool isDiceRoll = false;
    uint32_t diceMax = 0;
    uint32_t diceRoll = 0;

    // @mentions
    std::vector<ChatHighlight> highlights;
    bool mentionsMe = false;
};

class ChatLog {
  public:
    static constexpr size_t MAX_HISTORY = 2000;

    static void AddMessage(uint32_t clientId, const std::string& senderName, float r, float g, float b,
                            const std::string& message, const std::vector<ChatHighlight>& highlights = {},
                            bool mentionsMe = false);
    static void AddSystemMessage(const std::string& message);
    static void AddDiceRoll(uint32_t clientId, const std::string& senderName, float r, float g, float b,
                            uint32_t diceMax, uint32_t diceRoll);
    static const std::deque<ChatEntry>& GetMessages();
    static void Clear();

    // Finds "@Name" mentions of any of `names` (case-insensitive; the longest matching name wins, so names with
    // spaces work). Sets mentionsOwnName if one of them is `ownName`.
    static std::vector<ChatHighlight> FindMentions(const std::string& message, const std::vector<std::string>& names,
                                                   const std::string& ownName, bool& mentionsOwnName);

  private:
    static void Push(ChatEntry&& entry);

    static std::deque<ChatEntry> messages;
};

#endif
#endif
