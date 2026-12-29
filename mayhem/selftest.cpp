// Known-answer tests for the parsers the fuzz targets cover. Built with the project's normal
// flags (no sanitizers) by mayhem/build.sh; mayhem/test.sh runs it and reads its "RESULT" line.
#include "condor_common.h"
#include "condor_config.h"
#include "compat_classad.h"
#include "submit_utils.h"
#include "classad/classad_distribution.h"
#include "classad/xmlSource.h"
#include "classad/xmlSink.h"
#include "classad/jsonSource.h"
#include "classad/jsonSink.h"

#include <cstdio>
#include <string>

static int g_pass = 0, g_fail = 0;
#define CHECK(name, cond) do { if (cond) { ++g_pass; printf("PASS %s\n", name); } \
	else { ++g_fail; printf("FAIL %s\n", name); } } while (0)

static void IgnoreException(const char *, int, const char *) {}

static std::string expand(const char *text, const char *name)
{
	MACRO_SET set;
	set.initialize(CONFIG_OPT_NO_INCLUDE_FILE);
	MACRO_EVAL_CONTEXT ctx;
	ctx.init("TOOL", 0);
	MACRO_SOURCE source{};
	insert_source("selftest", set, source);
	MacroStreamMemoryFile ms(text, strlen(text), source);
	std::string err;
	Parse_macros(ms, 0, set, CONFIG_OPT_NO_INCLUDE_FILE, &ctx, err, nullptr, nullptr);
	const char *v = lookup_macro(name, set, ctx);
	if (!v) return "<undef>";
	char *e = expand_macro(v, set, ctx);
	std::string r = e ? e : "<null>";
	free(e);
	return r;
}

int main()
{
	_EXCEPT_Reporter = IgnoreException;

	// ClassAd, new syntax
	{
		classad::ClassAdParser p;
		classad::ClassAd ad;
		bool ok = p.ParseClassAd("[ a = 1 + 2; b = strcat(\"x\", \"y\"); c = a * 7 ]", ad);
		CHECK("classad parse", ok);
		int a = 0, c = 0; std::string b;
		CHECK("classad a==3", ad.EvaluateAttrInt("a", a) && a == 3);
		CHECK("classad b==xy", ad.EvaluateAttrString("b", b) && b == "xy");
		CHECK("classad c==21", ad.EvaluateAttrInt("c", c) && c == 21);

		std::string json;
		classad::ClassAdJsonUnParser ju;
		ju.Unparse(json, &ad);
		classad::ClassAdJsonParser jp;
		classad::ClassAd *back = jp.ParseClassAd(json);
		int a2 = 0;
		CHECK("json roundtrip", back && back->EvaluateAttrInt("c", a2) && a2 == 21);
		delete back;

		std::string xml;
		classad::ClassAdXMLUnParser xu;
		xu.Unparse(xml, &ad);
		classad::ClassAdXMLParser xp;
		classad::ClassAd xad;
		int x2 = 0;
		CHECK("xml roundtrip", xp.ParseClassAd(xml, xad) && xad.EvaluateAttrInt("c", x2) && x2 == 21);
	}
	// ClassAd, old syntax
	{
		const char text[] = "Foo = 40 + 2\nBar = \"hello\"\n";
		FILE *fp = fmemopen((void *)text, sizeof(text) - 1, "r");
		CondorClassAdFileParseHelper helper("\n", CondorClassAdFileParseHelper::Parse_long);
		ClassAd ad; bool eof = false; int err = 0;
		int got = InsertFromFile(fp, ad, eof, err, &helper);
		fclose(fp);
		int foo = 0; std::string bar;
		CHECK("old-syntax attrs", got == 2);
		CHECK("old-syntax Foo==42", ad.EvaluateAttrInt("Foo", foo) && foo == 42);
		CHECK("old-syntax Bar", ad.EvaluateAttrString("Bar", bar) && bar == "hello");
	}
	// config macro expansion
	CHECK("config $() expand", expand("FOO = bar\nBAZ = $(FOO)_x\n", "BAZ") == "bar_x");
	CHECK("config default $(X:dflt)", expand("BAZ = $(NOPE:fallback)\n", "BAZ") == "fallback");
	CHECK("config $Fn", expand("P = /a/b/c.txt\nQ = $Fn(P)\n", "Q") == "c");
	CHECK("config $Fnx", expand("P = /a/b/c.txt\nQ = $Fnx(P)\n", "Q") == "c.txt");
	CHECK("config $INT", expand("N = 7\nQ = $INT(N,%03d)\n", "Q") == "007");
	// submit file
	{
		SubmitHash hash;
		hash.init();
		MACRO_SOURCE source{};
		hash.insert_source("t.sub", source);
		const char text[] = "executable = /bin/true\nqueue 3\n";
		MacroStreamMemoryFile ms(text, sizeof(text) - 1, source);
		std::string err; char *qline = nullptr;
		int rv = hash.parse_up_to_q_line(ms, err, &qline);
		CHECK("submit q line found", rv == 0 && qline);
		const char *qa = qline ? SubmitHash::is_queue_statement(qline) : nullptr;
		SubmitForeachArgs fea;
		CHECK("submit queue 3", qa && hash.parse_q_args(qa, fea, err) == 0 && fea.queue_num == 3);
	}
	{
		SubmitHash hash;
		hash.init();
		MACRO_SOURCE source{};
		hash.insert_source("t.sub", source);
		const char text[] = "queue x in (a b c d)\n";
		MacroStreamMemoryFile ms(text, sizeof(text) - 1, source);
		std::string err; char *qline = nullptr;
		hash.parse_up_to_q_line(ms, err, &qline);
		const char *qa = qline ? SubmitHash::is_queue_statement(qline) : nullptr;
		SubmitForeachArgs fea;
		bool ok = qa && hash.parse_q_args(qa, fea, err) == 0 && hash.load_inline_q_foreach_items(ms, fea, err) == 0;
		CHECK("submit foreach items", ok && fea.item_len() == 4);
	}

	printf("RESULT passed=%d failed=%d\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
