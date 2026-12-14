#include <gtest/gtest.h>
#include "io/FormatDescription.h"
#include "core/FourCC.h"

namespace io {

class FormatDescriptionTest: public testing::Test {
};

TEST_F(FormatDescriptionTest, testIsA) {
	EXPECT_TRUE(isA("image.png", io::format::images()));
	EXPECT_FALSE(isA("something.else", io::format::lua()));
}

TEST_F(FormatDescriptionTest, testAudioFormats) {
	const FormatDescription *audio = format::audio();
	EXPECT_EQ(&audio[0], getDescription("sound.WAV", FourCC('R', 'I', 'F', 'F'), audio));
	EXPECT_EQ(&audio[1], getDescription("sound.oga", FourCC('O', 'g', 'g', 'S'), audio));
	EXPECT_EQ(nullptr, getDescription("video.avi", FourCC('R', 'I', 'F', 'F'), audio));
	EXPECT_EQ("audio/wav", audio[0].mimeType());
	EXPECT_EQ("audio/ogg", audio[1].mimeType());
}

TEST_F(FormatDescriptionTest, testCompoundExtensionPriority) {
	const FormatDescription formats[] = {
		{"Generic ZIP", "", {"zip"}, {}, FORMAT_FLAG_SAVE},
		{"VoxelMax", "", {"vmax.zip", "vmax", "vmaxb"}, {}, FORMAT_FLAG_SAVE},
		FormatDescription::END
	};
	for (const char *filename : {"scene.vmax.zip", "scene.rev2.vmax.zip", "some.dir/SCENE.VMAX.ZIP"}) {
		SCOPED_TRACE(filename);
		EXPECT_EQ("vmax.zip", getFormatExtension(filename, formats));
		EXPECT_EQ(&formats[1], getDescription(filename, 0u, formats));
		EXPECT_TRUE(isA(filename, formats[1]));
		EXPECT_TRUE(isA(filename, formats));
	}
	EXPECT_EQ("zip", getFormatExtension("plain.zip", formats));
	EXPECT_EQ(&formats[0], getDescription("plain.zip", 0u, formats));
	EXPECT_EQ(nullptr, getDescription("unknown.ext", 0u, formats));
	EXPECT_FALSE(isA("unknown.ext", formats));
	EXPECT_TRUE(isA("dotted.name.vmax", formats));
}

TEST_F(FormatDescriptionTest, testIsImage) {
	ASSERT_TRUE(isImage("foobar.PNG"));
	ASSERT_TRUE(isImage("foobar.png"));
	ASSERT_FALSE(isImage("foobar.foo"));
}

TEST_F(FormatDescriptionTest, testCreateGroupPattern) {
	const FormatDescription desc[] = {
		{"Portable Network Graphics", "", {"png"}, {}, 0u},
		{"JPEG", "", {"jpeg", "jpg"}, {}, 0u},
		{"Portable Anymap", "", {"pnm"}, {}, 0u},
		{"Qubicle Binary", "", {"qb"}, {}, 0u},
		{"MagicaVoxel", "", {"vox"}, {}, 0u},
		{"Qubicle Binary Tree", "", {"qbt"}, {}, 0u},
		{"Qubicle Project", "", {"qbcl"}, {}, 0u},
		{"Sandbox VoxEdit Tilemap", "", {"vxt"}, {}, 0u},
		{"Sandbox VoxEdit Collection", "", {"vxc"}, {}, 0u},
		{"Sandbox VoxEdit Model", "", {"vxm"}, {}, 0u},
		{"Sandbox VoxEdit Hierarchy", "", {"vxr"}, {}, 0u},
		{"BinVox", "", {"binvox"}, {}, 0u},
		{"Goxel", "", {"gox"}, {}, 0u},
		{"CubeWorld", "", {"cub"}, {}, 0u},
		{"Minecraft region", "", {"mca", "mcr"}, {}, 0u},
		{"Minecraft level dat", "", {"dat"}, {}, 0u},
		{"Minecraft schematic", "", {"schematic", "schem", "nbt", "litematic"}, {}, 0u},
		{"Sproxel csv", "", {"csv"}, {}, 0u},
		{"Wavefront Object", "", {"obj"}, {}, 0u},
		{"GL Transmission Format", "", {"gltf", "glb"}, {}, 0u},
		{"Standard Triangle Language", "", {"stl"}, {}, 0u},
		{"Build engine", "", {"kvx"}, {}, 0u},
		{"AceOfSpades", "", {"kv6"}, {}, 0u},
		{"Tiberian Sun", "", {"vxl"}, {}, 0u},
		{"AceOfSpades", "", {"vxl"}, {}, 0u},
		{"Qubicle Exchange", "", {"qef"}, {}, 0u},
		{"Chronovox", "", {"csm"}, {}, 0u},
		{"Nicks Voxel Model", "", {"nvm"}, {}, 0u},
		{"SLAB6 vox", "", {"vox"}, {}, 0u},
		FormatDescription::END
	};
	core::DynamicArray<io::FormatDescription> groups;
	createGroupPatterns(desc, groups);
	ASSERT_EQ(5u, groups.size()) << "Unexpected amount of groups: " << groups.size();
	EXPECT_EQ("AceOfSpades", groups[0].name);
	EXPECT_EQ("kv6", groups[0].exts[0]);
	EXPECT_EQ("vxl", groups[0].exts[1]);
	EXPECT_EQ("Minecraft", groups[1].name);
	EXPECT_EQ("dat", groups[1].exts[0]);
	EXPECT_EQ("mca", groups[1].exts[1]);
	EXPECT_EQ("mcr", groups[1].exts[2]);
	EXPECT_EQ("Portable", groups[2].name);
	EXPECT_EQ("pnm", groups[2].exts[0]);
	EXPECT_EQ("png", groups[2].exts[1]);
	EXPECT_EQ("Qubicle", groups[3].name);
	EXPECT_EQ("qb", groups[3].exts[0]);
	EXPECT_EQ("qbt", groups[3].exts[1]);
	EXPECT_EQ("qef", groups[3].exts[2]);
}

TEST_F(FormatDescriptionTest, testConvertToAllFilePattern) {
	const FormatDescription desc[] = {
		{"Portable Network Graphics", "", {"png"}, {}, 0u},
		{"JPEG", "", {"jpeg", "jpg"}, {}, 0u},
		{"Portable Anymap", "", {"pnm"}, {}, 0u},
		FormatDescription::END
	};
	const core::String &all = convertToAllFilePattern(desc);
	ASSERT_EQ("*.png,*.jpeg,*.jpg,*.pnm", all);
}

TEST_F(FormatDescriptionTest, testMimeType) {
	const FormatDescription kens{"Ken's Voxel Octree", "", {"kvo"}, {}, 0u};
	EXPECT_EQ("application/x-kens-voxel-octree", kens.mimeType());

	const FormatDescription paint{"Paint.NET Palette", "", {"txt"}, {}, 0u};
	EXPECT_EQ("application/x-paint-net-palette", paint.mimeType());

	const FormatDescription parens{"Luanti (Minetest)", "", {"mts"}, {}, 0u};
	EXPECT_EQ("application/x-luanti-minetest", parens.mimeType());

	const FormatDescription colon{"UFO:Alien Invasion", "", {"bsp"}, {}, 0u};
	EXPECT_EQ("application/x-ufo-alien-invasion", colon.mimeType());

	const FormatDescription dotted{"Rooms.xyz Thing", "", {"thing"}, {}, 0u};
	EXPECT_EQ("application/x-rooms-xyz-thing", dotted.mimeType());

	const FormatDescription explicitType{"Wavefront Object", "text/plain", {"obj"}, {}, 0u};
	EXPECT_EQ("text/plain", explicitType.mimeType());

	const FormatDescription vendor{"Photoshop", "image/vnd.adobe.photoshop", {"psd"}, {}, 0u};
	EXPECT_EQ("image/vnd.adobe.photoshop", vendor.mimeType());

	const FormatDescription multi{"GL Transmission Format", "model/gltf+json;model/gltf-binary", {"gltf", "glb"}, {}, 0u};
	EXPECT_EQ("model/gltf+json", multi.mimeType());
	const core::DynamicArray<core::String> &multiList = multi.mimeTypes();
	ASSERT_EQ(2u, multiList.size());
	EXPECT_EQ("model/gltf+json", multiList[0]);
	EXPECT_EQ("model/gltf-binary", multiList[1]);

	const core::DynamicArray<core::String> &singleList = kens.mimeTypes();
	ASSERT_EQ(1u, singleList.size());
	EXPECT_EQ("application/x-kens-voxel-octree", singleList[0]);

	const core::DynamicArray<core::String> &vendorList = vendor.mimeTypes();
	ASSERT_EQ(1u, vendorList.size());
	EXPECT_EQ("image/vnd.adobe.photoshop", vendorList[0]);

	EXPECT_TRUE(isSharedSystemMime("text/plain"));
	EXPECT_TRUE(isSharedSystemMime("image/png"));
	EXPECT_FALSE(isSharedSystemMime("model/stl"));
	EXPECT_FALSE(isSharedSystemMime("application/x-vengi"));
}

TEST_F(FormatDescriptionTest, testUti) {
	const core::String prefix = "com.github.vengi";

	const FormatDescription vengi{"Vengi", "", {"vengi"}, {}, 0u};
	EXPECT_EQ("com.github.vengi.vengi", vengi.uti(prefix));

	const FormatDescription kens{"Ken's Voxel Octree", "", {"kvo"}, {}, 0u};
	EXPECT_EQ("com.github.vengi.kens-voxel-octree", kens.uti(prefix));

	const FormatDescription aseprite{"aseprite", "image/aseprite", {"aseprite", "ase"}, {}, 0u};
	EXPECT_EQ("com.github.vengi.aseprite", aseprite.uti(prefix));

	// Shared system mimes must not become public.* claims - derive from the format name.
	const FormatDescription obj{"Wavefront Object", "text/plain", {"obj"}, {}, 0u};
	EXPECT_EQ("com.github.vengi.wavefront-object", obj.uti(prefix));

	const FormatDescription png{"Portable Network Graphics", "image/png", {"png"}, {}, 0u};
	EXPECT_EQ("com.github.vengi.portable-network-graphics", png.uti(prefix));
}

TEST_F(FormatDescriptionTest, testConvertToFilePattern) {
	const FormatDescription desc1 = {"Name", "", {"ext1"}, {}, 0u};
	const FormatDescription desc2 = {"Name", "", {"ext1", "ext2"}, {}, 0u};

	ASSERT_EQ("Name (*.ext1)", convertToFilePattern(desc1));
	ASSERT_EQ("Name (*.ext1,*.ext2)", convertToFilePattern(desc2));
}

TEST_F(FormatDescriptionTest, testGetDescriptionResolvesGroupFilter) {
	const FormatDescription formats[] = {
		{"Minecraft region", "", {"mca", "mcr"}, {}, 0u},
		{"Minecraft level dat", "", {"dat"}, {}, 0u},
		{"Minecraft schematic", "", {"schematic", "schem", "nbt", "litematic"}, {}, 0u},
		FormatDescription::END
	};
	core::DynamicArray<io::FormatDescription> groups;
	createGroupPatterns(formats, groups);
	ASSERT_FALSE(groups.empty());
	ASSERT_EQ("Minecraft", groups[0].name);
	ASSERT_TRUE((groups[0].flags & FORMAT_FLAG_GROUP) != 0u);

	io::FileDescription fileDesc;
	fileDesc.set("world/r.0.0.mca", &groups[0]);
	const io::FormatDescription *resolved = getDescription(fileDesc, 0u, formats);
	ASSERT_NE(nullptr, resolved);
	EXPECT_EQ("Minecraft region", resolved->name);

	const FormatDescription concrete = formats[0];
	fileDesc.set("world/r.0.0.mca", &concrete);
	resolved = getDescription(fileDesc, 0u, formats);
	ASSERT_NE(nullptr, resolved);
	EXPECT_EQ(&fileDesc.desc, resolved);
	EXPECT_EQ("Minecraft region", resolved->name);
}

}
