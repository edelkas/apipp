// rsblsb::String::decrypt: the CXR string obfuscation. String literals are
// kept encrypted with Michael Paul Johnson's Sapphire II stream cipher under
// __pCXRPassword, two characters (0x80 + nibble) per byte, the first byte a
// throwaway.

#include <cstring>

#include "String.h"

namespace rsblsb {
// The key every CXR literal in the game is encrypted with (0x04cc7260 ->
// data at 0x04a69c79).
extern const char* __pCXRPassword;
const char* __pCXRPassword = "$zXEerklYdV#Yb4ZhCPEBdMg";

namespace {
// Michael Paul Johnson's Sapphire II stream cipher, decrypting side.
class Sapphire {
public:
	Sapphire(const unsigned char* key, unsigned char keySize)
	{
		for (int i = 0; i < 256; i++) {
			cards[i] = static_cast<unsigned char>(i);
		}
		unsigned int keyPos = 0;
		unsigned char rsum = 0;
		for (int i = 255; i > 0; i--) {
			unsigned char toSwap = keyRand(i, key, keySize, &rsum, &keyPos);
			unsigned char t = cards[i];
			cards[i] = cards[toSwap];
			cards[toSwap] = t;
		}
		rotor = cards[1];
		ratchet = cards[3];
		avalanche = cards[5];
		lastPlain = cards[7];
		lastCipher = cards[rsum];
	}

	unsigned char decrypt(unsigned char b)
	{
		ratchet = static_cast<unsigned char>(ratchet + cards[rotor++]);
		unsigned char swapTemp = cards[lastCipher];
		cards[lastCipher] = cards[ratchet];
		cards[ratchet] = cards[lastPlain];
		cards[lastPlain] = cards[rotor];
		cards[rotor] = swapTemp;
		avalanche = static_cast<unsigned char>(avalanche + cards[swapTemp]);
		lastPlain = static_cast<unsigned char>(
			b ^ cards[static_cast<unsigned char>(cards[ratchet] + cards[rotor])] ^
			cards[cards[static_cast<unsigned char>(cards[lastPlain] + cards[lastCipher] + cards[avalanche])]]);
		lastCipher = b;
		return lastPlain;
	}

private:
	// A key-driven card index in [0, limit].
	unsigned char keyRand(int limit, const unsigned char* key, unsigned char keySize, unsigned char* rsum,
		unsigned int* keyPos)
	{
		unsigned int mask = 1;
		while (mask < static_cast<unsigned int>(limit)) {
			mask = (mask << 1) + 1;
		}
		unsigned int retries = 0;
		unsigned int u;
		do {
			*rsum = static_cast<unsigned char>(cards[*rsum] + key[(*keyPos)++]);
			if (*keyPos >= keySize) {
				*keyPos = 0;
				*rsum = static_cast<unsigned char>(*rsum + keySize);
			}
			u = mask & *rsum;
			if (++retries > 11) {
				u %= static_cast<unsigned int>(limit);
			}
		} while (u > static_cast<unsigned int>(limit));
		return static_cast<unsigned char>(u);
	}

	unsigned char cards[256];
	unsigned char rotor, ratchet, avalanche, lastPlain, lastCipher;
};
} // namespace

// RECON: the pair count and the odd-length test use the character count,
// the copy of a non-CXR text its byte length; a decrypted NUL is dropped
// (append(char) does not append it).
String String::decrypt() const
{
	Sapphire cipher(reinterpret_cast<const unsigned char*>(__pCXRPassword),
		static_cast<unsigned char>(std::strlen(__pCXRPassword)));
	String plain;
	if (std::strlen(data) <= 2) {
		return plain;
	}
	if (charLength & 1) {
		return String(*this); // not CXR text
	}
	for (int i = 0; i < charLength / 2; i++) {
		unsigned char b = static_cast<unsigned char>((data[2 * i] << 4) | (data[2 * i + 1] ^ 0x80));
		unsigned char c = cipher.decrypt(b);
		if (i > 0) {
			plain.append(static_cast<char>(c));
		}
	}
	return plain;
}
} // namespace rsblsb
