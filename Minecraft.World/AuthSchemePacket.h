#pragma once
#include "Packet.h"
using namespace std;

class AuthSchemePacket : public Packet, public enable_shared_from_this<AuthSchemePacket>
{
public:
	// Schemes: "mojang", "offline"
	vector<wstring> schemes;
	wstring serverId;       // random hex challenge (20 chars), empty if offline-only

	AuthSchemePacket();
	AuthSchemePacket(const vector<wstring>& schemes, const wstring& serverId);

	virtual void read(DataInputStream *dis);
	virtual void write(DataOutputStream *dos);
	virtual void handle(PacketListener *listener);
	virtual int getEstimatedSize();

	static shared_ptr<Packet> create() { return make_shared<AuthSchemePacket>(); }
	virtual int getId() { return 170; }
};
