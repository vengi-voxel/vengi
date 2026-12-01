/**
 * @file
 */

#pragma once

#include "core/String.h"

namespace tinyxml2 {
class XMLElement;
}

namespace util {

/**
 * @brief Escape text for an XML text node or attribute.
 *
 * tinyxml2 only escapes while printing a document. XMLPrinter::PrintString is not a public helper.
 */
core::String xmlEscape(const char *in);

/**
 * @brief Return the local name portion of a possibly namespace-prefixed XML name.
 */
const char *xmlLocalName(const char *name);

/**
 * @brief Find the first child element of @p parent whose local name matches @p localName.
 */
const tinyxml2::XMLElement *xmlFindChild(const tinyxml2::XMLElement *parent, const char *localName);

/**
 * @brief Find the next sibling element after @p element whose local name matches @p localName.
 */
const tinyxml2::XMLElement *xmlFindNextSibling(const tinyxml2::XMLElement *element, const char *localName);

/**
 * @brief Find the value of the first attribute on @p element whose local name matches @p localName.
 */
const char *xmlFindAttribute(const tinyxml2::XMLElement *element, const char *localName);

} // namespace util
