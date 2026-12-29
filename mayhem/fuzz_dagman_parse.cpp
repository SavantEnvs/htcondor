// Fuzz the DAGMan .dag parser as a FILE-INPUT target: `fuzz_dagman_parse <file.dag>`.
// DagProcessor::process is the entry condor_dagman calls on the DAG file; the file is also
// where condor_submit_dag reads it. A parse failure EXCEPT()s/exits in places, hence a file target.
#include "condor_common.h"
#include "condor_config.h"
#include "dagman_main.h"
#include "dag.h"
#include "parse.h"
#include "debug.h"
#include "condor_daemon_core.h"

#include <cstdio>
#include <string>

DagmanUtils dagmanUtils(DEBUG_MSG_STREAM::DEBUG_LOG);
strict_level_t Dagman::_strict = DAG_STRICT_1;
void main_shutdown_rescue(int, DagStatus, bool) { _exit(1); }
void main_shutdown_graceful(void) { _exit(1); }
void main_shutdown_logerror(void) { _exit(1); }
void print_status(bool) {}

int main(int argc, char **argv)
{
	if (argc < 2) { fprintf(stderr, "usage: %s <file.dag>\n", argv[0]); return 2; }
	// condor_dagman runs inside DaemonCore; Dag's ScriptQ registers a reaper with it.
	daemonCore = new DaemonCore();
	Dagman dm;
	std::string file = argv[1];
	dm.options.addDAGFile(file);
	Dag dag(dm);
	DagProcessor proc(dm);
	bool ok = proc.process(dm, dag, file);
	printf("parse=%d nodes=%d\n", ok, dag.NumNodes(true));
	return ok ? 0 : 1;
}
