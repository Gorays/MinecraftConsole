#pragma once
#include <atomic>
#include <mutex>
#include <memory>
#include "..\Minecraft.World\PacketListener.h"
class MinecraftServer;
class Socket;
class LoginPacket;
class AuthSchemePacket;
class AuthResponsePacket;
class Connection;
class Random;
using namespace std;

class PendingConnection : public PacketListener
{
public:
	enum eAuthState
	{
		eAuth_None = 0,
		eAuth_WaitingResponse,
		eAuth_Verifying,
		eAuth_WaitingAck,
		eAuth_Done
	};

	struct AuthVerifyResult
	{
		std::atomic<bool> ready{false};
		std::atomic<bool> cancelled{false};
		std::mutex        mutex;
		bool              success = false;
		std::string       username;
		std::string       uuid;
		std::string       skinUuid;  // UUID to use for skin key (may differ from uuid for offline auth)
		std::string       skinUrl;
		std::vector<uint8_t> skinData;
		std::string       errorMessage;
	};

private:
	static const int FAKE_LAG = 0;
	static const int MAX_TICKS_BEFORE_LOGIN = 20 * 30;

	//    public static Logger logger = Logger.getLogger("Minecraft");
	static Random *random;

public:
	Connection *connection;
public:
	bool done;
private:
	MinecraftServer *server;
	int _tick;
	wstring name;
	shared_ptr<LoginPacket> acceptedLogin;
	wstring loginKey;

	eAuthState m_authState = eAuth_None;
	std::string m_authServerId;
	std::wstring m_authAssignedUuid;
	std::wstring m_authAssignedUsername;
	std::wstring m_authSkinKey;
	std::vector<uint8_t> m_authSkinData;
	std::shared_ptr<AuthVerifyResult> m_authVerifyResult;

public:
	PendingConnection(MinecraftServer *server, Socket *socket, const wstring& id);
	~PendingConnection();
	void tick();
	void disconnect(DisconnectPacket::eDisconnectReason reason);
	virtual void handlePreLogin(shared_ptr<PreLoginPacket> packet);
	virtual void handleLogin(shared_ptr<LoginPacket> packet);
	virtual void handleAcceptedLogin(shared_ptr<LoginPacket> packet);
	virtual void handleAuthResponse(shared_ptr<AuthResponsePacket> packet);
	virtual void onDisconnect(DisconnectPacket::eDisconnectReason reason, void *reasonObjects);
	virtual void handleGetInfo(shared_ptr<GetInfoPacket> packet);
	virtual void handleKeepAlive(shared_ptr<KeepAlivePacket> packet);
	virtual void onUnhandledPacket(shared_ptr<Packet> packet);
	void send(shared_ptr<Packet> packet);
	wstring getName();
	virtual bool isServerPacketListener();
	virtual bool isDisconnected();

private:
	void sendPreLoginResponse();
	void sendAuthScheme();
};