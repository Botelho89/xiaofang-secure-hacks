/* ---------------------------------------------------------------------------
** ClientLimitRTSPServer.cpp - see include/ClientLimitRTSPServer.h (BUG-012)
** -------------------------------------------------------------------------*/

#include <stdio.h>
#include <arpa/inet.h>
#include "ClientLimitRTSPServer.h"

ClientLimitRTSPServer* ClientLimitRTSPServer::createNew(UsageEnvironment& env, Port ourPort,
                                                        UserAuthenticationDatabase* authDatabase,
                                                        unsigned reclamationTestSeconds,
                                                        unsigned maxStreamingClients)
{
	int ourSocket = setUpOurSocket(env, ourPort);
	if (ourSocket == -1) return NULL;
	return new ClientLimitRTSPServer(env, ourSocket, ourPort, authDatabase,
	                                 reclamationTestSeconds, maxStreamingClients);
}

ClientLimitRTSPServer::ClientLimitRTSPServer(UsageEnvironment& env, int ourSocket, Port ourPort,
                                             UserAuthenticationDatabase* authDatabase,
                                             unsigned reclamationTestSeconds, unsigned maxStreamingClients)
	: RTSPServer(env, ourSocket, ourPort, authDatabase, reclamationTestSeconds),
	  m_maxClients(maxStreamingClients)
{
}

ClientLimitRTSPServer::~ClientLimitRTSPServer()
{
	// RTSPServer::~RTSPServer() runs after this and deletes the sessions; by then
	// m_admitted no longer exists, so make each session forget about it now.
	for (std::set<LimitedClientSession*>::iterator it = m_admitted.begin(); it != m_admitted.end(); ++it) {
		(*it)->detach();
	}
	m_admitted.clear();
}

unsigned ClientLimitRTSPServer::activeStreamingClients() const
{
	unsigned n = 0;
	for (std::set<LimitedClientSession*>::const_iterator it = m_admitted.begin(); it != m_admitted.end(); ++it) {
		if ((*it)->counts()) n++;
	}
	return n;
}

RTSPServer::RTSPClientConnection*
ClientLimitRTSPServer::createNewClientConnection(int clientSocket, struct sockaddr_in clientAddr)
{
	return new LimitedClientConnection(*this, clientSocket, clientAddr);
}

RTSPServer::RTSPClientSession*
ClientLimitRTSPServer::createNewClientSession(u_int32_t sessionId)
{
	return new LimitedClientSession(*this, sessionId);
}

void ClientLimitRTSPServer::releaseLink(LinkState* link)
{
	if (link != NULL && --link->refs == 0) delete link;
}

// ---------------------------------------------------------------------------
// Connection: owns one reference to its LinkState and marks it dead on close.
// ---------------------------------------------------------------------------
ClientLimitRTSPServer::LimitedClientConnection::LimitedClientConnection(ClientLimitRTSPServer& ourServer,
                                                                        int clientSocket,
                                                                        struct sockaddr_in clientAddr)
	: RTSPServer::RTSPClientConnection(ourServer, clientSocket, clientAddr),
	  m_link(new LinkState)
{
	m_link->alive = true;
	m_link->refs = 1;
	m_link->peer = inet_ntoa(clientAddr.sin_addr);
}

ClientLimitRTSPServer::LimitedClientConnection::~LimitedClientConnection()
{
	m_link->alive = false;
	releaseLink(m_link);
}

// ---------------------------------------------------------------------------
// Session: admitted on its first successful SETUP, if a slot is free.
// ---------------------------------------------------------------------------
ClientLimitRTSPServer::LimitedClientSession::LimitedClientSession(ClientLimitRTSPServer& ourServer,
                                                                  u_int32_t sessionId)
	: RTSPServer::RTSPClientSession(ourServer, sessionId),
	  m_server(ourServer),
	  m_link(NULL)
{
}

ClientLimitRTSPServer::LimitedClientSession::~LimitedClientSession()
{
	if (m_link != NULL) {
		std::string peer = m_link->peer;
		m_server.m_admitted.erase(this);
		releaseLink(m_link);
		m_link = NULL;
		fprintf(stderr, "[rtsp] client %s released (%u/%u)\n",
		        peer.c_str(), m_server.activeStreamingClients(), m_server.m_maxClients);
	}
}

void ClientLimitRTSPServer::LimitedClientSession::detach()
{
	releaseLink(m_link);
	m_link = NULL;
}

bool ClientLimitRTSPServer::LimitedClientSession::hasActiveStream() const
{
	for (unsigned i = 0; i < fNumStreamStates; ++i) {
		if (fStreamStates[i].streamToken != NULL) return true;
	}
	return false;
}

void ClientLimitRTSPServer::LimitedClientSession::handleCmd_SETUP(RTSPServer::RTSPClientConnection* ourClientConnection,
                                                                  char const* urlPreSuffix, char const* urlSuffix,
                                                                  char const* fullRequestStr)
{
	LimitedClientConnection* conn = dynamic_cast<LimitedClientConnection*>(ourClientConnection);

	if (m_link == NULL && m_server.m_maxClients > 0
	    && m_server.activeStreamingClients() >= m_server.m_maxClients) {
		fprintf(stderr, "[rtsp] client limit reached (%u/%u): refusing SETUP from %s\n",
		        m_server.activeStreamingClients(), m_server.m_maxClients,
		        conn ? conn->link()->peer.c_str() : "?");
		setRTSPResponse(ourClientConnection, "453 Not Enough Bandwidth");
		return;
	}

	// Authentication (XIAOFANG PATCH BUG-013/BUG-014) already ran in
	// handleRequestBytes() before session creation; stream setup happens in base.
	RTSPServer::RTSPClientSession::handleCmd_SETUP(ourClientConnection, urlPreSuffix, urlSuffix, fullRequestStr);

	if (m_link == NULL && conn != NULL && hasActiveStream()) {
		m_link = conn->link();
		m_link->refs++;
		m_server.m_admitted.insert(this);
		fprintf(stderr, "[rtsp] client %s admitted (%u/%u)\n",
		        m_link->peer.c_str(), m_server.activeStreamingClients(), m_server.m_maxClients);
	}
}
