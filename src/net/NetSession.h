#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <enet/enet.h>

namespace net {

// 默认联机端口（计划 §9：ENet UDP 27015）。
inline constexpr uint16_t kDefaultPort = 27015;
// 握手协议版本：主机与客机不一致时拒绝加入。
// v2：握手之外新增对局消息（开局、出杆、球位快照、母球摆放、下一局）。
// v5：出杆消息带叫球/叫袋；开局消息带三犯开关；观战杆姿走不可靠通道。
// v6：开局消息带球体参数（新旧 / 光泽 / 碰撞吸能）。
// v7：开局/下一局消息带摆球随机种子。
// v8：新增 kMsgRerack（房主重新摆球，带种子与开球方）。
// v9：新增 kMsgCueDraft（摆球时同步对手正在移动的母球位置）。
// v10：状态快照带斯诺克单杆数据（break 分 / 本局犯规数 / 本次连杆落袋序列）。
// v11：新增 kMsgBroadcast（单杆播报同步给对方）。
inline constexpr int kProtocolVersion = 11;
inline constexpr size_t kMaxPlayers = 8;

// ---- 对局消息类型（与握手包共用 magic + version 头） ----
enum GameMsgType : uint8_t {
    kMsgMatchStart = 10,  // 主机 -> 客机：房间完整参数 + 开局
    kMsgShot = 11,        // 出杆：客机 -> 主机 请求；主机 -> 客机 生效回放
    kMsgState = 12,       // 主机 -> 客机：权威球位/比分/轮次快照
    kMsgCueBall = 13,     // 客机 -> 主机：母球摆放位置
    kMsgNextFrame = 14,   // 主机 -> 客机：进入下一局
    kMsgNominate = 15,    // 客机 -> 主机：斯诺克指定彩球
    kMsgCuePose = 16,     // 双方 -> 对方：观战用球杆姿态
    kMsgRerack = 17,      // 主机 -> 客机：重新摆球（带随机种子与开球方）
    kMsgCueDraft = 18,    // 双方 -> 对方：摆球时正在移动的母球位置（观战/摆球界面预览）
    kMsgBroadcast = 19,   // 双方 -> 对方：触发单杆播报（双方同时看到大幅板）
};

// 小端序列化 / 反序列化（两端均为本工程，不涉及跨平台字节序）。
struct BinWriter {
    std::vector<uint8_t> data;

    void u8(uint8_t value) { data.push_back(value); }
    void u16(uint16_t value) {
        u8(static_cast<uint8_t>(value & 0xFFu));
        u8(static_cast<uint8_t>((value >> 8) & 0xFFu));
    }
    void i16(int16_t value) { u16(static_cast<uint16_t>(value)); }
    void u32(uint32_t value) {
        u16(static_cast<uint16_t>(value & 0xFFFFu));
        u16(static_cast<uint16_t>((value >> 16) & 0xFFFFu));
    }
    void f32(float value) {
        uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        u32(bits);
    }
    void boolean(bool value) { u8(value ? 1 : 0); }
    void str(const std::string& text, size_t maxLen) {
        const size_t n = std::min(text.size(), maxLen);
        u8(static_cast<uint8_t>(n));
        data.insert(data.end(), text.begin(),
                    text.begin() + static_cast<std::ptrdiff_t>(n));
    }
};

struct BinReader {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;

    BinReader() = default;
    BinReader(const uint8_t* bytes, size_t length) : data(bytes), size(length) {}
    explicit BinReader(const std::vector<uint8_t>& bytes)
        : data(bytes.data()), size(bytes.size()) {}

    bool u8(uint8_t& value) {
        if (pos + 1 > size) {
            return false;
        }
        value = data[pos++];
        return true;
    }
    bool u16(uint16_t& value) {
        if (pos + 2 > size) {
            return false;
        }
        value = static_cast<uint16_t>(data[pos]) |
                static_cast<uint16_t>(static_cast<uint16_t>(data[pos + 1]) << 8);
        pos += 2;
        return true;
    }
    bool i16(int16_t& value) {
        uint16_t raw = 0;
        if (!u16(raw)) {
            return false;
        }
        value = static_cast<int16_t>(raw);
        return true;
    }
    bool u32(uint32_t& value) {
        if (pos + 4 > size) {
            return false;
        }
        value = static_cast<uint32_t>(data[pos]) |
                (static_cast<uint32_t>(data[pos + 1]) << 8) |
                (static_cast<uint32_t>(data[pos + 2]) << 16) |
                (static_cast<uint32_t>(data[pos + 3]) << 24);
        pos += 4;
        return true;
    }
    bool f32(float& value) {
        uint32_t bits = 0;
        if (!u32(bits)) {
            return false;
        }
        std::memcpy(&value, &bits, sizeof(value));
        return true;
    }
    bool boolean(bool& value) {
        uint8_t raw = 0;
        if (!u8(raw)) {
            return false;
        }
        value = (raw != 0);
        return true;
    }
    bool str(std::string& text, size_t maxLen) {
        uint8_t len = 0;
        if (!u8(len)) {
            return false;
        }
        if (pos + len > size) {
            return false;
        }
        const size_t n = std::min<size_t>(len, maxLen);
        text.assign(reinterpret_cast<const char*>(data + pos), n);
        pos += len;
        return true;
    }
    bool remaining() const { return pos < size; }
};

struct GameMessage {
    uint8_t type = 0;
    std::vector<uint8_t> payload;
};

// 极简 ENet 会话：主机监听端口等待客机；客机通过 IP:端口 直连。
// 握手包携带昵称与协议版本，主机校验后回 Welcome（含房间模式）或 Reject。
// 对局消息走 sendGame/takeGameMessages：主机广播给全部客机，客机发给主机。
class Session {
public:
    enum class Role { None, Host, Guest };
    enum class State { Idle, Connecting, Connected, Failed };

    Session();
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // 主机：监听指定端口，最多 kMaxPlayers 个客机。
    bool startHost(uint16_t port);
    // 客机：解析 IP/主机名并发起连接，返回是否成功进入 Connecting。
    bool startConnect(const std::string& ip, uint16_t port);
    // 断开并释放 ENet 主机（可重复调用）。
    void disconnect();

    // 每帧调用：处理 ENet 事件与连接超时。
    void poll(float dt);

    void setNickname(const std::string& nickname) { mNickname = nickname; }
    // 主机端：登记房间摘要，客机加入时随 Welcome 下发。
    void setRoomSummary(const std::string& name, int mode, int tolerance);

    Role role() const { return mRole; }
    State state() const { return mState; }
    const std::string& status() const { return mStatus; }
    const std::string& nickname() const { return mNickname; }

    struct Guest {
        ENetPeer* peer = nullptr;
        std::string nickname;  // 握手完成前为空
    };

    // 主机端：当前客机列表。
    const std::vector<Guest>& guests() const { return mGuests; }
    // 主机端：取走最近一次加入/离开的播报。
    std::string takeNotice() {
        std::string notice = mNotice;
        mNotice.clear();
        return notice;
    }

    // 客机端：主机下发的房间摘要。
    const std::string& hostRoomName() const { return mHostRoomName; }
    int hostMode() const { return mHostMode; }
    int hostTolerance() const { return mHostTolerance; }

    // 发送一条对局消息：主机广播给所有已握手客机，客机发给主机。
    void sendGame(uint8_t type, const std::vector<uint8_t>& payload);
    // 不可靠通道（观战杆姿等高频、可丢弃的消息）：丢失不重传，不阻塞可靠消息。
    void sendGameUnreliable(uint8_t type, const std::vector<uint8_t>& payload);
    // 取走本帧收到的对局消息（主机：来自各客机；客机：来自主机）。
    std::vector<GameMessage> takeGameMessages() {
        std::vector<GameMessage> messages;
        messages.swap(mGameQueue);
        return messages;
    }

private:
    void handleConnect(ENetPeer* peer);
    void handleReceive(ENetPeer* peer, const uint8_t* data, size_t length);
    void handleDisconnect(ENetPeer* peer);
    void sendPayload(ENetPeer* peer, std::vector<uint8_t> payload, bool reliable = true,
                     uint8_t channel = 0);
    void sendGameInternal(uint8_t type, const std::vector<uint8_t>& payload, bool reliable);
    void fail(const std::string& reason);

    ENetHost* mHost = nullptr;
    ENetPeer* mServerPeer = nullptr;
    Role mRole = Role::None;
    State mState = State::Idle;
    std::string mNickname = u8"玩家";
    std::string mStatus;
    std::string mNotice;
    std::vector<Guest> mGuests;
    std::vector<GameMessage> mGameQueue;
    float mElapsed = 0.0f;

    std::string mRoomName = u8"我的球房";
    int mRoomMode = 0;
    int mRoomTolerance = 0;

    std::string mHostRoomName;
    int mHostMode = 0;
    int mHostTolerance = 0;
};

}  // namespace net
