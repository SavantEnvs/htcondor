// Fuzz the submit-description parser: SubmitHash reads the text up to the queue
// statement, then the queue arguments and inline item data are parsed the way
// condor_submit does it.
#include "condor_common.h"
#include "condor_config.h"
#include "submit_utils.h"

#include <cstdint>
#include <string>

static void IgnoreException(const char *, int, const char *) {}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
	_EXCEPT_Reporter = IgnoreException;
	return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t len)
{
	std::string text(reinterpret_cast<const char *>(data), len);

	SubmitHash hash;
	hash.init();
	MACRO_SOURCE source{};
	hash.insert_source("fuzz.sub", source);
	MacroStreamMemoryFile ms(text.c_str(), text.size(), source);

	std::string errmsg;
	char *qline = nullptr;
	int rv = hash.parse_up_to_q_line(ms, errmsg, &qline);
	if (rv != 0 || !qline) return 0;

	const char *qargs = SubmitHash::is_queue_statement(qline);
	if (!qargs) return 0;

	SubmitForeachArgs fea;
	if (hash.parse_q_args(qargs, fea, errmsg) != 0) return 0;
	if (hash.load_inline_q_foreach_items(ms, fea, errmsg) == 0) {
		fea.load_schema(errmsg);
	}
	return 0;
}
