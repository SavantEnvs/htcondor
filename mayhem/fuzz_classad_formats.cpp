// Fuzz the ClassAd readers: the first byte picks the format, the rest is the text.
//   0 new syntax  1 JSON  2 XML  3 old (long, "Attr = expr" per line) syntax
// Each ad that parses is unparsed again in the same and in the other formats.
#include "condor_common.h"
#include "compat_classad.h"
#include "classad/classad_distribution.h"
#include "classad/xmlSource.h"
#include "classad/xmlSink.h"
#include "classad/jsonSource.h"
#include "classad/jsonSink.h"

#include <cstdint>
#include <cstdio>
#include <string>

static void exercise(classad::ClassAd &ad)
{
	std::string out;
	classad::ClassAdUnParser up;
	up.Unparse(out, &ad);
	classad::ClassAdXMLUnParser xml;
	xml.Unparse(out, &ad);
	classad::ClassAdJsonUnParser js;
	js.Unparse(out, &ad);
	for (auto it = ad.begin(); it != ad.end(); ++it) {
		classad::Value v;
		ad.EvaluateAttr(it->first, v);
	}
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t len)
{
	if (len < 1) return -1;
	const int mode = data[0] & 3;
	std::string s(reinterpret_cast<const char *>(data) + 1, len - 1);

	switch (mode) {
	case 0: {
		classad::ClassAdParser parser;
		classad::ClassAd ad;
		if (parser.ParseClassAd(s, ad)) exercise(ad);
		break;
	}
	case 1: {
		classad::ClassAdJsonParser parser;
		classad::ClassAd *ad = parser.ParseClassAd(s);
		if (ad) { exercise(*ad); delete ad; }
		break;
	}
	case 2: {
		classad::ClassAdXMLParser parser;
		classad::ClassAd ad;
		if (parser.ParseClassAd(s, ad)) exercise(ad);
		break;
	}
	default: {
		FILE *fp = fmemopen(const_cast<char *>(s.data()), s.size(), "r");
		if (!fp) return -1;
		CondorClassAdFileParseHelper helper("\n", CondorClassAdFileParseHelper::Parse_long);
		for (int n = 0; n < 8; ++n) {
			ClassAd ad;
			bool eof = false;
			int err = 0;
			int got = InsertFromFile(fp, ad, eof, err, &helper);
			if (got > 0) exercise(ad);
			if (eof || err) break;
		}
		fclose(fp);
		break;
	}
	}
	return 0;
}
