/**
 * @file
 */

#pragma once

namespace cfg {

constexpr const char *ClientMouseRotationSpeed = "cl_cammouserotspeed";
constexpr const char *ClientVSync = "cl_vsync";
constexpr const char *ClientDebugSeverity = "cl_debugseverity";
constexpr const char *ClientMultiSampleSamples = "cl_multisamplesamples";
constexpr const char *ClientMultiSampleBuffers = "cl_multisamplebuffers";
constexpr const char *ClientShadowMapSize = "cl_shadowmapsize";
constexpr const char *ClientShadowCascades = "cl_shadowcascades";
constexpr const char *RenderBackend = "r_renderer";
constexpr const char *ClientOpenGLVersion = "cl_openglversion";
constexpr const char *ClientRenderUI = "cl_renderui";
constexpr const char *ClientWindowDisplay = "cl_display";
constexpr const char *ClientWindowHighDPI = "cl_highdpi";
constexpr const char *ClientGamma = "cl_gamma";
constexpr const char *ClientLocalShadows = "cl_localshadows";
constexpr const char *ClientShadowMap = "cl_shadowmap";
constexpr const char *ClientBloom = "cl_bloom";
constexpr const char *ClientBloomPasses = "cl_bloom_passes";
constexpr const char *ClientCameraMinZoom = "cl_camminzoom";
constexpr const char *ClientCameraMaxZoom = "cl_cammaxzoom";
constexpr const char *ClientCameraZoomSpeed = "cl_camzoomspeed";
constexpr const char *ClientCameraMovementSpeed = "cl_cammovementspeed";
constexpr const char *ClientDebugShadowMapCascade = "cl_debug_cascade";
constexpr const char *ClientDebugShadow = "cl_debug_shadow";

constexpr const char *UIShowMetrics = "ui_showmetrics";
constexpr const char *UIShowConsole = "ui_showconsole";
constexpr const char *UIFontSize = "ui_fontsize";
constexpr const char *UIKeyMap = "ui_keymap";
constexpr const char *UILastDirectory = "ui_lastdirectory";
constexpr const char *UILastFilterSave = "ui_lastfiltersave";
constexpr const char *UILastFilterOpen = "ui_lastfilteropen";
constexpr const char *UIStyle = "ui_style";
constexpr const char *AssetPanelLocalDirectory = "ui_assetlocaldirectory";

// filedialog
constexpr const char *UIFileDialogShowHidden = "ui_filedialogshowhidden";
constexpr const char *UIFileDialogModelPreview = "ui_filedialogmodelpreview";
constexpr const char *UIFileDialogLastFile = "ui_filedialoglastfile";
constexpr const char *UIFileDialogLastFiles = "ui_filedialoglastfiles";
constexpr const char *UINotifyDismissMillis = "ui_notifydismiss";
constexpr const char *UIMultiMonitor = "ui_multimonitor";
constexpr const char *UIBookmarks = "ui_bookmarks";

// ImGui Test Engine
constexpr const char *UITestFilter = "ui_testfilter";

constexpr const char *HttpConnectTimeout = "http_connecttimeout";
constexpr const char *HttpTimeout = "http_timeout";
constexpr const char *HttpConnectTimeoutAssets = "http_connecttimeout_assets";
constexpr const char *HttpTimeoutAssets = "http_timeout_assets";

constexpr const char *RenderCullNodes = "r_cullnodes";
constexpr const char *RenderVoxelBVH = "r_voxelbvh";
constexpr const char *RenderRaycast = "r_raycast";
constexpr const char *RenderLod = "r_lod";
constexpr const char *RenderOutline = "r_renderoutline";
constexpr const char *RenderSelectionTint = "r_selectiontint";
constexpr const char *RenderNormals = "r_normals";
constexpr const char *RenderToneMapping = "r_tonemapping";
constexpr const char *RenderCheckerBoard = "r_checkerboard";
constexpr const char *RenderMaxAnisotropy = "r_maxanisotropy";

// The size of the mesh chunk
constexpr const char *VoxelMeshSize = "voxel_meshsize";
constexpr const char *VoxelMeshMode = "voxel_meshmode";
// Mesh allocation strategy - see voxel::MeshAllocStrategy enum
constexpr const char *VoxelMeshAlloc = "voxel_meshalloc";
// Crop volumes to tight bounds on load (saves memory but limits editing)
constexpr const char *VoxelCropOnLoad = "voxel_croponload";
// Reuse identical color patches in the greedy texture atlas
constexpr const char *VoxelTextureDedupe = "voxel_texture_dedupe";

constexpr const char *CoreMaxFPS = "core_maxfps";
constexpr const char *CoreLogLevel = "core_loglevel";
constexpr const char *CorePath = "core_path";
constexpr const char *CoreColorReduction = "core_colorreduction";
constexpr const char *CoreLanguage = "core_language";

constexpr const char *AppPipe = "app_pipe";
constexpr const char *AppHomePath = "app_homepath";
constexpr const char *AppVersion = "app_version";
constexpr const char *AppUserName = "app_username";

constexpr const char *MetricPort = "metric_port";
constexpr const char *MetricHost = "metric_host";
constexpr const char *MetricJsonUrl = "metric_json_url";
constexpr const char *MetricFlavor = "metric_flavor";
constexpr const char *MetricUUID = "metric_uuid";
constexpr const char *HighscoreUrl = "highscore_url";

constexpr const char *VoxelPalette = "palette";
constexpr const char *NormalPalette = "normalpalette";

constexpr const char *PalformatRGB6Bit = "palformat_rgb6bit";
constexpr const char *PalformatMaxSize = "palformat_maxsize";
constexpr const char *PalformatGimpRGBA = "palformat_gimprgba";

constexpr const char *VoxformatMeshMode = "voxformat_meshmode";
constexpr const char *ImageDepthFactor2D = "image_depthfactor2d";
constexpr const char *ImageBackground = "image_background";
constexpr const char *ImageWidth = "image_width";
constexpr const char *ImageHeight = "image_height";
constexpr const char *ImageUpScale = "image_upscale";
constexpr const char *ImageIsometric = "image_isometric";
constexpr const char *ImageIsoShading = "image_iso_shading";
constexpr const char *ImageIsoNormals = "image_iso_normals";
constexpr const char *ImageIsoMaterials = "image_iso_materials";
constexpr const char *ImageIsoTransparency = "image_iso_transparency";
constexpr const char *ImageIsoOutline = "image_iso_outline";
constexpr const char *ImageIsoOutlineColor = "image_iso_outline_color";
constexpr const char *VoxelCreatePalette = "voxformat_createpalette";
constexpr const char *VoxformatMergequads = "voxformat_mergequads";
constexpr const char *VoxformatReusevertices = "voxformat_reusevertices";
constexpr const char *VoxformatAmbientocclusion = "voxformat_ambientocclusion";
constexpr const char *VoxformatRGBFlattenFactor = "voxformat_rgbflattenfactor";
constexpr const char *VoxformatRGBWeightedAverage = "voxformat_rgbweightedaverage";
constexpr const char *VoxformatTargetColors = "voxformat_targetcolors";
constexpr const char *VoxformatScale = "voxformat_scale";
constexpr const char *VoxformatSaveVisibleOnly = "voxformat_savevisibleonly";
constexpr const char *VoxformatMerge = "voxformat_merge";
constexpr const char *VoxformatEmptyPaletteIndex = "voxformat_emptypaletteindex";
constexpr const char *VoxformatScaleX = "voxformat_scale_x";
constexpr const char *VoxformatScaleY = "voxformat_scale_y";
constexpr const char *VoxformatScaleZ = "voxformat_scale_z";
constexpr const char *VoxformatQuads = "voxformat_quads";
constexpr const char *VoxformatWithColor = "voxformat_withcolor";
constexpr const char *VoxformatWithNormals = "voxformat_withnormals";
constexpr const char *VoxformatWithVoxelNormals = "voxformat_withvoxelnormals";
constexpr const char *VoxformatWithMaterials = "voxformat_withmaterials";
constexpr const char *VoxformatColorAsFloat = "voxformat_colorasfloat";
constexpr const char *VoxformatWithtexcoords = "voxformat_withtexcoords";
constexpr const char *VoxformatPointCloud = "voxformat_pointcloud";
constexpr const char *VoxformatPointCloudSize = "voxformat_pointcloudsize";
constexpr const char *VoxformatTransform = "voxformat_transform_mesh";
constexpr const char *VoxformatFixTJunctions = "voxformat_fixtjunctions";
constexpr const char *VoxformatMeshOptimize = "voxformat_mesh_optimize";
constexpr const char *VoxformatMeshSimplify = "voxformat_mesh_simplify";
constexpr const char *VoxformatMeshSimplifyRatio = "voxformat_mesh_simplify_ratio";
constexpr const char *VoxformatFillHollow = "voxformat_fillhollow";
constexpr const char *VoxformatVoxelizeMode = "voxformat_voxelizemode";
constexpr const char *VoxformatVoxelizeChunked = "voxformat_voxelize_chunked";
constexpr const char *VoxformatVoxelizeChunkSize = "voxformat_voxelize_chunksize";
constexpr const char *VoxformatVoxelSize = "voxformat_voxelsize";
constexpr const char *VoxformatQBTPaletteMode = "voxformat_qbtpalettemode";
constexpr const char *VoxformatQBTMergeCompounds = "voxformat_qbtmergecompounds";
constexpr const char *VoxformatVOXCreateLayers = "voxformat_voxcreatelayers";
constexpr const char *VoxformatVOXCreateGroups = "voxformat_voxcreategroups";
constexpr const char *VoxformatVOXAnimAsNodes = "voxformat_voxanimasnodes";
constexpr const char *VoxformatMVApplyTransform = "voxformat_mvapplytransform";
constexpr const char *VoxformatVXLLoadHVA = "voxformat_vxlloadhva";
constexpr const char *VoxformatKV6LoadKFA = "voxformat_kv6loadkfa";
constexpr const char *VoxformatQBSaveLeftHanded = "voxformat_qbsavelefthanded";
constexpr const char *VoxformatQBSaveCompressed = "voxformat_qbsavecompressed";
constexpr const char *VoxformatGLTF_KHR_materials_pbrSpecularGlossiness = "voxformat_gltf_khr_materials_pbrspecularglossiness";
constexpr const char *VoxformatGLTF_KHR_materials_specular = "voxformat_gltf_khr_materials_specular";
constexpr const char *VoxformatGodotProject = "voxformat_godotproject";
constexpr const char *Voxformat3MFVolumetric = "voxformat_3mfvolumetric";
constexpr const char *Voxformat3MFOmitTransparent = "voxformat_3mfomittransparent";
constexpr const char *Voxformat3MFSplitByColor = "voxformat_3mfsplitbycolor";
constexpr const char *VoxformatImageVolumeMaxDepth = "voxformat_imagevolumemaxdepth";
constexpr const char *VoxformatImageHeightmapMinHeight = "voxformat_imageheightmapminheight";
constexpr const char *VoxformatImageVolumeBothSides = "voxformat_imagevolumebothsides";
constexpr const char *VoxformatImageImportType = "voxformat_imageimporttype";
constexpr const char *VoxformatImageSliceOffsetAxis = "voxformat_imagesliceoffsetaxis";
constexpr const char *VoxformatImageSliceOffset = "voxformat_imagesliceoffset";
constexpr const char *VoxformatImageSaveType = "voxformat_imagesavetype";
constexpr const char *VoxformatTexturePath = "voxformat_texturepath";
constexpr const char *VoxformatSchematicType = "voxformat_schematictype";
constexpr const char *VoxformatBinvoxVersion = "voxformat_binvoxversion";
constexpr const char *VoxformatSkinApplyTransform = "voxformat_skinapplytransform";
constexpr const char *VoxformatSkinAddGroups = "voxformat_skinaddgroups";
constexpr const char *VoxformatSkinMergeFaces = "voxformat_skinmergefaces";
constexpr const char *VoxformatMCSeparateWater = "voxformat_mcseparatewater";
constexpr const char *VoxformatMCMergeRegions = "voxformat_mcmergeregions";
constexpr const char *VoxformatMCLoadRadius = "voxformat_mcloadradius";
constexpr const char *VoxformatMCLoadRegion = "voxformat_mcloadregion";
constexpr const char *VoxformatGMLRegion = "voxformat_gmlregion";
constexpr const char *VoxformatGMLFilenameFilter = "voxformat_gmlfilenamefilter";
constexpr const char *VoxformatOSMURL = "voxformat_osmurl";
constexpr const char *VoxformatOSMMetersPerVoxel = "voxformat_osmmeterspervoxel";
constexpr const char *VoxformatOSMMergeTerrain = "voxformat_osmmergeterrain";
constexpr const char *VoxformatLDrawDir = "voxformat_ldrawdir";

constexpr const char *PathTracerSamples = "pathtracer_samples";
constexpr const char *PathTracerBounces = "pathtracer_bounces";
constexpr const char *PathTracerSamplesThisPass = "pathtracer_samplesthispass";
constexpr const char *PathTracerResolution = "pathtracer_resolution";
constexpr const char *PathTracerExposure = "pathtracer_exposure";
constexpr const char *PathTracerToneMapping = "pathtracer_tonemapping";
constexpr const char *PathTracerContrast = "pathtracer_contrast";
constexpr const char *PathTracerSaturation = "pathtracer_saturation";
constexpr const char *PathTracerVignette = "pathtracer_vignette";
constexpr const char *PathTracerAperture = "pathtracer_aperture";
constexpr const char *PathTracerFocusDistance = "pathtracer_focusdistance";
constexpr const char *PathTracerSunElevation = "pathtracer_sunelevation";
constexpr const char *PathTracerSunAzimuth = "pathtracer_sunazimuth";
constexpr const char *PathTracerSunIntensity = "pathtracer_sunintensity";
constexpr const char *PathTracerSunSoftness = "pathtracer_sunsoftness";
constexpr const char *PathTracerSunColor = "pathtracer_suncolor";
constexpr const char *PathTracerSkyTop = "pathtracer_skytop";
constexpr const char *PathTracerSkyHorizon = "pathtracer_skyhorizon";
constexpr const char *PathTracerSkyIntensity = "pathtracer_skyintensity";
constexpr const char *PathTracerFloor = "pathtracer_floor";
constexpr const char *PathTracerFloorColor = "pathtracer_floorcolor";
constexpr const char *PathTracerFloorY = "pathtracer_floory";
constexpr const char *PathTracerDepthOfField = "pathtracer_dof";
constexpr const char *PathTracerBackground = "pathtracer_background";
constexpr const char *PathTracerBackgroundColor = "pathtracer_backgroundcolor";
constexpr const char *PathTracerFogDensity = "pathtracer_fogdensity";
constexpr const char *PathTracerFogColor = "pathtracer_fogcolor";
constexpr const char *PathTracerVoxelEdge = "pathtracer_voxeledge";
constexpr const char *PathTracerBloom = "pathtracer_bloom";
constexpr const char *PathTracerAtmosphere = "pathtracer_atmosphere";
constexpr const char *PathTracerRenderScale = "pathtracer_renderscale";
constexpr const char *PathTracerRayQuery = "pathtracer_rayquery";

constexpr const char *GameModeClipping = "g_clipping";
constexpr const char *GameModeApplyGravity = "g_applygravity";
constexpr const char *GameModeJumpVelocity = "g_jumpvelocity";
constexpr const char *GameModeBodyHeight = "g_bodyheight";
constexpr const char *GameModeMovementSpeed = "g_movementspeed";
constexpr const char *GameModeGravity = "g_gravity";
constexpr const char *GameModeFriction = "g_friction";
constexpr const char *GameModeBodySize = "g_bodysize";
constexpr const char *GameModeSprintMultiplier = "g_sprintmultiplier";

} // namespace cfg
