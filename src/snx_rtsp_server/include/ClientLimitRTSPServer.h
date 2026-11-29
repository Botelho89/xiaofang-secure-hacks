/* ---------------------------------------------------------------------------
** ClientLimitRTSPServer.h
**
** RTSPServer that admits at most N simultaneous streaming clients (BUG-012).
**
** The camera can upload about 7.5 Mbit/s over Wi-Fi and its CPU is saturated
** by 3 x 1080p clients. Rather than letting every client degrade (and LIVE555
** stall or drop them), extra clients are refused with
** "453 Not Enough Bandwidth" at SETUP time.
**
** A client counts against the limit from its first successful SETUP until
** its RTSP connection closes or its session is torn down / reclaimed,
** whichever comes first. Counting the connection, not only the session, frees
** the slot as soon as a client disconnects, instead of keeping it for the 65 s
** liveness timeout, so a reconnecting NVR is not locked out.
** -------------------------------------------------------------------------*/

#ifndef CLIENT_LIMIT_RTSP_SERVER_H
#define CLIENT_LIMIT_RTSP_SERVER_H

#include <set>
#include <string>
#include "RTSPServer.hh"

class ClientLimitRTSPServer : public RTSPServer
{
public:
	static ClientLimitRTSPServer* createNew(UsageEnvironment& env, Port ourPort,
	                                        UserAuthenticationDatabase* authDatabase,
	                                        unsigned reclamationTestSeconds,
	                                        unsigned maxStreamingClients);

	// Number of admitted clients whose RTSP connection is still open.
	unsigned activeStreamingClients() const;
	unsigned maxStreamingClients() const { return m_maxClients; }

	// Shared between a connection and the sessions admitted through it, so a
	// session can tell whether its connection is still alive after the
	// connection object has been deleted. Reference counted.
	struct LinkState {
		bool alive;
		unsigned refs;
		std::string peer;
	};

protected:
	ClientLimitRTSPServer(UsageEnvironment& env, int ourSocket, Port ourPort,
	                      UserAuthenticationDatabase* authDatabase,
	                      unsigned reclamationTestSeconds, unsigned maxStreamingClients);
	// Detaches every admitted session before m_admitted is destroyed:
	// ~RTSPServer() deletes the client sessions AFTER this subclass part is gone.
	virtual ~ClientLimitRTSPServer();

	virtual RTSPClientConnection* createNewClientConnection(int clientSocket, struct sockaddr_in clientAddr);
	virtual RTSPClientSession* createNewClientSession(u_int32_t sessionId);

	class LimitedClientConnection : public RTSPServer::RTSPClientConnection {
	public:
		LimitedClientConnection(ClientLimitRTSPServer& ourServer, int clientSocket, struct sockaddr_in clientAddr);
		virtual ~LimitedClientConnection();
		LinkState* link() { return m_link; }
	private:
		LinkState* m_link;
	};

	class LimitedClientSession : public RTSPServer::RTSPClientSession {
	public:
		LimitedClientSession(ClientLimitRTSPServer& ourServer, u_int32_t sessionId);
		virtual ~LimitedClientSession();
		bool counts() const { return m_link != NULL && m_link->alive; }
		void detach(); // forget the server-side bookkeeping (server shutdown)
	protected:
		virtual void handleCmd_SETUP(RTSPServer::RTSPClientConnection* ourClientConnection,
		                             char const* urlPreSuffix, char const* urlSuffix, char const* fullRequestStr);
	private:
		bool hasActiveStream() const;
		ClientLimitRTSPServer& m_server;
		LinkState* m_link; // non-NULL once admitted
	};

	static void releaseLink(LinkState* link);

	// C++98: nested classes need explicit access to our private members.
	friend class LimitedClientConnection;
	friend class LimitedClientSession;

private:
	unsigned m_maxClients;
	std::set<LimitedClientSession*> m_admitted;
};

#endif
