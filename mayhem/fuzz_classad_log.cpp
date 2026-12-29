// Fuzz the ClassAdLog reader as a FILE-INPUT target: `fuzz_classad_log <job_queue.log>`.
// A corrupt log inside a closed transaction makes the library EXCEPT() (exit 4) by design -- the
// schedd refuses to start on it -- so this cannot be an in-process libFuzzer harness.
// The file is opened read-only through ClassAdLog::InitLogFile (the call the schedd and the
// collector make at start-up) and every loaded ad is walked and unparsed.
#include "condor_common.h"
#include "condor_config.h"
#include "classad_log.h"

#include <cstdio>
#include <string>
#include <unistd.h>

static void ReportException(const char *file, int line, const char *msg)
{
	fprintf(stderr, "EXCEPT %s:%d %s\n", file, line, msg);
}

int main(int argc, char **argv)
{
	if (argc < 2) {
		fprintf(stderr, "usage: %s <job_queue.log>\n", argv[0]);
		return 2;
	}
	_EXCEPT_Reporter = ReportException;

	// ClassAdLog opens its file O_RDWR|O_CREAT, so work on a private writable copy of the input.
	const char *tmp = getenv("TMPDIR");
	std::string path = std::string(tmp && *tmp ? tmp : "/tmp") + "/classad_log_XXXXXX";
	int fd = mkstemp(&path[0]);
	if (fd < 0) return 2;
	FILE *in = fopen(argv[1], "rb");
	if (!in) return 2;
	char buf[65536];
	size_t n;
	while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
		if (write(fd, buf, n) != (ssize_t)n) return 2;
	}
	fclose(in);
	close(fd);

	ClassAdLog<std::string, ClassAd *> log;
	// negative max_historical_logs: open read-only, never rotate or rewrite the log.
	bool ok = log.InitLogFile(path.c_str(), -1);
	if (!ok) { unlink(path.c_str()); return 1; }

	int nads = 0;
	ClassAd *ad = nullptr;
	std::string key;
	log.table.startIterations();
	while (log.table.iterate(key, ad)) {
		if (!ad) continue;
		std::string out;
		classad::ClassAdUnParser up;
		up.Unparse(out, ad);
		nads++;
	}
	unlink(path.c_str());
	printf("ads=%d\n", nads);
	return 0;
}
