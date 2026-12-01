/**
 * @file
 */

#include "palette/OpenFilamentDB.h"
#include "app/tests/AbstractTest.h"
#include "io/MemoryArchive.h"
#include <string.h>

namespace palette {

class OpenFilamentDBTest : public app::AbstractTest {
protected:
	static void addJson(const io::MemoryArchivePtr &archive, const char *path, const char *json) {
		ASSERT_TRUE(archive->add(path, (const uint8_t *)json, strlen(json)));
	}

	static io::MemoryArchivePtr makeTestArchive() {
		const io::MemoryArchivePtr archive = io::openMemoryArchive();
		addJson(archive, "ofd/brands/index.json",
				R"({
  "brands": [
    {
      "name": "Bambu Lab",
      "slug": "bambu_lab",
      "origin": "CN",
      "material_count": 2,
      "path": "bambu_lab/index.json"
    },
    {
      "name": "Prusament",
      "slug": "prusament",
      "origin": "CZ",
      "material_count": 1,
      "path": "prusament/index.json"
    }
  ]
})");
		addJson(archive, "ofd/brands/bambu_lab/index.json",
				R"({
  "name": "Bambu Lab",
  "slug": "bambu_lab",
  "materials": [
    {
      "material": "PLA",
      "slug": "PLA",
      "filament_count": 3,
      "path": "materials/PLA/index.json"
    },
    {
      "material": "PETG",
      "slug": "PETG",
      "filament_count": 1,
      "path": "materials/PETG/index.json"
    }
  ]
})");
		addJson(archive, "ofd/brands/bambu_lab/materials/PLA/index.json",
				R"({
  "material": "PLA",
  "slug": "PLA",
  "filaments": [
    {
      "name": "PLA Basic",
      "slug": "basic",
      "variant_count": 4,
      "path": "filaments/basic/index.json"
    },
    {
      "name": "PLA Matte",
      "slug": "matte",
      "variant_count": 2,
      "path": "filaments/matte/index.json"
    },
    {
      "name": "Empty Line",
      "slug": "empty_line",
      "variant_count": 0,
      "path": "filaments/empty_line/index.json"
    }
  ]
})");
		addJson(archive, "ofd/brands/bambu_lab/materials/PLA/filaments/basic/index.json",
				R"({
  "name": "PLA Basic",
  "slug": "basic",
  "material": "PLA",
  "variants": [
    { "name": "Bambu Green", "slug": "bambu_green", "color_hex": "#00AE42" },
    { "name": "Black", "slug": "black", "color_hex": "#000000" },
    { "name": "Jade White", "slug": "jade_white", "color_hex": "#FFFFFF" },
    { "name": "Red", "slug": "red", "color_hex": "#C12E1F" }
  ]
})");
		addJson(archive, "ofd/brands/bambu_lab/materials/PLA/filaments/matte/index.json",
				R"({
  "name": "PLA Matte",
  "slug": "matte",
  "material": "PLA",
  "variants": [
    { "name": "Charcoal", "slug": "black", "color_hex": "#1B1B1B" },
    { "name": "Dual Fallback", "slug": "dual_fallback", "color_hexes": ["#9CDBD9", "#FFFFFF"] },
    { "name": "Invalid", "slug": "invalid", "color_hex": "" }
  ]
})");
		addJson(archive, "ofd/brands/bambu_lab/materials/PETG/index.json",
				R"({
  "material": "PETG",
  "slug": "PETG",
  "filaments": [
    {
      "name": "PETG HF",
      "slug": "hf",
      "variant_count": 1,
      "path": "filaments/hf/index.json"
    }
  ]
})");
		addJson(archive, "ofd/brands/bambu_lab/materials/PETG/filaments/hf/index.json",
				R"({
  "name": "PETG HF",
  "slug": "hf",
  "material": "PETG",
  "variants": [
    { "name": "Lake Blue", "slug": "lake_blue", "color_hex": "#1F5FAF" }
  ]
})");
		return archive;
	}
};

TEST_F(OpenFilamentDBTest, testParseQuery) {
	EXPECT_TRUE(isOpenFilamentDB("ofd:bambu_lab"));
	EXPECT_FALSE(isOpenFilamentDB("lospec:pico8"));

	OFDQuery q;
	ASSERT_TRUE(parseOFDQuery("ofd:bambu_lab", q));
	EXPECT_EQ("bambu_lab", q.brand);
	EXPECT_TRUE(q.material.empty());
	EXPECT_TRUE(q.colors.empty());

	ASSERT_TRUE(parseOFDQuery("ofd:bambu_lab:pla", q));
	EXPECT_EQ("bambu_lab", q.brand);
	EXPECT_EQ("pla", q.material);
	EXPECT_TRUE(q.colors.empty());

	ASSERT_TRUE(parseOFDQuery("ofd:bambu_lab:pla:jade_white,bambu_green,black,red", q));
	EXPECT_EQ("bambu_lab", q.brand);
	EXPECT_EQ("pla", q.material);
	ASSERT_EQ(4u, q.colors.size());
	EXPECT_EQ("jade_white", q.colors[0]);
	EXPECT_EQ("bambu_green", q.colors[1]);
	EXPECT_EQ("black", q.colors[2]);
	EXPECT_EQ("red", q.colors[3]);

	ASSERT_TRUE(parseOFDQuery("ofd: bambu_lab : pla : matte/black , basic/black ", q));
	EXPECT_EQ("bambu_lab", q.brand);
	EXPECT_EQ("pla", q.material);
	ASSERT_EQ(2u, q.colors.size());
	EXPECT_EQ("matte/black", q.colors[0]);
	EXPECT_EQ("basic/black", q.colors[1]);

	EXPECT_FALSE(parseOFDQuery("ofd:", q));
	EXPECT_FALSE(parseOFDQuery("ofd::pla", q));
	EXPECT_FALSE(parseOFDQuery("bambu_lab:pla", q));
}

TEST_F(OpenFilamentDBTest, testParseJsonHelpers) {
	const io::MemoryArchivePtr archive = makeTestArchive();
	core::DynamicArray<OFDBrand> brands;
	ASSERT_TRUE(fetchOFDBrands(archive, brands));
	ASSERT_EQ(2u, brands.size());
	EXPECT_EQ("bambu_lab", brands[0].slug);
	EXPECT_EQ("Bambu Lab", brands[0].name);
	EXPECT_EQ(2, brands[0].materialCount);

	core::DynamicArray<OFDMaterial> materials;
	core::String brandName;
	ASSERT_TRUE(fetchOFDMaterials(archive, "bambu_lab", materials, &brandName));
	EXPECT_EQ("Bambu Lab", brandName);
	ASSERT_EQ(2u, materials.size());
	EXPECT_EQ("PLA", materials[0].slug);
	EXPECT_EQ("PETG", materials[1].slug);

	core::DynamicArray<OFDVariant> plaVariants;
	ASSERT_TRUE(fetchOFDVariants(archive, "bambu_lab", "pla", plaVariants));
	// 4 from basic + 2 valid from matte (invalid skipped, empty_line skipped)
	ASSERT_EQ(6u, plaVariants.size());
	EXPECT_EQ("#9CDBD9", plaVariants[5].colorHex);
	EXPECT_EQ(color::RGBA(0x9C, 0xDB, 0xD9, 0xFF), plaVariants[5].color);
}

TEST_F(OpenFilamentDBTest, testLoadPaletteOrderAndSelection) {
	const io::MemoryArchivePtr archive = makeTestArchive();

	ColorPalette ams;
	ASSERT_TRUE(loadOFDPalette(archive, "ofd:bambu_lab:pla:jade_white,bambu_green,black,red", ams));
	ASSERT_EQ(4u, ams.size());
	EXPECT_EQ(color::RGBA(0xFF, 0xFF, 0xFF, 0xFF), ams.color(0));
	EXPECT_EQ("PLA Basic - Jade White", ams.colorName(0));
	EXPECT_EQ(color::RGBA(0x00, 0xAE, 0x42, 0xFF), ams.color(1));
	EXPECT_EQ("PLA Basic - Bambu Green", ams.colorName(1));
	EXPECT_EQ(color::RGBA(0x00, 0x00, 0x00, 0xFF), ams.color(2));
	EXPECT_EQ("PLA Basic - Black", ams.colorName(2));
	EXPECT_EQ(color::RGBA(0xC1, 0x2E, 0x1F, 0xFF), ams.color(3));
	EXPECT_EQ("PLA Basic - Red", ams.colorName(3));

	// Explicit filament/color qualification selects matte/black instead of basic/black
	ColorPalette qualified;
	ASSERT_TRUE(loadOFDPalette(archive, "ofd:bambu_lab:pla:matte/black,basic/black", qualified));
	ASSERT_EQ(2u, qualified.size());
	EXPECT_EQ(color::RGBA(0x1B, 0x1B, 0x1B, 0xFF), qualified.color(0));
	EXPECT_EQ(color::RGBA(0x00, 0x00, 0x00, 0xFF), qualified.color(1));

	// Resolve brand by display name and load all PLA variants
	ColorPalette byName;
	ASSERT_TRUE(loadOFDPalette(archive, "ofd:Bambu Lab:PLA", byName));
	EXPECT_EQ(6u, byName.size());

	// Load all materials for brand
	ColorPalette allBrand;
	ASSERT_TRUE(loadOFDPalette(archive, "ofd:bambu_lab", allBrand));
	EXPECT_EQ(7u, allBrand.size());

	// Error handling on unknown brand or non-matching colors
	ColorPalette missing;
	EXPECT_FALSE(loadOFDPalette(archive, "ofd:nonexistent_brand:pla", missing));
	EXPECT_FALSE(loadOFDPalette(archive, "ofd:bambu_lab:pla:no_such_color", missing));
}

} // namespace palette
