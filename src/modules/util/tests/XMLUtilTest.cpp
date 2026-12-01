/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include <tinyxml2.h>
#include "util/XMLUtil.h"

class XMLUtilTest : public app::AbstractTest {};

TEST_F(XMLUtilTest, testXmlEscape) {
	EXPECT_TRUE(util::xmlEscape(nullptr).empty());
	EXPECT_EQ("abc", util::xmlEscape("abc"));
	EXPECT_EQ("a&amp;b&lt;c&gt;d&quot;e&apos;f", util::xmlEscape("a&b<c>d\"e'f"));
}

TEST_F(XMLUtilTest, testXmlLocalName) {
	EXPECT_STREQ("", util::xmlLocalName(nullptr));
	EXPECT_STREQ("object", util::xmlLocalName("object"));
	EXPECT_STREQ("path", util::xmlLocalName("p:path"));
	EXPECT_STREQ("c", util::xmlLocalName("a:b:c"));
	EXPECT_STREQ("", util::xmlLocalName("ns:"));
}

TEST_F(XMLUtilTest, testXmlFindChildAndSibling) {
	const char *xml =
		"<root xmlns:m=\"urn:mat\">"
		"<m:colorgroup id=\"1\"/>"
		"<other/>"
		"<colorgroup id=\"2\"/>"
		"<object id=\"3\"/>"
		"</root>";
	tinyxml2::XMLDocument doc;
	ASSERT_EQ(tinyxml2::XML_SUCCESS, doc.Parse(xml));
	const tinyxml2::XMLElement *root = doc.RootElement();
	ASSERT_NE(nullptr, root);

	EXPECT_EQ(nullptr, util::xmlFindChild(nullptr, "colorgroup"));
	EXPECT_EQ(nullptr, util::xmlFindChild(root, nullptr));
	EXPECT_EQ(nullptr, util::xmlFindChild(root, "missing"));

	const tinyxml2::XMLElement *first = util::xmlFindChild(root, "colorgroup");
	ASSERT_NE(nullptr, first);
	EXPECT_EQ(1, first->IntAttribute("id"));

	const tinyxml2::XMLElement *second = util::xmlFindNextSibling(first, "colorgroup");
	ASSERT_NE(nullptr, second);
	EXPECT_EQ(2, second->IntAttribute("id"));

	EXPECT_EQ(nullptr, util::xmlFindNextSibling(second, "colorgroup"));
	EXPECT_EQ(nullptr, util::xmlFindNextSibling(nullptr, "colorgroup"));
	EXPECT_EQ(nullptr, util::xmlFindNextSibling(first, nullptr));

	const tinyxml2::XMLElement *obj = util::xmlFindChild(root, "object");
	ASSERT_NE(nullptr, obj);
	EXPECT_EQ(3, obj->IntAttribute("id"));
}

TEST_F(XMLUtilTest, testXmlFindAttribute) {
	const char *xml = "<item objectid=\"1\" p:path=\"/3D/a.model\" prod:tag=\"v\"/>";
	tinyxml2::XMLDocument doc;
	ASSERT_EQ(tinyxml2::XML_SUCCESS, doc.Parse(xml));
	const tinyxml2::XMLElement *elem = doc.RootElement();
	ASSERT_NE(nullptr, elem);

	EXPECT_EQ(nullptr, util::xmlFindAttribute(nullptr, "path"));
	EXPECT_EQ(nullptr, util::xmlFindAttribute(elem, nullptr));
	EXPECT_EQ(nullptr, util::xmlFindAttribute(elem, "missing"));
	EXPECT_STREQ("1", util::xmlFindAttribute(elem, "objectid"));
	EXPECT_STREQ("/3D/a.model", util::xmlFindAttribute(elem, "path"));
	EXPECT_STREQ("v", util::xmlFindAttribute(elem, "tag"));
}
