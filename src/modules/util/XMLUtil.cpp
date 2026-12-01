/**
 * @file
 */

#include "XMLUtil.h"
#include <tinyxml2.h>
#include <string.h>

namespace util {

core::String xmlEscape(const char *in) {
	core::String out;
	if (in == nullptr) {
		return out;
	}
	for (const char *p = in; *p != '\0'; ++p) {
		switch (*p) {
		case '&':
			out.append("&amp;");
			break;
		case '<':
			out.append("&lt;");
			break;
		case '>':
			out.append("&gt;");
			break;
		case '"':
			out.append("&quot;");
			break;
		case '\'':
			out.append("&apos;");
			break;
		default:
			out += *p;
			break;
		}
	}
	return out;
}

const char *xmlLocalName(const char *name) {
	if (name == nullptr) {
		return "";
	}
	const char *colon = strrchr(name, ':');
	return colon != nullptr ? colon + 1 : name;
}

const tinyxml2::XMLElement *xmlFindChild(const tinyxml2::XMLElement *parent, const char *localName) {
	if (parent == nullptr || localName == nullptr) {
		return nullptr;
	}
	for (const tinyxml2::XMLElement *child = parent->FirstChildElement(); child != nullptr;
		 child = child->NextSiblingElement()) {
		if (!strcmp(xmlLocalName(child->Name()), localName)) {
			return child;
		}
	}
	return nullptr;
}

const tinyxml2::XMLElement *xmlFindNextSibling(const tinyxml2::XMLElement *element, const char *localName) {
	if (element == nullptr || localName == nullptr) {
		return nullptr;
	}
	for (const tinyxml2::XMLElement *sibling = element->NextSiblingElement(); sibling != nullptr;
		 sibling = sibling->NextSiblingElement()) {
		if (!strcmp(xmlLocalName(sibling->Name()), localName)) {
			return sibling;
		}
	}
	return nullptr;
}

const char *xmlFindAttribute(const tinyxml2::XMLElement *element, const char *localName) {
	if (element == nullptr || localName == nullptr) {
		return nullptr;
	}
	for (const tinyxml2::XMLAttribute *attr = element->FirstAttribute(); attr != nullptr; attr = attr->Next()) {
		if (!strcmp(xmlLocalName(attr->Name()), localName)) {
			return attr->Value();
		}
	}
	return nullptr;
}

} // namespace util
