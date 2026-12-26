#pragma once

#include "../NppVersion.h"

#include <cstddef>

#include "Lexer.h"
#include "List.h"
#include "String.h"
#include "Tuple.h"

// rsblsb's JSON reader (the server's answers, resource files). Layouts from
// the copy, destructor and parser in libnpp.so (docs/lexer.md).
namespace rsblsb {

// RECON: names; ARRAY (4) from the parser's nested-array sites.
enum JSONVariableType_Enum {
	JSON_INT = 0,
	JSON_REAL = 1,
	JSON_STRING = 2,
	JSON_BOOL = 3,
	JSON_ARRAY = 4,
	JSON_OBJECT = 5,
	JSON_NULL = 6,
};

class JSONVariable {
public:
	// RECON: the parser's inlined constructions set the type and a zero
	// value; what `new JSONVariable[]` in the list growth leaves is unverified.
	explicit JSONVariable(JSONVariableType_Enum type = JSON_NULL);
	JSONVariable(const JSONVariable& other);            // 0x04b099e0
	~JSONVariable();                                     // 0x04903690
	JSONVariable& operator=(const JSONVariable& other); // 0x04b09cd0

	// Appends the variable as indented JSON text; `element` (an array's
	// element) leaves the name out. Members print `"name" : value`.
	void serialize(String& out, int indent, bool element) const; // 0x04b470f0

	// The first member called `name`, or NULL_JSON_VAR. RECON: names; always
	// inlined (a loop over the members comparing names).
	const JSONVariable& getMember(const String& name) const;
	bool hasMember(const String& name) const;

	JSONVariableType_Enum type; // +0x00
	String name;                // +0x08 an object member's name (empty elsewhere)
	union {
		int i;
		float f;
		bool b;
	} value;                    // +0x48
	String stringValue;         // +0x50
	List<JSONVariable> elements;                    // +0x90 an array's
	List<Tuple2<String, JSONVariable> > members;    // +0xa8 an object's, in text order
};
NPP_LAYOUT_ASSERT(offsetof(JSONVariable, value) == 0x48, "JSONVariable layout");
NPP_LAYOUT_ASSERT(offsetof(JSONVariable, elements) == 0x90, "JSONVariable layout");
NPP_LAYOUT_ASSERT(offsetof(JSONVariable, members) == 0xa8, "JSONVariable layout");
NPP_LAYOUT_ASSERT(sizeof(JSONVariable) == 0xc0, "JSONVariable size");

// What getMember gives for a missing member: a null. A static in the header,
// as in the binary (_ZN6rsblsbL13NULL_JSON_VARE, one per file).
static const JSONVariable NULL_JSON_VAR;

inline bool JSONVariable::hasMember(const String& memberName) const
{
	for (int i = 0; i < members.count; i++) {
		if (members.data[i].first == memberName) {
			return true;
		}
	}
	return false;
}

inline const JSONVariable& JSONVariable::getMember(const String& memberName) const
{
	for (int i = 0; i < members.count; i++) {
		if (members.data[i].first == memberName) {
			return members.data[i].second;
		}
	}
	return NULL_JSON_VAR;
}

// A Lexer that builds JSONVariables. Lenient: separators are optional,
// running out of tokens ends every open object and array successfully.
class JSONParser : public Lexer {
public:
	JSONParser();  // 0x04b083d0
	~JSONParser(); // 0x04b083e0

	// Parses `text` (not copied) into `out`. Objects only at the top: a
	// '[' is parsed as an object too.
	bool parseText(const char* text, JSONVariable& out); // 0x04b08460
	// After the '{': name / value pairs up to the '}'.
	bool parseObjectType(JSONVariable& object); // 0x04b08580
	// After the '[': values up to the ']'.
	bool parseArrayType(JSONVariable& array); // 0x04b09310
	// A number (integer or real), string, bool or null.
	bool parseSimpleType(JSONVariable& variable, const Token& token); // 0x04b09910

private:
	void skipComma();
};

} // namespace rsblsb
