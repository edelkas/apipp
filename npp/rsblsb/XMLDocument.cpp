// rsblsb::XMLDocument over TinyXML 2.6.2 (src/third_party/tinyxml). The game
// parses XML only in upload_replay_callback. loadFromText and parseNode are
// verified against libnpp.so (tools/verify/verify_xmldoc.py, batch 27c);
// loadFromFile is not (the file system is not emulated).
#include "XMLDocument.h"

#include "File.h"
#include "Log.h"

#include "../third_party/tinyxml/tinyxml.h"

namespace rsblsb {

// RECON: `error` is left uninitialized by the binary's constructor; set
// here so a document that was never loaded reads as "no error".
XMLDocument::XMLDocument() = default;
XMLDocument::~XMLDocument() = default;

bool XMLDocument::loadFromFile(const String& path)
{
	File file;
	shared::global_filesystem->openFile(file, path, FILE_ACCESS_READ);
	if (!file.isOpen()) {
		__RSBLSB_LOG_ERROR("Unable to open XML file: %s", path.c_str());
		return false;
	}
	file.readEntireFileIntoBuffer();
	return loadFromText(static_cast<const char*>(file.getBuffer()));
}

bool XMLDocument::loadFromText(const char* text)
{
	TiXmlDocument document;
	document.Parse(text, nullptr, TIXML_DEFAULT_ENCODING);
	error = document.Error();
	errorText = error ? document.ErrorDesc() : "";
	if (error) {
		return false;
	}
	const TiXmlElement* root = document.FirstChildElement();
	if (root == nullptr) {
		error = true;
		errorText = "Unable to parse XML file.  Root node not found.";
		return false;
	}
	parseNode(*this, root);
	return true;
}

void XMLDocument::parseNode(XMLNode& node, const TiXmlElement* element)
{
	if (element == nullptr) {
		return;
	}
	node.name = String(element->Value());
	// RECON: an element is never a text node, so this branch is dead (the
	// node's value is never set).
	if (element->Type() == TiXmlNode::TINYXML_TEXT) {
		const String text(element->Value());
		if (node.children.count < 1) {
			node.value = text;
		}
		else {
			__RSBLSB_LOG_ERROR("Unable to set text in XML node: %s => %s.  Node has child elements", node.name.c_str(),
				text.c_str());
		}
		return;
	}
	// RECON: the loop runs over `element` and its siblings into the same
	// node (attributes merged, one child per sibling). Probably meant to walk
	// the children, kept as observed.
	do {
		for (const TiXmlAttribute* attribute = element->FirstAttribute(); attribute != nullptr;
			 attribute = attribute->Next()) {
			const String key(attribute->Name());
			const String attributeValue(attribute->Value());
			String* slot = node.attributes.find(key);
			if (slot == nullptr) {
				slot = node.attributes.insert(key);
			}
			*slot = attributeValue;
		}
		XMLNode child;
		parseNode(child, element->FirstChildElement());
		node.children.append(child);
		element = element->NextSiblingElement();
	} while (element != nullptr);
}

} // namespace rsblsb
