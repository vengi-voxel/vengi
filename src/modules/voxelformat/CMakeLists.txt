set(LIB voxelformat)

set(EXTERNAL_SRCS
	external/ogt_vox.h
	external/cgltf.h
	external/cgltf_write.h
	external/tiny_obj_loader.h
	external/ufbx.h external/ufbx.c
	external/ufbx_write.h external/ufbx_write.c
	external/libvxl.h external/libvxl.c
)
add_library(${LIB}-external ${EXTERNAL_SRCS})
if (USE_SANITIZERS)
	target_compile_options(${LIB}-external PRIVATE -DUFBX_UBSAN=1)
	set_property(SOURCE external/ufbx_write.c APPEND_STRING PROPERTY COMPILE_FLAGS " -fno-sanitize=all")
endif()
check_c_compiler_flag("-Wno-shadow" C_NO_SHADOW)
if (C_NO_SHADOW)
	foreach (src ${EXTERNAL_SRCS})
		set_property(SOURCE ${src} APPEND_STRING PROPERTY COMPILE_FLAGS " -Wno-shadow")
	endforeach()
endif()
check_c_compiler_flag("-Wno-unused-variable" C_NO_UNUSED_VARIABLE)
if (C_NO_UNUSED_VARIABLE)
	foreach (src ${EXTERNAL_SRCS})
		set_property(SOURCE ${src} APPEND_STRING PROPERTY COMPILE_FLAGS " -Wno-unused-variable")
	endforeach()
endif()

## ufbx_write.c specific flags
check_c_compiler_flag("-Wno-missing-field-initializers" C_NO_MISSING_FIELD_INITIALIZERS)
if (C_NO_MISSING_FIELD_INITIALIZERS)
	foreach (src ${EXTERNAL_SRCS})
		set_property(SOURCE ${src} APPEND_STRING PROPERTY COMPILE_FLAGS " -Wno-missing-field-initializers")
	endforeach()
endif()
check_c_compiler_flag("-Wno-unused-function" C_NO_UNUSED_FUNCTION)
if (C_NO_UNUSED_FUNCTION)
	foreach (src ${EXTERNAL_SRCS})
		set_property(SOURCE ${src} APPEND_STRING PROPERTY COMPILE_FLAGS " -Wno-unused-function")
	endforeach()
endif()
check_c_compiler_flag("-Wno-parentheses" C_NO_PARENTHESES)
if (C_NO_PARENTHESES)
	foreach (src ${EXTERNAL_SRCS})
		set_property(SOURCE ${src} APPEND_STRING PROPERTY COMPILE_FLAGS " -Wno-parentheses")
	endforeach()
endif()
check_c_compiler_flag("-Wno-sign-compare" C_NO_SIGN_COMPARE)
if (C_NO_SIGN_COMPARE)
	foreach (src ${EXTERNAL_SRCS})
		set_property(SOURCE ${src} APPEND_STRING PROPERTY COMPILE_FLAGS " -Wno-sign-compare")
	endforeach()
endif()
check_c_compiler_flag("-Wno-char-subscripts" C_NO_CHAR_SUBSCRIPTS)
if (C_NO_CHAR_SUBSCRIPTS)
	foreach (src ${EXTERNAL_SRCS})
		set_property(SOURCE ${src} APPEND_STRING PROPERTY COMPILE_FLAGS " -Wno-char-subscripts")
	endforeach()
endif()
check_c_compiler_flag("-Wno-missing-braces" C_NO_MISSING_BRACES)
if (C_NO_MISSING_BRACES)
	foreach (src ${EXTERNAL_SRCS})
		set_property(SOURCE ${src} APPEND_STRING PROPERTY COMPILE_FLAGS " -Wno-missing-braces")
	endforeach()
endif()
# end of ufbx_write.c specific flags

foreach (src ${EXTERNAL_SRCS})
	engine_source_optimize(${src})
endforeach()

set(SRCS
	Format.h Format.cpp
	FormatConfig.h FormatConfig.cpp
	FormatThumbnail.h
	Preview.h VolumeFormat.h VolumeFormat.cpp

	private/aceofspades/AoSFormat.h          private/aceofspades/AoSFormat.cpp
	private/aceofspades/AoSVXLFormat.h       private/aceofspades/AoSVXLFormat.cpp
	private/animatoon/AnimaToonFormat.h      private/animatoon/AnimaToonFormat.cpp
	private/anivoxel/AniVoxelFormat.h        private/anivoxel/AniVoxelFormat.cpp
	private/benvoxel/BenVoxelFormat.h        private/benvoxel/BenVoxelFormat.cpp
	private/benvoxel/BenBinary.h             private/benvoxel/BenBinary.cpp
	private/benvoxel/BenJson.h               private/benvoxel/BenJson.cpp
	private/benvoxel/BenShared.h             private/benvoxel/BenShared.cpp
	private/benvoxel/SparseVoxelOctree.h     private/benvoxel/SparseVoxelOctree.cpp
	private/benvoxel/Node.h                  private/benvoxel/Node.cpp
	private/benvoxel/Branch.h                private/benvoxel/Branch.cpp
	private/benvoxel/Leaf.h                  private/benvoxel/Leaf.cpp

	private/binvox/BinVoxFormat.h            private/binvox/BinVoxFormat.cpp
	private/chronovox/CSMFormat.h            private/chronovox/CSMFormat.cpp
	private/commandconquer/HVAFormat.h       private/commandconquer/HVAFormat.cpp
	private/commandconquer/VXLFormat.h       private/commandconquer/VXLFormat.cpp
	private/commandconquer/VXLShared.h       private/commandconquer/VXLShared.cpp
	private/cubeworld/CubFormat.h            private/cubeworld/CubFormat.cpp
	private/cubzh/CubzhShared.h
	private/cubzh/CubzhFormat.h              private/cubzh/CubzhFormat.cpp
	private/cubzh/PCubesFormat.h             private/cubzh/PCubesFormat.cpp
	private/cubzh/CubzhB64Format.h           private/cubzh/CubzhB64Format.cpp
	private/goxel/GoxFormat.h                private/goxel/GoxFormat.cpp
	private/goxel/GoxTxtFormat.h             private/goxel/GoxTxtFormat.cpp
	private/image/AsepriteFormat.h           private/image/AsepriteFormat.cpp
	private/image/PNGFormat.h                private/image/PNGFormat.cpp
	private/image/PxoFormat.h                private/image/PxoFormat.cpp
	private/kenshape/KenShapeFormat.h        private/kenshape/KenShapeFormat.cpp
	private/magicavoxel/XRawFormat.h         private/magicavoxel/XRawFormat.cpp
	private/magicavoxel/TrenchblocksFormat.h private/magicavoxel/TrenchblocksFormat.cpp
	private/magicavoxel/VoxFormat.h          private/magicavoxel/VoxFormat.cpp
	private/magicavoxel/MagicaVoxel.h        private/magicavoxel/MagicaVoxel.cpp
	private/mesh/Autodesk3DSFormat.h         private/mesh/Autodesk3DSFormat.cpp
	private/mesh/BlockbenchFormat.h          private/mesh/BlockbenchFormat.cpp
	private/mesh/CrocotileFormat.h           private/mesh/CrocotileFormat.cpp
	private/mesh/LZUTF8.h                    private/mesh/LZUTF8.cpp
	private/mesh/GodotSceneFormat.h          private/mesh/GodotSceneFormat.cpp
	private/mesh/MeshFormat.h                private/mesh/MeshFormat.cpp
	private/mesh/MeshMaterial.h              private/mesh/MeshMaterial.cpp
	private/mesh/OBJFormat.h                 private/mesh/OBJFormat.cpp
	private/mesh/PLYFormat.h                 private/mesh/PLYFormat.cpp
	private/mesh/STLFormat.h                 private/mesh/STLFormat.cpp
	private/mesh/ThreeMFFormat.h             private/mesh/ThreeMFFormat.cpp
	private/mesh/lego/LegoUtil.h             private/mesh/lego/LegoUtil.cpp
	private/mesh/lego/LDrawFormat.h          private/mesh/lego/LDrawFormat.cpp
	private/mesh/lego/LXFFormat.h            private/mesh/lego/LXFFormat.cpp
	private/mesh/lego/StudioIOFormat.h       private/mesh/lego/StudioIOFormat.cpp
	private/mesh/TextureLookup.h             private/mesh/TextureLookup.cpp
	private/mesh/gis/GMLFormat.h             private/mesh/gis/GMLFormat.cpp
	private/mesh/gis/OSMFormat.h             private/mesh/gis/OSMFormat.cpp
	private/mesh/quake/QuakeBSPFormat.h      private/mesh/quake/QuakeBSPFormat.cpp
	private/mesh/quake/MapFormat.h           private/mesh/quake/MapFormat.cpp
	private/mesh/quake/MD2Format.h           private/mesh/quake/MD2Format.cpp
	private/mesh/quake/MD3Format.h           private/mesh/quake/MD3Format.cpp
	private/mesh/quake/MDLFormat.h           private/mesh/quake/MDLFormat.cpp
	private/mesh/FBXFormat.h                 private/mesh/FBXFormat.cpp
	private/mesh/GLTFFormat.h                private/mesh/GLTFFormat.cpp
	private/mesh/Mesh.h                      private/mesh/Mesh.cpp
	private/mesh/MeshTri.h                   private/mesh/MeshTri.cpp
	private/mesh/Polygon.h                   private/mesh/Polygon.cpp
	private/mesh/PosSampling.h               private/mesh/PosSampling.cpp
	private/minecraft/DatFormat.h            private/minecraft/DatFormat.cpp
	private/minecraft/MCRFormat.h            private/minecraft/MCRFormat.cpp
	private/minecraft/MTSFormat.h            private/minecraft/MTSFormat.cpp
	private/minecraft/SchematicFormat.h      private/minecraft/SchematicFormat.cpp
	private/minecraft/SkinFormat.h           private/minecraft/SkinFormat.cpp
	private/minecraft/MCWorldFormat.h        private/minecraft/MCWorldFormat.cpp
	private/minecraft/MinecraftPaletteMap.h  private/minecraft/MinecraftPaletteMap.cpp
	private/minecraft/NamedBinaryTag.h       private/minecraft/NamedBinaryTag.cpp
	private/minecraft/LuantiWorldEditFormat.h private/minecraft/LuantiWorldEditFormat.cpp
	private/minecraft/schematic/Litematic.cpp private/minecraft/schematic/Litematic.h
	private/minecraft/schematic/Axiom.cpp    private/minecraft/schematic/Axiom.h
	private/minecraft/schematic/Nbt.cpp      private/minecraft/schematic/Nbt.h
	private/minecraft/schematic/Sponge.cpp   private/minecraft/schematic/Sponge.h
	private/minecraft/schematic/Util.cpp     private/minecraft/schematic/Util.h
	private/minecraft/schematic/IntReader.h
	private/minecraft/schematic/IntWriter.h
	private/qubicle/QBTFormat.h              private/qubicle/QBTFormat.cpp
	private/qubicle/QBFormat.h               private/qubicle/QBFormat.cpp
	private/qubicle/QBCLFormat.h             private/qubicle/QBCLFormat.cpp
	private/qubicle/QEFFormat.h              private/qubicle/QEFFormat.cpp
	private/rooms/ThingFormat.h              private/rooms/ThingFormat.cpp
	private/rooms/ThingNodeParser.h          private/rooms/ThingNodeParser.cpp
	private/sandbox/VXAFormat.h              private/sandbox/VXAFormat.cpp
	private/sandbox/VXBFormat.h              private/sandbox/VXBFormat.cpp
	private/sandbox/VXCFormat.h              private/sandbox/VXCFormat.cpp
	private/sandbox/VXMFormat.h              private/sandbox/VXMFormat.cpp
	private/sandbox/VXRFormat.h              private/sandbox/VXRFormat.cpp
	private/sandbox/VXTFormat.h              private/sandbox/VXTFormat.cpp
	private/slab6/KVXFormat.h                private/slab6/KVXFormat.cpp
	private/pnd3d/KVOFormat.h                private/pnd3d/KVOFormat.cpp
	private/slab6/KV6Format.h                private/slab6/KV6Format.cpp
	private/slab6/KFAFormat.h                private/slab6/KFAFormat.cpp
	private/slab6/SLAB6VoxFormat.h           private/slab6/SLAB6VoxFormat.cpp
	private/slab6/SLABShared.h               private/slab6/SLABShared.cpp
	private/spritestack/SpriteStackFormat.h  private/spritestack/SpriteStackFormat.cpp
	private/sproxel/SproxelFormat.h          private/sproxel/SproxelFormat.cpp
	private/starmade/SMFormat.h              private/starmade/SMFormat.cpp
	private/starmade/SMTPLFormat.h           private/starmade/SMTPLFormat.cpp
	private/starmade/SMPalette.h
	private/teardown/TeardownFormat.cpp      private/teardown/TeardownFormat.h
	private/trove/TroveBlueprintFormat.h     private/trove/TroveBlueprintFormat.cpp
	private/veloren/VelorenTerrainFormat.h   private/veloren/VelorenTerrainFormat.cpp
	private/vengi/VENGIFormat.h              private/vengi/VENGIFormat.cpp
	private/voxel3d/V3AFormat.h              private/voxel3d/V3AFormat.cpp
	private/voxelbuilder/VBXFormat.h         private/voxelbuilder/VBXFormat.cpp
	private/voxelcdx/VCdxFormat.h            private/voxelcdx/VCdxFormat.cpp
	private/voxelmax/VMaxFormat.h            private/voxelmax/VMaxFormat.cpp
	private/voxelmax/VMaxCompact.h           private/voxelmax/VMaxCompact.cpp
)
if (USE_OPENUSD)
	find_package(pxr CONFIG REQUIRED)
	set(USD_SOURCES private/mesh/USDArchiveResolver.cpp private/mesh/USDFormat.cpp private/mesh/USDMaterial.cpp)
	list(APPEND SRCS ${USD_SOURCES} private/mesh/USDArchiveResolver.h private/mesh/USDFormat.h private/mesh/USDMaterial.h)
	set_source_files_properties(${USD_SOURCES} PROPERTIES SKIP_PRECOMPILE_HEADERS ON SKIP_UNITY_BUILD_INCLUSION ON)
	if (NOT MSVC)
		# The OpenUSD headers require RTTI and exceptions.
		set_source_files_properties(${USD_SOURCES} PROPERTIES COMPILE_OPTIONS "-frtti;-fexceptions")
	endif()
endif()
engine_add_module(TARGET ${LIB} SRCS ${SRCS} DEPENDENCIES scenegraph metric tinyxml2 json gis ${LIB}-external)
engine_target_link_libraries(TARGET ${LIB} DEPENDENCIES commonlua)
if (USE_OPENUSD)
	target_compile_definitions(${LIB} PRIVATE VOXFORMAT_OPENUSD)
	if (TARGET usd_m)
		target_link_libraries(${LIB} PRIVATE usd_m)
	else()
		target_link_libraries(${LIB} PRIVATE usdGeom usdShade usdSkel usdUtils)
	endif()
endif()

set(TEST_SRCS
	tests/AbstractFormatTest.h tests/AbstractFormatTest.cpp
	tests/AnimaToonFormatTest.cpp
	tests/AniVoxelFormatTest.cpp
	tests/AoSFormatTest.cpp
	tests/AoSVXLFormatTest.cpp
	tests/AsepriteFormatTest.cpp
	tests/PxoFormatTest.cpp
	tests/Autodesk3DSFormatTest.cpp
	tests/BenVoxelFormatTest.cpp
	tests/BinVoxFormatTest.cpp
	tests/BlockbenchFormatTest.cpp
	tests/ConvertTest.cpp
	tests/CrocotileFormatTest.cpp
	tests/FormatPaletteTest.cpp
	tests/FormatConfigTest.cpp
	tests/CSMFormatTest.cpp
	tests/CubFormatTest.cpp
	tests/CubzhFormatTest.cpp
	tests/CubzhB64FormatTest.cpp
	tests/FBXFormatTest.cpp
	tests/GLTFFormatTest.cpp
	tests/GMLFormatTest.cpp
	tests/OSMFormatTest.cpp
	tests/GodotSceneFormatTest.cpp
	tests/GoxFormatTest.cpp
	tests/GoxTxtFormatTest.cpp
	tests/KenShapeFormatTest.cpp
	tests/KVXFormatTest.cpp
	tests/KVOFormatTest.cpp
	tests/KV6FormatTest.cpp
	tests/MapFormatTest.cpp
	tests/MeshFormatTest.cpp
	tests/DatFormatTest.cpp
	tests/MCRFormatTest.cpp
	tests/MD2FormatTest.cpp
	tests/MD3FormatTest.cpp
	tests/MDLFormatTest.cpp
	tests/MTSFormatTest.cpp
	tests/OBJFormatTest.cpp
	tests/PLYFormatTest.cpp
	tests/PNGFormatTest.cpp
	tests/QBTFormatTest.cpp
	tests/QBFormatTest.cpp
	tests/QBCLFormatTest.cpp
	tests/QEFFormatTest.cpp
	tests/QuakeBSPFormatTest.cpp
	tests/SchematicFormatTest.cpp
	tests/SpriteStackFormatTest.cpp
	tests/SproxelFormatTest.cpp
	tests/SkinFormatTest.cpp
	tests/SLABSharedTest.cpp
	tests/SLAB6VoxFormatTest.cpp
	tests/SMFormatTest.cpp
	tests/SMTPLFormatTest.cpp
	tests/STLFormatTest.cpp
	tests/ThreeMFFormatTest.cpp
	tests/LDrawFormatTest.cpp
	tests/LXFFormatTest.cpp
	tests/StudioIOFormatTest.cpp
	tests/LuantiWorldEditFormatTest.cpp
	tests/MeshTriTest.cpp
	tests/TeardownFormatTest.cpp
	tests/TroveBlueprintFormatTest.cpp
	tests/ThingFormatTest.cpp
	tests/V3AFormatTest.cpp
	tests/VBXFormatTest.cpp
	tests/VCdxFormatTest.cpp
	tests/VelorenTerrainFormatTest.cpp
	tests/VolumeFormatTest.cpp
	tests/TrenchblocksFormatTest.cpp
	tests/VoxFormatTest.cpp
	tests/VXBFormatTest.cpp
	tests/VXLFormatTest.cpp
	tests/VXRFormatTest.cpp
	tests/VXMFormatTest.cpp
	tests/VENGIFormatTest.cpp
	tests/VMaxFormatTest.cpp
	tests/XRawFormatTest.cpp

	tests/MinecraftPaletteMapTest.cpp
	tests/NamedBinaryTagTest.cpp
	tests/TextureLookupTest.cpp

	tests/TestHelper.cpp tests/TestHelper.h tests/ValidateFlags.h
	tests/vox_glasses.h
)
set(TEST_FILES
	"tests/godot-animation.tscn"
	"tests/godot-packed.tscn"
	"tests/godot-scene.tscn"
	"tests/godot-scene-current.tscn"
	"tests/vmax-regression.zip"
	"tests/vmax-versions.zip"
	"tests/0voxel.vmax.zip"
	"tests/1voxel.vmax.zip"
	"tests/2voxel.vmax.zip"
	"tests/5voxel.vmax.zip"
	"tests/Beacon.vmax.zip"
	"tests/Beacon-compact.vmax.zip"
	"tests/8ontop.vox"
	"tests/8ontop.vengi"
	"tests/aceofspades.vxl"
	"tests/ambient-occlusion.vengi"
	"tests/Anima Toon anim.scn"
	"tests/Anima Toon.scn"
	"tests/ascii.ply"
	"tests/ascii.stl"
	"tests/bat_anim.vengi"
	"tests/blockbench_meshtypes.bbmodel"
	"tests/bug393.obj"
	"tests/cc.hva"
	"tests/ldraw-simple.ldr"
	"tests/ldraw-simple.mpd"
	"tests/lxf-simple.lxfml"
	"tests/lxf-two-parts.lxfml"
	"tests/lxf-rot-y90.lxfml"
	"tests/lxf-light1.lxfml"
	"tests/parts/3001.dat"
	"tests/parts/3062.dat"
	"tests/parts/2566.dat"
	"tests/parts/32064.dat"
	"testio/studioio-encrypted.io"
	"tests/cc.vxl"
	"tests/bug636/legs.vxl"
	"tests/bug636/legs.hva"
	"tests/chr_knight.fbx"
	"tests/chr_knight.gox"
	"tests/gox-shape-3-layers.gox"
	"tests/chr_knight.qb"
	"tests/chr_knight.qbcl"
	"tests/chr_oldman.vengi"
	"tests/chr_oldman.gltf"
	"tests/chronovox-studio.csm"
	"tests/crabby.qbcl"
	"tests/crabby.vox"
	"tests/cube.mtl"
	"tests/cube.obj"
	"tests/cube.ply"
	"tests/cube.stl"
	"tests/cube.vengi"
	"tests/cubictest.vox"
	"tests/chunkveloren.dat"
	"tests/cw.cub"
	"tests/e2de1723/Content (1).vxm"
	"tests/e2de1723/Content.vxm"
	"tests/e2de1723/e2de1723.Idle.vxa"
	"tests/e2de1723/e2de1723.vxr"
	"tests/female_template_head_4_10.bbmodel"
	"tests/fuel_can.md2"
	"tests/fuel_can.png"
	"tests/giant_dinosaur/Head_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/Hip_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/L_Arm_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/L_Foot_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/L_ForeArm_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/L_Hand_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/L_Leg_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/L_Thigh_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/Mouth_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/Neck_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/R_Arm_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/Reptiles_Biped_Giant_Dinossaur_V2.Attack 01.vxa"
	"tests/giant_dinosaur/Reptiles_Biped_Giant_Dinossaur_V2.Death 01.vxa"
	"tests/giant_dinosaur/Reptiles_Biped_Giant_Dinossaur_V2.Death Pose 01.vxa"
	"tests/giant_dinosaur/Reptiles_Biped_Giant_Dinossaur_V2.Eat 01.vxa"
	"tests/giant_dinosaur/Reptiles_Biped_Giant_Dinossaur_V2.Eat 02.vxa"
	"tests/giant_dinosaur/Reptiles_Biped_Giant_Dinossaur_V2.Get Hit 01.vxa"
	"tests/giant_dinosaur/Reptiles_Biped_Giant_Dinossaur_V2.Idle 01.vxa"
	"tests/giant_dinosaur/Reptiles_Biped_Giant_Dinossaur_V2.Run 01.vxa"
	"tests/giant_dinosaur/Reptiles_Biped_Giant_Dinossaur_V2.vxr"
	"tests/giant_dinosaur/Reptiles_Biped_Giant_Dinossaur_V2.Walk 01.vxa"
	"tests/giant_dinosaur/R_Foot_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/R_ForeArm_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/R_Hand_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/R_Leg_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/Tail1_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/Tail2_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/Tail3_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/Tail4_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/Torax1_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/giant_dinosaur/Torax2_Reptiles_Biped_Medium_Dinosaur.vxm"
	"tests/glTF/BoxAnimated.glb"
	"tests/glTF/cube/Cube_BaseColor.png"
	"tests/glTF/cube/Cube.bin"
	"tests/glTF/cube/Cube.gltf"
	"tests/glTF/cube/Cube_MetallicRoughness.png"
	"tests/glTF/lantern/Lantern_baseColor.png"
	"tests/glTF/lantern/Lantern.bin"
	"tests/glTF/lantern/Lantern_emissive.png"
	"tests/glTF/lantern/Lantern.gltf"
	"tests/glTF/lantern/Lantern_normal.png"
	"tests/glTF/lantern/Lantern_roughnessMetallic.png"
	"tests/bridge-gml/Modellbahnbruecke-LoD3-V03.gml"
	"tests/bridge-gml/textures/Bruecke-Beton.jpg"
	"tests/bridge-gml/textures/Bruecke-Schotter.jpg"
	"tests/bridge-gml/textures/Bruecken-Metall.jpg"
	"tests/bridge-gml/textures/Metal_Rusted.jpg"
	"tests/bridge-gml/textures/Metal_Steel_Textured.jpg"
	"tests/gun.3ds"
	"tests/hmec.hva"
	"tests/hmec.vxl"
	"tests/Isanth_Type-Zero_Bc.sment"
	"tests/kvx_save.qb"
	"tests/libresprite.ase"
	"tests/libresprite.aseprite"
	"tests/pixelorama.pxo"
	"tests/loy_s_goodies_female_template.bbmodel"
	"tests/loy_s_goodies_female_template_5_0_3.bbmodel"
	"tests/loy_s_goodies_female_template_5_0_3.glb"
	"tests/magicavoxel.vox"
	"tests/minecraft_110.mca"
	"tests/minecraft_113.mca"
	"tests/minecraft-skin.png"
	"tests/minecraft-skin.vengi"
	"tests/palette-nippon.png"
	"tests/particubes.pcubes"
	"tests/qubicle.qb"
	"tests/qubicle.qbcl"
	"tests/qubicle.qbt"
	"tests/qubicle.qef"
	"tests/r.0.-2.mca"
	"tests/r.0.-2.qb"
	"tests/regions.litematic"
	"tests/rgb.csv"
	"tests/rgb.cub"
	"tests/rgb.gltf"
	"tests/rgb.gox"
	"tests/rgb.qb"
	"tests/rgb.qbcl"
	"tests/rgb.qef"
	"tests/rgb_small.cub"
	"tests/rgb_small.qb"
	"tests/rgb_small.qbcl"
	"tests/rgb_small.qbt"
	"tests/rgb_small.vox"
	"tests/rgb_small.vxm"
	"tests/rgb.vox"
	"tests/rgb.vxl"
	"tests/rgb.vxm"
	"tests/robo.qb"
	"tests/robo.vox"
	"tests/robo.voxa"
	"tests/sandbox-block2.vxb"
	"tests/save_2022_Mar_09_13_43_20_Anima Toon.pscn"
	"tests/save_2022_Mar_09_13_43_20_Anima Toon.scn"
	"tests/Screenshot_2022_Mar_09_13_43_20.png"
	"tests/slab6_vox_test.kv6"
	"tests/slab6_vox_test.kvx"
	"tests/slab6_vox_test.vox"
	"tests/sora.ben"
	"tests/sora.ben.json"
	"tests/spritestack.zip"
	"tests/spritestack-spritesheet.zip"
	"tests/sylvie/02.ase"
	"tests/sylvie/404.ase"
	"tests/sylvie/46.ase"
	"tests/sylvie/line.ase"
	"tests/sylvie/mapmenu.ase"
	"tests/teardown.vox"
	"tests/test2.kv6"
	"tests/test2.vxm"
	"tests/testao.vox"
	"tests/test.binvox"
	"tests/test-fillplane.png"
	"tests/test.gox"
	"tests/test-heightmap-dm.png"
	"tests/test-heightmap.png"
	"tests/test.kenshape"
	"tests/test.kv6"
	"tests/testkv6-multiple-slots.vengi"
	"tests/test.kvx"
	"tests/test.litematic"
	"tests/testload.qef"
	"tests/test.map"
	"tests/test-uforadiant.map"
	"tests/test-uforadiant2.map"
	"tests/test-uforadiant-tri.map"
	"tests/test_material.vox"
	"tests/testrooms.node"
	"tests/test-transform.vmax.zip"
	"tests/test-transform.vox"
	"tests/test.vxm"
	"tests/Untitled.vcdx"
	"tests/Untitled.vox"
	"tests/ufoai.bsp"
	"tests/vox_character.vox"
	"tests/vox_character.vengi"
	"tests/voxelbuilder.vbx"
	"tests/vox_glasses.vox"
	"tests/voxlap5.kv6"
	"tests/vox-to-kv6-broken.vox"
	"voxedit/chr_knight.vengi"
	"voxedit/chr_knight2.vengi"
	"voxedit/aquarium.vengi"
)

gtest_suite_begin(tests-${LIB} TEMPLATE ${ROOT_DIR}/src/modules/core/tests/main.cpp.in)
if (USE_OPENUSD)
	list(APPEND TEST_SRCS tests/USDFormatTest.cpp)
	list(APPEND TEST_FILES tests/usd-reference.usda tests/usd-mesh.usda tests/usd-materials.usda tests/usd-skin.usda)
endif()
gtest_suite_sources(tests-${LIB} ${TEST_SRCS})
gtest_suite_files(tests-${LIB} ${TEST_FILES})
gtest_suite_deps(tests-${LIB} ${LIB} test-app video sceneruntime)
gtest_suite_end(tests-${LIB})
set(BENCHMARK_FILES
	tests/glTF/lantern/Lantern.gltf
	tests/glTF/lantern/Lantern.bin
	tests/glTF/lantern/Lantern_baseColor.png
	tests/glTF/lantern/Lantern_emissive.png
	tests/glTF/lantern/Lantern_normal.png
	tests/glTF/lantern/Lantern_roughnessMetallic.png
	tests/minecraft_110.mca
	tests/chr_knight.fbx
	tests/chr_knight.qb
	tests/chr_knight.qbcl
	tests/chr_knight.gox
	tests/gox-shape-3-layers.gox
	tests/5voxel.vmax.zip
	tests/test.map
	voxedit/chr_knight.vengi
)

if (USE_BENCHMARKS)
	set(BENCHMARK_SRCS
		benchmarks/MeshFormatBenchmark.cpp
		benchmarks/MeshTriBenchmark.cpp
		benchmarks/VolumeFormatBenchmark.cpp
	)
	engine_add_executable(TARGET benchmarks-${LIB} FILES ${BENCHMARK_FILES} SRCS ${BENCHMARK_SRCS} NOINSTALL)
	engine_target_link_libraries(TARGET benchmarks-${LIB} DEPENDENCIES benchmark-app ${LIB})
endif()
