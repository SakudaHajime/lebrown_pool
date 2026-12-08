#include "net/NetSession.h"

#include <algorithm>
#include <utility>

namespace net {
namespace {

constexpr uint32_t kMagic = 0x4C504C31u;  // "LPL1"
constexpr uint8_t kHello = 1;
constexpr uint8_t kWelcome = 2;
constexpr uint8_t kReject = 3;
constexpr float kConnectTimeout = 5.0f;
constexpr size_t kMaxNickname = 31;
constexpr size_t kMaxRoomName = 63;
constexpr size_t kMaxReason = 120;

// ENet 全局初始化：进程内只做一次。
struct EnetRuntime {
    bool ok = false;
    EnetRuntime() { ok = (enet_initialize() == 0); }
    ~EnetRuntime() {
        if (ok) {
            enet_deinitialize();
        }
    }
};

bool ensureEnet() {
    static EnetRuntime runtime;
    return runtime.ok;
}

}  // namespace

Session::Session() = default;

Session::~Session() {
    disconnect();
}

bool Session::startHost(uint16_t port) {
    disconnect();
    if (!ensureEnet()) {
        mStatus = u8"网络初始化失败";
        mState = State::Failed;
        return false;
    }

    ENetAddress address{};
    address.host = ENET_HOST_ANY;
    address.port = port;
    mHost = enet_host_create(&address, kMaxPlayers, 2, 0, 0);
    if (mHost == nullptr) {
        mStatus = u8"无法监听端口（可能已被占用）";
        mState = State::Failed;
        return false;
    }

    mRole = Role::Host;
    mState = State::Connected;
    mStatus.clear();
    mNotice.clear();
    mElapsed = 0.0f;
    return true;
}

bool Session::startConnect(const std::string& ip, uint16_t port) {
    disconnect();
    if (!ensureEnet()) {
        mStatus = u8"网络初始化失败";
        mState = State::Failed;
        return false;
    }

    mHost = enet_host_create(nullptr, 1, 2, 0, 0);
    if (mHost == nullptr) {
        mStatus = u8"创建网络客户端失败";
        mState = State::Failed;
        return false;
    }

    ENetAddress address{};
    if (enet_address_set_host(&address, ip.c_str()) != 0) {
        enet_host_destroy(mHost);
        mHost = nullptr;
        mStatus = u8"无法解析主机地址";
        mState = State::Failed;
        return false;
    }
    address.port = port;

    mServerPeer = enet_host_connect(mHost, &address, 2, 0);
    if (mServerPeer == nullptr) {
        enet_host_destroy(mHost);
        mHost = nullptr;
        mStatus = u8"无法发起连接";
        mState = State::Failed;
        return false;
    }

    mRole = Role::Guest;
    mState = State::Connecting;
    mStatus.clear();
    mNotice.clear();
    mElapsed = 0.0f;
    return true;
}

void Session::disconnect() {
    if (mHost != nullptr) {
        if (mServerPeer != nullptr) {
            if (mServerPeer->state == ENET_PEER_STATE_CONNECTED) {
                enet_peer_disconnect(mServerPeer, 0);
            } else {
                enet_peer_reset(mServerPeer);
            }
        }
        for (const Guest& guest : mGuests) {
            if (guest.peer != nullptr) {
                enet_peer_disconnect(guest.peer, 0);
            }
        }
        enet_host_flush(mHost);
        enet_host_destroy(mHost);
        mHost = nullptr;
    }

    mServerPeer = nullptr;
    mGuests.clear();
    mGameQueue.clear();
    mRole = Role::None;
    mState = State::Idle;
    mStatus.clear();
    mNotice.clear();
    mElapsed = 0.0f;
}

void Session::setRoomSummary(const std::string& name, int mode, int tolerance) {
    mRoomName = name;
    mRoomMode = mode;
    mRoomTolerance = tolerance;
}

void Session::poll(float dt) {
    if (mHost == nullptr) {
        return;
    }

    ENetEvent event;
    while (mHost != nullptr && enet_host_service(mHost, &event, 0) > 0) {
        switch (event.type) {
            case ENET_EVENT_TYPE_CONNECT:
                handleConnect(event.peer);
                break;
            case ENET_EVENT_TYPE_RECEIVE:
                handleReceive(event.peer, event.packet->data, event.packet->dataLength);
                enet_packet_destroy(event.packet);
                break;
            case ENET_EVENT_TYPE_DISCONNECT:
                handleDisconnect(event.peer);
                break;
            default:
                break;
        }
        // handleDisconnect/fail 可能已经销毁并置空 host（客机断线），
        // 继续用悬空指针调 enet_host_service 会直接崩溃（表现为对端进程一关、本机窗口跟着消失）。
        if (mHost == nullptr) {
            return;
        }
    }

    if (mRole == Role::Guest && mState == State::Connecting) {
        mElapsed += dt;
        if (mElapsed >= kConnectTimeout) {
            fail(u8"连接超时：5 秒内未收到主机响应");
        }
    }
}

void Session::handleConnect(ENetPeer* peer) {
    if (mRole == Role::Host) {
        mGuests.push_back(Guest{peer, std::string()});
        mNotice = u8"有客机接入，正在握手…";
        return;
    }

    if (mRole == Role::Guest && peer == mServerPeer) {
        // 链路建立后立即发送昵称与协议版本。
        BinWriter writer;
        writer.u32(kMagic);
        writer.u8(static_cast<uint8_t>(kProtocolVersion));
        writer.u8(kHello);
        writer.str(mNickname, kMaxNickname);
        sendPayload(peer, std::move(writer.data));
        mStatus = u8"已连接主机，正在握手…";
    }
}

void Session::handleReceive(ENetPeer* peer, const uint8_t* data, size_t length) {
    BinReader reader{data, length};
    uint32_t magic = 0;
    uint8_t version = 0;
    uint8_t type = 0;
    if (!reader.u32(magic) || magic != kMagic || !reader.u8(version) || !reader.u8(type)) {
        return;
    }

    if (version != static_cast<uint8_t>(kProtocolVersion)) {
        if (mRole == Role::Host) {
            BinWriter writer;
            writer.u32(kMagic);
            writer.u8(static_cast<uint8_t>(kProtocolVersion));
            writer.u8(kReject);
            writer.str(u8"协议版本不一致，请使用相同版本的游戏", kMaxReason);
            sendPayload(peer, std::move(writer.data));
            enet_peer_disconnect_later(peer, 0);
        }
        return;
    }

    if (mRole == Role::Host && type == kHello) {
        std::string nickname;
        if (!reader.str(nickname, kMaxNickname)) {
            return;
        }
        if (nickname.empty()) {
            nickname = u8"玩家";
        }
        for (Guest& guest : mGuests) {
            if (guest.peer == peer) {
                guest.nickname = nickname;
                mNotice = nickname + u8" 加入了房间";
                break;
            }
        }

        // 回 Welcome：房间名 + 模式 + 袋口档位，客机据此只读展示。
        BinWriter writer;
        writer.u32(kMagic);
        writer.u8(static_cast<uint8_t>(kProtocolVersion));
        writer.u8(kWelcome);
        writer.u8(static_cast<uint8_t>(std::clamp(mRoomMode, 0, 255)));
        writer.u8(static_cast<uint8_t>(std::clamp(mRoomTolerance, 0, 255)));
        writer.str(mRoomName, kMaxRoomName);
        sendPayload(peer, std::move(writer.data));
        return;
    }

    if (mRole == Role::Guest && type == kWelcome) {
        uint8_t mode = 0;
        uint8_t tolerance = 0;
        std::string roomName;
        if (!reader.u8(mode) || !reader.u8(tolerance) || !reader.str(roomName, kMaxRoomName)) {
            return;
        }
        mHostMode = mode;
        mHostTolerance = tolerance;
        mHostRoomName = roomName.empty() ? u8"主机房间" : roomName;
        mState = State::Connected;
        mStatus.clear();
        mNotice = u8"已加入 " + mHostRoomName;
        return;
    }

    if (mRole == Role::Guest && type == kReject) {
        std::string reason;
        if (!reader.str(reason, kMaxReason)) {
            return;
        }
        fail(reason.empty() ? u8"主机拒绝了加入请求" : reason);
        return;
    }

    // 对局消息：仅接受已握手完成的连接。
    if (type >= kMsgMatchStart) {
        bool trusted = false;
        if (mRole == Role::Host) {
            for (const Guest& guest : mGuests) {
                if (guest.peer == peer && !guest.nickname.empty()) {
                    trusted = true;
                    break;
                }
            }
        } else if (mRole == Role::Guest && peer == mServerPeer && mState == State::Connected) {
            trusted = true;
        }
        if (!trusted) {
            return;
        }
        GameMessage message;
        message.type = type;
        message.payload.assign(data + reader.pos, data + length);
        mGameQueue.push_back(std::move(message));
    }
}

void Session::handleDisconnect(ENetPeer* peer) {
    if (mRole == Role::Host) {
        for (auto it = mGuests.begin(); it != mGuests.end(); ++it) {
            if (it->peer == peer) {
                const std::string who = it->nickname.empty() ? u8"客机" : it->nickname;
                mNotice = who + u8" 离开了房间";
                mGuests.erase(it);
                break;
            }
        }
        return;
    }

    if (mRole == Role::Guest && peer == mServerPeer) {
        mServerPeer = nullptr;
        if (mState == State::Connecting || mState == State::Connected) {
            fail(u8"与主机的连接已断开");
        }
    }
}

void Session::sendGame(uint8_t type, const std::vector<uint8_t>& payload) {
    sendGameInternal(type, payload, true);
}

void Session::sendGameUnreliable(uint8_t type, const std::vector<uint8_t>& payload) {
    sendGameInternal(type, payload, false);
}

void Session::sendGameInternal(uint8_t type, const std::vector<uint8_t>& payload, bool reliable) {
    if (mHost == nullptr || mRole == Role::None) {
        return;
    }
    BinWriter writer;
    writer.u32(kMagic);
    writer.u8(static_cast<uint8_t>(kProtocolVersion));
    writer.u8(type);
    writer.data.insert(writer.data.end(), payload.begin(), payload.end());

    // 不可靠消息走 1 号通道，避免与出杆/结算等关键消息抢同一可靠队列。
    const uint8_t channel = reliable ? 0 : 1;
    if (mRole == Role::Host) {
        for (const Guest& guest : mGuests) {
            if (guest.peer != nullptr && !guest.nickname.empty()) {
                sendPayload(guest.peer, writer.data, reliable, channel);
            }
        }
    } else if (mServerPeer != nullptr && mState == State::Connected) {
        sendPayload(mServerPeer, writer.data, reliable, channel);
    }
}

void Session::sendPayload(ENetPeer* peer, std::vector<uint8_t> payload, bool reliable,
                          uint8_t channel) {
    if (mHost == nullptr || peer == nullptr || payload.empty()) {
        return;
    }
    const enet_uint32 flags = reliable ? ENET_PACKET_FLAG_RELIABLE : ENET_PACKET_FLAG_UNRELIABLE_FRAGMENT;
    ENetPacket* packet = enet_packet_create(payload.data(), payload.size(), flags);
    if (packet == nullptr) {
        return;
    }
    if (enet_peer_send(peer, channel, packet) != 0) {
        enet_packet_destroy(packet);
    }
}

void Session::fail(const std::string& reason) {
    mStatus = reason;
    mNotice = reason;
    mState = State::Failed;
    if (mRole == Role::Guest && mServerPeer != nullptr) {
        enet_peer_reset(mServerPeer);
        mServerPeer = nullptr;
    }
    // 失败路径同样要释放 socket，否则下次连接前会一直占着端口/句柄。
    if (mHost != nullptr) {
        enet_host_destroy(mHost);
        mHost = nullptr;
    }
}

}  // namespace net
