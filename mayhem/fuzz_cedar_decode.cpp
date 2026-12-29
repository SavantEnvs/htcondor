// Fuzz CEDAR decoding: bytes arrive on a socket as a peer would send them (the 5-byte
// end-of-message/length framing of ReliSock is part of the input), and the receiving side decodes
// ints, strings and a ClassAd the way daemons do (Stream::code / get / getClassAd).
#include "condor_common.h"
#include "condor_config.h"
#include "condor_classad.h"
#include "classad_oldnew.h"
#include "reli_sock.h"

#include <cstdint>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

static void IgnoreException(const char *, int, const char *) {}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
	_EXCEPT_Reporter = IgnoreException;
	return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t len)
{
	int sv[2];
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) return 0;
	// A socket buffer holds the input in one write; larger inputs are not accepted.
	if (len > 65536) { close(sv[0]); close(sv[1]); return -1; }
	if (len && write(sv[1], data, len) != (ssize_t)len) { close(sv[0]); close(sv[1]); return 0; }
	shutdown(sv[1], SHUT_WR); // the reader sees EOF after the input instead of blocking

	{
		ReliSock rs;
		rs.assignDomainSocket(sv[0]);
		rs.timeout(1);
		rs.decode();

		int i = 0;
		rs.code(i);
		std::string s;
		rs.code(s);
		char *cstr = nullptr;
		rs.code(cstr);
		free(cstr);
		long long ll = 0;
		rs.code(ll);
		classad::ClassAd ad;
		getClassAd(&rs, ad);
		rs.end_of_message();
	}
	close(sv[1]);
	return 0;
}
