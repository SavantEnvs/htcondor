// Fuzz the CCB broker's request handler (CCBServer::HandleRequest, the CCB_REQUEST command): bytes
// arrive on a connection from a client as CEDAR frames, the handler decodes the request ClassAd and
// validates it. HandleRequest is a DaemonCore command handler (private), which daemon_core
// dispatches after reading the command int; here it is called directly on a socket carrying the
// input, with a CCBServer set up as a ccb broker does (InitAndReconfig).
// State kept across inputs, on purpose: the CCBServer object. No target daemon is ever registered
// (HandleRegistration is not called), so its tables stay empty and each input's result depends only
// on that input.
#include "condor_common.h"
#include "condor_config.h"
#include "condor_daemon_core.h"
#include "reli_sock.h"

#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include <sys/socket.h>
#include <unistd.h>

// HandleRequest is private; the header is otherwise included as is.
#define private public
#include "ccb_server.h"
#undef private

static CCBServer *g_server = nullptr;

static void IgnoreException(const char *, int, const char *) {}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
	_EXCEPT_Reporter = IgnoreException;
	daemonCore = new DaemonCore();
	// The broker keeps a reconnect file; without SPOOL configured, name it explicitly.
	const char *tmp = getenv("TMPDIR");
	std::string f = std::string(tmp && *tmp ? tmp : "/tmp") + "/fuzz_ccb." + std::to_string(getpid()) + ".ccb_reconnect";
	param_insert("CCB_RECONNECT_FILE", f.c_str());
	g_server = new CCBServer();
	g_server->InitAndReconfig();
	return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t len)
{
	// One socket-buffer write; the reader sees EOF after the input instead of blocking.
	if (len > 65536) return -1;
	int sv[2];
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) return 0;
	if (len && write(sv[1], data, len) != (ssize_t)len) { close(sv[0]); close(sv[1]); return 0; }
	shutdown(sv[1], SHUT_WR);

	ReliSock *rs = new ReliSock();
	rs->assignDomainSocket(sv[0]);
	g_server->HandleRequest(CCB_REQUEST, rs);
	delete rs;
	close(sv[1]);
	return 0;
}
