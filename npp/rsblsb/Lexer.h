#pragma once

#include "../NppVersion.h"

#include <cstddef>

#include "List.h"
#include "String.h"

// rsblsb's tokenizer, under JSONParser and the resource / shader files.
// Layouts from the accessors in libnpp.so (docs/lexer.md). RECON: the enum
// value names; the values are the binary's.
namespace rsblsb {

// What a Token holds.
enum TokenType_Enum {
	TOKEN_NUMBER = 0,      // text; numberFormat
	TOKEN_STRING = 1,      // text without its quotes
	TOKEN_LITERAL = 2,     // a name
	TOKEN_BOOL = 3,        // true / false in any case; boolValue
	TOKEN_COLOUR = 4,      // [r,g,b,a]; colour
	TOKEN_VECTOR2 = 5,     // <x,y>; vector
	TOKEN_VECTOR3 = 6,     // <x,y,z>
	TOKEN_VECTOR4 = 7,     // <x,y,z,w> (and <x>)
	TOKEN_PUNCTUATION = 8, // punctuation
	TOKEN_END = 9,         // end of the text
	TOKEN_NONE = 10,       // reset
};

// TOKEN_NUMBER's format. RECON: names. The hex reader cannot be reached:
// readNumber only tests for an 'x' after a '0' that a digit follows.
enum TokenNumberFormat_Enum {
	TOKEN_NUMBER_INTEGER = 0,
	TOKEN_NUMBER_REAL = 1, // has a '.'
	TOKEN_NUMBER_HEX = 2,
	TOKEN_NUMBER_OCTAL = 3, // a '0' then digits
};

// PUNCTUATION_TABLE's entries, longest first (they are matched in order).
enum LexerPunctuation_Enum {
	PUNCTUATION_SHIFT_LEFT_ASSIGN = 0,  // <<=
	PUNCTUATION_SHIFT_RIGHT_ASSIGN = 1, // >>=
	PUNCTUATION_XOR_XOR_ASSIGN = 2,     // ^^=
	PUNCTUATION_LOGICAL_AND = 3,        // &&
	PUNCTUATION_LOGICAL_OR = 4,         // ||
	PUNCTUATION_SHIFT_LEFT = 5,         // <<
	PUNCTUATION_SHIFT_RIGHT = 6,        // >>
	PUNCTUATION_AND_ASSIGN = 7,         // &=
	PUNCTUATION_OR_ASSIGN = 8,          // |=
	PUNCTUATION_NOT_EQUAL = 9,          // !=
	PUNCTUATION_ADD_ASSIGN = 10,        // +=
	PUNCTUATION_SUBTRACT_ASSIGN = 11,   // -=
	PUNCTUATION_MULTIPLY_ASSIGN = 12,   // *=
	PUNCTUATION_DIVIDE_ASSIGN = 13,     // "/-" in the table (sic)
	PUNCTUATION_EQUAL = 14,             // ==
	PUNCTUATION_MODULO_ASSIGN = 15,     // "!=" in the table (sic): never matched
	PUNCTUATION_LESS_EQUAL = 16,        // <=
	PUNCTUATION_GREATER_EQUAL = 17,     // >=
	PUNCTUATION_INCREMENT = 18,         // ++
	PUNCTUATION_DECREMENT = 19,         // --
	PUNCTUATION_XOR_XOR = 20,           // ^^
	PUNCTUATION_LINE_COMMENT = 21,      // //
	PUNCTUATION_COMMENT_START = 22,     // /*
	PUNCTUATION_COMMENT_END = 23,       // */
	PUNCTUATION_ADD = 24,               // +
	PUNCTUATION_SUBTRACT = 25,          // -
	PUNCTUATION_MULTIPLY = 26,          // *
	PUNCTUATION_DIVIDE = 27,            // /
	PUNCTUATION_XOR = 28,               // ^
	PUNCTUATION_MODULO = 29,            // %
	PUNCTUATION_ASSIGN = 30,            // =
	PUNCTUATION_LESS = 31,              // <
	PUNCTUATION_GREATER = 32,           // >
	PUNCTUATION_AND = 33,               // &
	PUNCTUATION_OR = 34,                // |
	PUNCTUATION_NOT = 35,               // !
	PUNCTUATION_PAREN_OPEN = 36,        // (
	PUNCTUATION_PAREN_CLOSE = 37,       // )
	PUNCTUATION_BRACE_OPEN = 38,        // {
	PUNCTUATION_BRACE_CLOSE = 39,       // }
	PUNCTUATION_BRACKET_OPEN = 40,      // [
	PUNCTUATION_BRACKET_CLOSE = 41,     // ]
	PUNCTUATION_SEMICOLON = 42,         // ;
	PUNCTUATION_COLON = 43,             // :
	PUNCTUATION_QUESTION = 44,          // ?
	PUNCTUATION_COMMA = 45,             // ,
	PUNCTUATION_PERIOD = 46,            // .
	PUNCTUATION_HASH = 47,              // #
	PUNCTUATION_COUNT = 48,
	PUNCTUATION_NONE = 48,              // set by Token::reset
};

class Token {
public:
	Token();                // 0x04b0b680
	~Token();               // 0x04b0b730
	void reset();           // 0x04b0b6f0
	void logSyntaxError(const String& context, const char* message) const; // 0x04b0b740

	TokenType_Enum type;              // +0x00
	TokenNumberFormat_Enum numberFormat; // +0x04 RECON: indeterminate until a number sets it
	int line;                         // +0x08 counted from 0 (logs print line + 1)
	int column;                       // +0x0c
	unsigned char colour[4];          // +0x10 RECON: indeterminate until a colour sets it
	float vector[4];                  // +0x14 (0, 0, 0, 1) when constructed
	String text;                      // +0x28
	bool boolValue;                   // +0x68 RECON: indeterminate until a bool sets it
	LexerPunctuation_Enum punctuation; // +0x6c
};
NPP_LAYOUT_ASSERT(offsetof(Token, text) == 0x28, "Token layout");
NPP_LAYOUT_ASSERT(offsetof(Token, punctuation) == 0x6c, "Token layout");
NPP_LAYOUT_ASSERT(sizeof(Token) == 0x70, "Token size");

class Lexer {
public:
	Lexer(); // 0x04b0a1a0

	// Starts over on `text` (not copied); `name` names it in messages.
	void loadText(const char* text, const String& name); // 0x04b0a260
	void reset();                                        // 0x04b0a300
	// Reads every token into the list (comments dropped).
	void generateTokens(); // 0x04b0a390
	// The next listed token; past the end the last one, and false.
	bool getTokenAndAdvance(Token& token); // 0x04b01af0
	// Appends the text of every remaining listed token.
	void getRemainingTokensAsString(String& out); // 0x04b0b480

	bool readToken(Token& token);       // 0x04b0a4b0
	bool readPunctuation(Token& token); // 0x04b0b360
	bool moveCursorPastWhitespace();    // 0x04b0a7d0
	// The first character of `text` that is not whitespace (0 at its end),
	// adding the whitespace skipped to `count`. RECON: does not use the lexer.
	char getNextNonWhitespaceChar(const char* text, unsigned int& count); // 0x04b0b430
	static const char* getPunctuationString(LexerPunctuation_Enum punctuation); // 0x04b0a180

private:
	bool readString(Token& token);  // 0x04b0a860
	bool readNumber(Token& token);  // 0x04b0aa90
	bool readLiteral(Token& token); // 0x04b0ac50
	bool readVector(Token& token);  // 0x04b0ad40
	bool readColour(Token& token);  // 0x04b0b130
	void readEnclosedText(Token& token, char close);

public:
	const char* text;   // +0x00
	const char* cursor; // +0x08
	bool loaded;        // +0x10
	int line;           // +0x14 1 after loadText
	int column;         // +0x18
	String name;        // +0x20
	List<Token> tokens; // +0x60
	Token current;      // +0x78 what getTokenAndAdvance gives with no tokens
	int tokenIndex;     // +0xe8
};
NPP_LAYOUT_ASSERT(offsetof(Lexer, name) == 0x20, "Lexer layout");
NPP_LAYOUT_ASSERT(offsetof(Lexer, tokens) == 0x60, "Lexer layout");
NPP_LAYOUT_ASSERT(offsetof(Lexer, current) == 0x78, "Lexer layout");
NPP_LAYOUT_ASSERT(offsetof(Lexer, tokenIndex) == 0xe8, "Lexer layout");

} // namespace rsblsb
