#pragma once

// rsblsb's XML document: TinyXML (statically linked, 2.6-style API) parsed
// into a tree of XMLNodes. Only upload_replay_callback uses it (the root's
// name). The tree it builds is not the element tree; see parseNode.
// Addresses from libnpp.so.
#include "Dictionary.h"
#include "List.h"
#include "String.h"

class TiXmlElement;

namespace rsblsb {

// One node (0xc8 bytes). Assignment and destruction are member-wise (the
// binary's operator= 0x04b46ad0 and ~XMLNode 0x04903730 are the implicit
// ones).
struct XMLNode {
	String name;                          // +0x00
	String value;                         // +0x40 RECON: never set (see parseNode)
	Dictionary<String, String> attributes; // +0x80
	List<XMLNode> children;               // +0xb0
};

class XMLDocument : public XMLNode {
public:
	XMLDocument();  // 0x04b462e0
	~XMLDocument(); // 0x04b46380

	// Reads the file through the file system, then loadFromText; false (and
	// a log line) when it does not open. 0x04b463a0
	bool loadFromFile(const String& path);
	// Parses `text`; false on a TinyXML error or without a root element
	// (errorText says why). On success the root element (and its
	// siblings) are parsed into this node. 0x04b46450
	bool loadFromText(const char* text);

	String errorText;   // +0xc8 TinyXML's error description, or "" RECON: name
	bool error = false; // +0x108

private:
	// Fills `node` from `element` and the elements after it (siblings):
	// the node takes the first element's name and every sibling's
	// attributes (later ones overwrite), and gets one child per sibling,
	// parsed from that sibling's first child element. 0x04b46570
	void parseNode(XMLNode& node, const TiXmlElement* element);
};

} // namespace rsblsb
