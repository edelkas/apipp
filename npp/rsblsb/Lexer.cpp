#include "Lexer.h"

#include "Log.h"

namespace rsblsb {

namespace {
struct Punctuation {
	const char* text;
	unsigned int length;
	LexerPunctuation_Enum id;
};

// Rizin 0x04cc0d50. Entries 13 and 15 are as in the binary (see the enum).
const Punctuation PUNCTUATION_TABLE[PUNCTUATION_COUNT] = {
	{"<<=", 3, PUNCTUATION_SHIFT_LEFT_ASSIGN}, {">>=", 3, PUNCTUATION_SHIFT_RIGHT_ASSIGN},
	{"^^=", 3, PUNCTUATION_XOR_XOR_ASSIGN}, {"&&", 2, PUNCTUATION_LOGICAL_AND}, {"||", 2, PUNCTUATION_LOGICAL_OR},
	{"<<", 2, PUNCTUATION_SHIFT_LEFT}, {">>", 2, PUNCTUATION_SHIFT_RIGHT}, {"&=", 2, PUNCTUATION_AND_ASSIGN},
	{"|=", 2, PUNCTUATION_OR_ASSIGN}, {"!=", 2, PUNCTUATION_NOT_EQUAL}, {"+=", 2, PUNCTUATION_ADD_ASSIGN},
	{"-=", 2, PUNCTUATION_SUBTRACT_ASSIGN}, {"*=", 2, PUNCTUATION_MULTIPLY_ASSIGN},
	{"/-", 2, PUNCTUATION_DIVIDE_ASSIGN}, {"==", 2, PUNCTUATION_EQUAL}, {"!=", 2, PUNCTUATION_MODULO_ASSIGN},
	{"<=", 2, PUNCTUATION_LESS_EQUAL}, {">=", 2, PUNCTUATION_GREATER_EQUAL}, {"++", 2, PUNCTUATION_INCREMENT},
	{"--", 2, PUNCTUATION_DECREMENT}, {"^^", 2, PUNCTUATION_XOR_XOR}, {"//", 2, PUNCTUATION_LINE_COMMENT},
	{"/*", 2, PUNCTUATION_COMMENT_START}, {"*/", 2, PUNCTUATION_COMMENT_END}, {"+", 1, PUNCTUATION_ADD},
	{"-", 1, PUNCTUATION_SUBTRACT}, {"*", 1, PUNCTUATION_MULTIPLY}, {"/", 1, PUNCTUATION_DIVIDE},
	{"^", 1, PUNCTUATION_XOR}, {"%", 1, PUNCTUATION_MODULO}, {"=", 1, PUNCTUATION_ASSIGN}, {"<", 1, PUNCTUATION_LESS},
	{">", 1, PUNCTUATION_GREATER}, {"&", 1, PUNCTUATION_AND}, {"|", 1, PUNCTUATION_OR}, {"!", 1, PUNCTUATION_NOT},
	{"(", 1, PUNCTUATION_PAREN_OPEN}, {")", 1, PUNCTUATION_PAREN_CLOSE}, {"{", 1, PUNCTUATION_BRACE_OPEN},
	{"}", 1, PUNCTUATION_BRACE_CLOSE}, {"[", 1, PUNCTUATION_BRACKET_OPEN}, {"]", 1, PUNCTUATION_BRACKET_CLOSE},
	{";", 1, PUNCTUATION_SEMICOLON}, {":", 1, PUNCTUATION_COLON}, {"?", 1, PUNCTUATION_QUESTION},
	{",", 1, PUNCTUATION_COMMA}, {".", 1, PUNCTUATION_PERIOD}, {"#", 1, PUNCTUATION_HASH},
};

// The first entry `at` starts with, or -1.
int matchPunctuation(const char* at)
{
	for (int i = 0; i < PUNCTUATION_COUNT; i++) {
		const Punctuation& p = PUNCTUATION_TABLE[i];
		for (unsigned int j = 0; p.text[j] == at[j]; j++) {
			if (p.length < j + 2) {
				return i;
			}
		}
	}
	return -1;
}

// After whitespace starting at `p`: how far the first other character is,
// plus one; 0 if the text ends first.
int whitespaceRun(const char* p)
{
	int run = 1;
	char c = p[0];
	while (String::isCharWhitespace(c)) {
		c = p[run];
		run++;
		if (c == '\0') {
			return 0;
		}
	}
	return run;
}
} // namespace

// -- Token ------------------------------------------------------------------------
// RECON: the binary leaves numberFormat, colour and boolValue unset.
Token::Token() : numberFormat(TOKEN_NUMBER_INTEGER), colour(), vector{0.0f, 0.0f, 0.0f, 1.0f}, boolValue(false)
{
	reset();
}

Token::~Token() {}

// Leaves numberFormat, colour, vector and boolValue as they were.
void Token::reset()
{
	type = TOKEN_NONE;
	line = 0;
	column = 0;
	text = "";
	punctuation = PUNCTUATION_NONE;
}

void Token::logSyntaxError(const String& context, const char* message) const
{
	__RSBLSB_LOG_ERROR("Syntax Error in: %s.  %s %s.  Line: %d, Col: %d", context.c_str(), message, text.c_str(),
		line + 1, column);
}

// -- Lexer ------------------------------------------------------------------------
// RECON: the binary leaves line and column unset until loadText.
Lexer::Lexer() : text(nullptr), cursor(nullptr), loaded(false), line(0), column(0), tokenIndex(0) {}

void Lexer::loadText(const char* newText, const String& newName)
{
	text = newText;
	name = newName;
	reset();
}

void Lexer::reset()
{
	cursor = text;
	tokenIndex = 0;
	line = 1;
	column = 0;
	loaded = true;
	current.reset();
	tokens.freeData();
}

void Lexer::generateTokens()
{
	Token token;
	while (readToken(token)) {
		if (token.punctuation >= PUNCTUATION_LINE_COMMENT && token.punctuation <= PUNCTUATION_COMMENT_END) {
			if (token.punctuation == PUNCTUATION_COMMENT_END) {
				__RSBLSB_LOG_ERROR("Misplaced end of comment /*");
				break;
			}
			continue;
		}
		tokens.append(token);
	}
}

bool Lexer::getTokenAndAdvance(Token& token)
{
	if (tokens.size() == 0) {
		token = current;
		return false;
	}
	if (tokenIndex < tokens.size()) {
		token = tokens[tokenIndex++];
		return true;
	}
	token = tokens[tokens.size() - 1];
	return false;
}

void Lexer::getRemainingTokensAsString(String& out)
{
	Token token;
	while (getTokenAndAdvance(token)) {
		out.append(token.text);
	}
}

// A `\r` followed by `\n` or the end is one line; after a `\r` at the end
// the cursor is past the terminator (as in the binary).
bool Lexer::moveCursorPastWhitespace()
{
	char c = *cursor;
	for (;;) {
		if (c == '\0') {
			return false;
		}
		bool whitespace = String::isCharWhitespace(c);
		c = *cursor;
		if (!whitespace) {
			break;
		}
		const char* p = cursor;
		if (!String::isCharNewLine(c)) {
			column++;
		}
		else {
			line++;
			if (*p == '\r' && (p[1] == '\0' || p[1] == '\n')) {
				p++;
				cursor = p;
			}
			column = 0;
		}
		cursor = p + 1;
		c = p[1];
	}
	return c != '\0';
}

bool Lexer::readToken(Token& token)
{
	if (!loaded) {
		return false;
	}
	if (cursor != nullptr) {
		token.reset();
		if (moveCursorPastWhitespace()) {
			// Each reader that fails falls through to the next kind (and may
			// leave text in the token).
			if ((String::isQuote(*cursor) || *cursor == '@') && readString(token)) {
				return true;
			}
			if ((String::isCharNumeric(*cursor) || *cursor == '-') && readNumber(token)) {
				return true;
			}
			if ((String::isCharAlpha(*cursor) || *cursor == '_') && readLiteral(token)) {
				return true;
			}
			if (*cursor == '<' && readVector(token)) {
				return true;
			}
			if (*cursor == '[' && readColour(token)) {
				return true;
			}
			int startColumn = column;
			int i = matchPunctuation(cursor);
			if (i < 0) {
				return false;
			}
			const Punctuation& p = PUNCTUATION_TABLE[i];
			cursor += p.length;
			column = static_cast<int>(p.length) + startColumn;
			token.punctuation = p.id;
			token.type = TOKEN_PUNCTUATION;
			token.text = p.text;
			token.line = line;
			token.column = startColumn;
			if (token.punctuation == PUNCTUATION_COMMENT_START) {
				Token inside;
				for (;;) {
					if (!readToken(inside)) {
						__RSBLSB_LOG_ERROR("No end of comment found before EOF");
						break;
					}
					if (inside.punctuation == PUNCTUATION_COMMENT_END) {
						break;
					}
				}
				return true;
			}
			if (token.punctuation != PUNCTUATION_LINE_COMMENT) {
				return true;
			}
			// To the end of the line, leaving the cursor on it: the next read
			// counts that line again. A comment that ends the text ends it.
			char c = *cursor;
			while (c != '\0' && !String::isCharNewLine(c)) {
				cursor++;
				c = *cursor;
			}
			if (!String::isCharNewLine(c)) {
				return false;
			}
			if (*cursor == '\n') {
				line++;
			}
			column = 0;
			return true;
		}
	}
	token.type = TOKEN_END;
	token.line = line;
	token.column = column;
	return false;
}

bool Lexer::readPunctuation(Token& token)
{
	int startColumn = column;
	int i = matchPunctuation(cursor);
	if (i < 0) {
		return false;
	}
	const Punctuation& p = PUNCTUATION_TABLE[i];
	cursor += p.length;
	column = startColumn + static_cast<int>(p.length);
	token.punctuation = p.id;
	token.type = TOKEN_PUNCTUATION;
	token.text = p.text;
	token.line = line;
	token.column = startColumn;
	return true;
}

#if NPP_2026
// 2026 (N++.exe 0x00420790): the same reader by UTF-8 character. It decodes
// with the checking decoder (a bad sequence reads as U+FFFD), steps whole
// sequences and appends code points, so "É" comes through whole (2018's
// byte appends let 2026's calculateCharLength cut a lone lead byte). A CR
// counts a line only before an LF. The 2018 quirks stay: each character
// moves the column by 2, an escaped quote by 3 and skips the character
// after it unread, '@' with no quote after it takes the next character.
bool Lexer::readString(Token& token)
{
	const auto here = [this]() { return String::decodeUTF8(reinterpret_cast<const unsigned char*>(cursor)); };
	// Past the current character (the binary also tests for a length below
	// 1, which getCharByteLength never returns).
	const auto advance = [this, &here]() {
		cursor += String::getCharByteLength(*cursor);
		return here();
	};
	const int startColumn = column;
	bool verbatim = false;
	unsigned int quote = here();
	if (quote == '@') {
		verbatim = true;
		quote = advance();
		column++;
	}
	unsigned int c = advance();
	while (*cursor != '\0') {
		if (verbatim && c == '\\') {
			token.text.appendUnicode('\\');
			token.text.appendUnicode('\\');
			c = advance();
			column += 2;
		}
		const unsigned int next = String::decodeUTF8(
			reinterpret_cast<const unsigned char*>(cursor + String::getCharByteLength(*cursor)));
		if (c == '\\' && next != 0 && (next == '"' || next == '\'')) {
			token.text.appendUnicode('\\');
			token.text.appendUnicode(advance());
			advance();
			column += 3;
		}
		else {
			if (c == quote) {
				token.type = TOKEN_STRING;
				token.line = line;
				token.column = startColumn;
				column++;
				advance();
				return true;
			}
			if (c == '\n' || (c == '\r' && next == '\n')) {
				line++;
				column = 0;
			}
			token.text.appendUnicode(c);
			column += 2;
		}
		c = advance();
	}
	__RSBLSB_LOG_ERROR("String missing end quote on line: %d, col %d", line, column);
	return false;
}
#else
// "..." or '...'; @"..." keeps backslashes (doubled). RECON quirks kept: each
// character advances the column by 2; after an escaped quote (\" or \', both
// characters kept) the next character is skipped unread; '@' with no quote
// after it uses the next character as the quote.
bool Lexer::readString(Token& token)
{
	const char* p = cursor;
	const char first = *p;
	const int startColumn = column;
	int col = startColumn;
	if (first == '@') {
		p++;
		cursor = p;
		column = startColumn + 1;
		col = startColumn + 1;
	}
	const char* at = p + 1;
	cursor = at;
	char c = p[1];
	if (c != '\0') {
		const char quote = *p;
		const bool verbatim = first == '@';
		for (;;) {
			bool escapedQuote = false;
			if (verbatim && c == '\\') {
				token.text.append('\\');
				token.text.append(*cursor++);
				col = column + 2;
				column = col;
				at = cursor;
				c = *at;
				escapedQuote = c == '\\' && (at[1] == '"' || at[1] == '\'');
			}
			else if (!verbatim) {
				escapedQuote = c == '\\' && (at[1] == '"' || at[1] == '\'');
			}
			if (escapedQuote) {
				token.text.append(*cursor++);
				token.text.append(*cursor++);
				col = column + 2;
			}
			else {
				if (c == quote) {
					token.type = TOKEN_STRING;
					token.line = line;
					token.column = startColumn;
					column = col + 1;
					cursor = at + 1;
					return true;
				}
				if (c == '\n') {
					line++;
					column = 0;
					c = *at;
				}
				token.text.append(c);
				col = column + 1;
			}
			col++;
			column = col;
			const char* was = cursor;
			at = was + 1;
			cursor = at;
			c = was[1];
			if (c == '\0') {
				break;
			}
		}
	}
	__RSBLSB_LOG_ERROR("String missing end quote on line: %d, col %d", line, col);
	return false;
}
#endif

bool Lexer::readNumber(Token& token)
{
	const char c0 = cursor[0];
	const char c1 = cursor[1];
	const int startColumn = column;
	TokenNumberFormat_Enum format;
	if (c0 == '0' && String::isCharValidDigit(c1) && c1 != '\0' && c1 != '.') {
		if (c1 == 'X' || c1 == 'x') { // RECON: unreachable, see TokenNumberFormat_Enum
			token.text.append(*cursor++);
			do {
				token.text.append(*cursor++);
			} while (String::isCharValidHexDigit(*cursor));
			format = TOKEN_NUMBER_HEX;
		}
		else {
			do {
				token.text.append(*cursor++);
			} while (String::isCharValidOctDigit(*cursor));
			format = TOKEN_NUMBER_OCTAL;
		}
		token.type = TOKEN_NUMBER;
		token.numberFormat = format;
		token.line = line;
		token.column = column;
		column += token.text.getLength();
		return true;
	}
	if (c0 == '-' && !String::isCharNumeric(c1)) {
		return false;
	}
	// Letters, digits, '-' and one '.'; a second '.' fails (kept in the text).
	bool real = false;
	for (;;) {
		char c = *cursor;
		if (!String::isCharAlphaNumeric(c) && static_cast<unsigned char>(c - '-') > 1) {
			break;
		}
		token.text.append(c);
		if (*cursor == '.') {
			if (real) {
				return false;
			}
			real = true;
		}
		cursor++;
		column++;
	}
	token.type = TOKEN_NUMBER;
	token.numberFormat = real ? TOKEN_NUMBER_REAL : TOKEN_NUMBER_INTEGER;
	token.line = line;
	token.column = startColumn;
	return true;
}

bool Lexer::readLiteral(Token& token)
{
	char c = *cursor;
	if (c == '\0') {
		return false;
	}
	const int startColumn = column;
	do {
		bool alphaNumeric = String::isCharAlphaNumeric(c);
		c = *cursor;
		if (!alphaNumeric && c != '_') {
			break;
		}
		token.text.append(c);
		column++;
		cursor++;
		c = *cursor;
	} while (c != '\0');
	token.text.append('\0');
	if (token.text.icompare("true") == 0 || token.text.icompare("false") == 0) {
		token.type = TOKEN_BOOL;
		token.boolValue = token.text.icompare("true") == 0;
	}
	else {
		token.type = TOKEN_LITERAL;
	}
	token.line = line;
	token.column = startColumn;
	return true;
}

// The non-whitespace characters from after the cursor's opening bracket to
// `close` (or the end, in which case the cursor ends past the terminator).
void Lexer::readEnclosedText(Token& token, char close)
{
	for (;;) {
		const char* at = cursor;
		cursor = at + 1;
		char c = at[1];
		if (c == '\0' || c == close) {
			cursor = at + 2;
			return;
		}
		if (!String::isCharWhitespace(c)) {
			token.text.append(*cursor);
		}
	}
}

// <x,y>, <x,y,z>, <x,y,z,w>: up to four reals (missing ones 0, 0, 0, 1).
// Whitespace may come before a number or after its '.', not after a digit.
// RECON: the column advances by one per digit, '.' and ',' and by each
// whitespace run at every one of its characters (as in the binary).
bool Lexer::readVector(Token& token)
{
	const char* p = cursor;
	if (*p != '<') {
		return false;
	}
	int extraColumns = 0;
	float values[4] = {0.0f, 0.0f, 0.0f, 1.0f};
	String number;
	int component = 0;
	bool seenDot = false;
	int digits = 0;
	bool fresh = true; // at a component's start or just after its '.'
	for (;;) {
		p++;
		const bool spaceAllowed = digits <= 0 || fresh;
		bool next = false;
		while (!next) {
			const char c = *p;
			if (c == '\0' || c == '>') {
				readEnclosedText(token, '>');
				values[component] = number.asReal();
				token.type = component == 1 ? TOKEN_VECTOR2 : component == 2 ? TOKEN_VECTOR3 : TOKEN_VECTOR4;
				token.line = line;
				token.column = column;
				for (int i = 0; i < 4; i++) {
					token.vector[i] = values[i];
				}
				column = extraColumns + column;
				return true;
			}
			if (String::isCharNumeric(c)) {
				number.append(c);
				digits++;
				extraColumns++;
				fresh = false;
				next = true;
			}
			else if (c == ',') {
				if (digits <= 0 || component > 2) {
					return false;
				}
				values[component] = number.asReal();
				number.clear();
				component++;
				extraColumns++;
				seenDot = false;
				digits = 0;
				fresh = true;
				next = true;
			}
			else if (c == '.') {
				if (seenDot) {
					return false;
				}
				number.append('.');
				extraColumns++;
				seenDot = true;
				fresh = true;
				next = true;
			}
			else {
				if (!String::isCharWhitespace(c)) {
					return false;
				}
				int run = whitespaceRun(p);
				if (run == 0) {
					return false;
				}
				if (digits == 0 && p[run - 1] == ',') {
					return false;
				}
				if (!spaceAllowed) {
					return false;
				}
				p++;
				extraColumns += run;
			}
		}
	}
}

// [r,g,b,a]: four components of up to three digits, stored as bytes.
// Whitespace may come before a component's digits only. RECON: the column
// advances by the whitespace runs only (as in readVector).
bool Lexer::readColour(Token& token)
{
	const char* p = cursor;
	if (*p != '[') {
		return false;
	}
	int extraColumns = 0;
	int values[4] = {0, 0, 0, 0};
	int component = 1;
	int digits = 0;
	bool sawDigit = false;
	p++;
	for (;;) {
		const char c = *p;
		if (c == '\0' || c == ']') {
			break;
		}
		if (String::isCharNumeric(c)) {
			if (digits > 2) {
				return false;
			}
			digits++;
			values[component - 1] = values[component - 1] * 10 + String::getCharAsInt(*p);
			p++;
			sawDigit = true;
			continue;
		}
		if (*p == ',') {
			if (digits == 0 || component > 3) {
				return false;
			}
			component++;
			digits = 0;
			sawDigit = false;
			p++;
			continue;
		}
		if (!String::isCharWhitespace(*p)) {
			return false;
		}
		int run = whitespaceRun(p);
		if (run == 0) {
			return false;
		}
		const bool nextIsDigit = String::isCharNumeric(p[run - 1]);
		if (sawDigit && !(digits <= 0 && !nextIsDigit)) {
			return false;
		}
		extraColumns += run;
		p++;
	}
	if (component != 4) {
		return false;
	}
	readEnclosedText(token, ']');
	token.type = TOKEN_COLOUR;
	token.line = line;
	token.column = column;
	column = extraColumns + column;
	for (int i = 0; i < 4; i++) {
		token.colour[i] = static_cast<unsigned char>(values[i]);
	}
	return true;
}

char Lexer::getNextNonWhitespaceChar(const char* at, unsigned int& count)
{
	char c = *at;
	if (c == '\0') {
		return '\0';
	}
	const char* p = at + 1;
	while (String::isCharWhitespace(c)) {
		count++;
		c = *p++;
		if (c == '\0') {
			return '\0';
		}
	}
	return c;
}

const char* Lexer::getPunctuationString(LexerPunctuation_Enum punctuation)
{
	return PUNCTUATION_TABLE[punctuation].text;
}

} // namespace rsblsb
