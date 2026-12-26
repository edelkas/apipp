#include "JSONParser.h"

#include "Log.h"

namespace rsblsb {

// -- JSONVariable ------------------------------------------------------------------
JSONVariable::JSONVariable(JSONVariableType_Enum t) : type(t)
{
	value.i = 0;
}

JSONVariable::JSONVariable(const JSONVariable& other) : type(JSON_NULL)
{
	value.i = 0;
	*this = other;
}

JSONVariable::~JSONVariable() {}

// Copies element by element into the existing storage (grown to the
// other's capacity, never shrunk).
JSONVariable& JSONVariable::operator=(const JSONVariable& other)
{
	type = other.type;
	name = other.name;
	value = other.value;
	stringValue = other.stringValue;
	members.growBy = other.members.growBy;
	members.ensureAlloced(other.members.capacity);
	members.count = other.members.count;
	for (int i = 0; i < other.members.count; i++) {
		members.data[i].first = other.members.data[i].first;
		members.data[i].second = other.members.data[i].second;
	}
	elements.growBy = other.elements.growBy;
	elements.ensureAlloced(other.elements.capacity);
	elements.count = other.elements.count;
	for (int i = 0; i < other.elements.count; i++) {
		elements.data[i] = other.elements.data[i];
	}
	return *this;
}

// RECON quirk kept: an object member with an empty name prints as "{" alone.
void JSONVariable::serialize(String& out, int indent, bool element) const
{
	out.indent(indent);
	const char* boolText = value.b ? "true" : "false";
	switch (type) {
	case JSON_INT:
		if (element) {
			out.appendFormat("%d", value.i);
		}
		else {
			out.appendFormat("\"%s\" : %d", name.c_str(), value.i);
		}
		break;
	case JSON_REAL:
		if (element) {
			out.appendFormat("%f", static_cast<double>(value.f));
		}
		else {
			out.appendFormat("\"%s\" : %f", name.c_str(), static_cast<double>(value.f));
		}
		break;
	case JSON_STRING:
		if (element) {
			out.appendFormat("\"%s\"", stringValue.c_str());
		}
		else {
			out.appendFormat("\"%s\" : \"%s\"", name.c_str(), stringValue.c_str());
		}
		break;
	case JSON_BOOL:
		if (element) {
			out.appendFormat("%s", boolText);
		}
		else {
			out.appendFormat("\"%s\" : %s", name.c_str(), boolText);
		}
		break;
	case JSON_ARRAY:
		if (element) {
			out.appendFormat("[\n");
		}
		else {
			out.appendFormat("\"%s\" : [\n", name.c_str());
		}
		break;
	case JSON_OBJECT:
		if (name.getLength() < 1 || element) {
			out.appendFormat("{\n");
		}
		else {
			out.appendFormat("\"%s\" : {\n", name.c_str());
		}
		break;
	case JSON_NULL:
		if (element) {
			out.appendFormat("null");
		}
		else {
			out.appendFormat("\"%s\" : null", name.c_str());
		}
		break;
	default:
		break;
	}
	for (int i = 0; i < members.count; i++) {
		members.data[i].second.serialize(out, indent + 1, false);
		out.append(i == members.count - 1 ? "\n" : ",\n");
	}
	for (int i = 0; i < elements.count; i++) {
		elements.data[i].serialize(out, indent + 1, true);
		out.append(i == elements.count - 1 ? "\n" : ",\n");
	}
	if (type == JSON_ARRAY) {
		out.indent(indent);
		out.append("]");
	}
	else if (type == JSON_OBJECT) {
		out.indent(indent);
		out.append("}");
	}
}

// -- JSONParser --------------------------------------------------------------------
JSONParser::JSONParser() {}

JSONParser::~JSONParser() {}

bool JSONParser::parseText(const char* source, JSONVariable& out)
{
	loadText(source, String(""));
	generateTokens();
	Token token;
	LexerPunctuation_Enum expected = PUNCTUATION_NONE;
	for (;;) {
		if (!getTokenAndAdvance(token)) {
			return true;
		}
		// RECON: after an object, the closing punctuation of its opener
		// starts another parse into `out` (as in the binary).
		LexerPunctuation_Enum close;
		if (token.punctuation == PUNCTUATION_BRACE_OPEN) {
			close = PUNCTUATION_BRACE_CLOSE;
		}
		else if (token.punctuation == PUNCTUATION_BRACKET_OPEN) {
			close = PUNCTUATION_BRACKET_CLOSE;
		}
		else {
			if (expected == PUNCTUATION_NONE || token.punctuation != expected) {
				return false;
			}
			close = PUNCTUATION_NONE;
		}
		if (!parseObjectType(out)) {
			return false;
		}
		out.type = JSON_OBJECT;
		expected = close;
	}
}

// The token after a value: a ',' there is skipped.
void JSONParser::skipComma()
{
	if (tokens.size() != 0 && tokenIndex < tokens.size() &&
		tokens[tokenIndex].punctuation == PUNCTUATION_COMMA) {
		tokenIndex++;
	}
}

bool JSONParser::parseObjectType(JSONVariable& object)
{
	Token token;
	String key;
	bool readingValue = false;
	for (;;) {
		if (!getTokenAndAdvance(token)) {
			return true;
		}
		if (!readingValue) {
			if (token.type != TOKEN_STRING) {
				if (token.punctuation == PUNCTUATION_BRACE_CLOSE) {
					return true;
				}
				__RSBLSB_LOG_ERROR("Unable to parse JSON object, expecting String for name, got: %s", token.text.c_str());
				return false;
			}
			key = token.text;
			bool got = getTokenAndAdvance(token);
			readingValue = true;
			if (got && token.punctuation == PUNCTUATION_COLON) {
				continue;
			}
			__RSBLSB_LOG_ERROR("Unable to parse JSON object, expecting ':' after name, got: %s", token.text.c_str());
			return false;
		}
		Tuple2<String, JSONVariable> member;
		member.first = key;
		if (token.punctuation == PUNCTUATION_BRACE_OPEN) {
			member.second.type = JSON_OBJECT;
			if (!parseObjectType(member.second)) {
				return false;
			}
		}
		else if (token.punctuation == PUNCTUATION_BRACKET_OPEN) {
			member.second.type = JSON_ARRAY;
			if (!parseArrayType(member.second)) {
				return false;
			}
		}
		else if (!parseSimpleType(member.second, token)) {
			return false;
		}
		member.second.name = key; // a member's value knows its name
		object.members.append(member);
		skipComma();
		readingValue = false;
	}
}

bool JSONParser::parseArrayType(JSONVariable& array)
{
	Token token;
	for (;;) {
		if (!getTokenAndAdvance(token)) {
			return true;
		}
		if (token.punctuation == PUNCTUATION_BRACE_OPEN) {
			JSONVariable element(JSON_OBJECT);
			if (!parseObjectType(element)) {
				__RSBLSB_LOG_ERROR("Unable to parse JSON object, expecting '}' at end of object.  Got %s",
					token.text.c_str());
				return false;
			}
			array.elements.append(element);
		}
		else if (token.punctuation == PUNCTUATION_BRACKET_CLOSE) {
			return true;
		}
		else if (token.punctuation == PUNCTUATION_BRACKET_OPEN) {
			// RECON: a nested array that fails is dropped, and parsing goes on.
			JSONVariable element(JSON_ARRAY);
			if (parseArrayType(element)) {
				array.elements.append(element);
			}
		}
		else {
			JSONVariable element;
			if (!parseSimpleType(element, token)) {
				return false;
			}
			array.elements.append(element);
		}
		skipComma();
	}
}

bool JSONParser::parseSimpleType(JSONVariable& variable, const Token& token)
{
	switch (token.type) {
	case TOKEN_NUMBER:
		if (token.numberFormat == TOKEN_NUMBER_REAL) {
			variable.type = JSON_REAL;
			variable.value.f = token.text.asReal();
		}
		else if (token.numberFormat == TOKEN_NUMBER_INTEGER) {
			variable.type = JSON_INT;
			variable.value.i = token.text.asInt();
		}
		else {
			return false;
		}
		return true;
	case TOKEN_STRING:
		variable.type = JSON_STRING;
		variable.stringValue = token.text;
		return true;
	case TOKEN_LITERAL:
		if (!(token.text == "null")) {
			return false;
		}
		variable.type = JSON_NULL;
		return true;
	case TOKEN_BOOL:
		variable.type = JSON_BOOL;
		variable.value.b = token.boolValue;
		return true;
	default:
		return false;
	}
}

} // namespace rsblsb
