/**
 * @file
 */

#pragma once

#include "engine-config.h"

namespace cfg {

const int MaxViewports = 4;

constexpr const char *VoxEditRegionSizes = "ve_regionsizes";
constexpr const char *VoxEditLocalSpace = "ve_localspace";
constexpr const char *VoxEditGrayInactive = "ve_grayinactive";
constexpr const char *VoxEditHideInactive = "ve_hideinactive";
constexpr const char *VoxEditAutoSaveSeconds = "ve_autosaveseconds";
constexpr const char *VoxEditAnimationPlaying = "ve_animationplaying";
constexpr const char *VoxEditTransformUpdateChildren = "ve_transformupdatechildren";
constexpr const char *VoxEditSunAngle = "ve_sunangle";
constexpr const char *VoxEditPaletteColorSize = "ve_palettecolorsize";
constexpr const char *VoxEditColorWheel = "ve_usercolorwheel";
constexpr const char *VoxEditShowColorPicker = "ve_showcolorpicker";
constexpr const char *VoxEditDiffuseColor = "ve_diffusecolor";
constexpr const char *VoxEditLastPalette = "ve_lastpalette";
constexpr const char *VoxEditViewMode = "ve_viewmode";
constexpr const char *VoxEditShowPalette = "ve_showpalette";
constexpr const char *VoxEditShowNormalPalette = "ve_shownormalpalette";
constexpr const char *VoxEditShowMemento = "ve_showmemento";
constexpr const char *VoxEditShowSlices = "ve_showslices";
constexpr const char *VoxEditShowCamera = "ve_showcamera";
constexpr const char *VoxEditShowLSystem = "ve_showlsystem";
constexpr const char *VoxEditShowScript = "ve_showscript";
constexpr const char *VoxEditShowNetwork = "ve_shownetwork";
constexpr const char *VoxEditShowGameMode = "ve_showgamemode";
constexpr const char *VoxEditShowAssets = "ve_showassets";
constexpr const char *VoxEditShowParticleEditor = "ve_showparticleeditor";
constexpr const char *VoxEditShowRender = "ve_showrender";
constexpr const char *VoxEditShowBuild = "ve_showbuild";
constexpr const char *VoxEditShowAnimationSettings = "ve_showanimationsettings";
constexpr const char *VoxEditShowAnimationTimeline = "ve_showanimationtimeline";
constexpr const char *VoxEditShowScene = "ve_showscene";
constexpr const char *VoxEditShowTools = "ve_showtools";
constexpr const char *VoxEditShowSceneSettings = "ve_showscenesettings";
constexpr const char *VoxEditShowHelp = "ve_showhelp";
constexpr const char *VoxEditShowPixelArt = "ve_showpixelart";
constexpr const char *VoxEditShowNodeProperties = "ve_shownodeproperties";
constexpr const char *VoxEditShowNodeInspector = "ve_shownodeinspector";
constexpr const char *VoxEditShowBrushes = "ve_showbrushes";
constexpr const char *VoxEditViewports = "ve_viewports";
constexpr const char *VoxEditMaxSuggestedVolumeSize = "ve_maxsuggestedvolumesize";
constexpr const char *VoxEditMaxSuggestedVolumeSizePreview = "ve_maxsuggestedvolumesizepreview";
constexpr const char *VoxEditTipOftheDay = "ve_tipoftheday";
constexpr const char *VoxEditPopupTipOfTheDay = "ve_popuptipoftheday";
constexpr const char *VoxEditPopupWelcome = "ve_popupwelcome";
constexpr const char *VoxEditPopupMinecraftMapping = "ve_popupminecraftmapping";
constexpr const char *VoxEditPopupAbout = "ve_popupabout";
constexpr const char *VoxEditPopupRenameNode = "ve_popuprenamenode";
constexpr const char *VoxEditPopupCreateAnimation = "ve_popupcreateanimation";
constexpr const char *VoxEditShowColliders = "ve_showcolliders";
constexpr const char *VoxEditShowaabb = "ve_showaabb";
constexpr const char *VoxEditShowIK = "ve_showik";
constexpr const char *VoxEditShowBones = "ve_showbones";
constexpr const char *VoxEditModificationDismissMillis = "ve_modicationdismiss";
constexpr const char *VoxEditShowgrid = "ve_showgrid";
constexpr const char *VoxEditGridsize = "ve_gridsize";
constexpr const char *VoxEditPlaneSize = "ve_planesize";
constexpr const char *VoxEditShowPlane = "ve_showplane";
constexpr const char *VoxEditShowaxis = "ve_showaxis";
constexpr const char *VoxEditCursorDetails = "ve_cursordetails";
constexpr const char *VoxEditShapeFaceCursor = "ve_shapefacecursor";
constexpr const char *VoxEditAutoKeyFrame = "ve_autokeyframe";
constexpr const char *VoxEditGizmoOperations = "ve_gizmooperations";
constexpr const char *VoxEditGizmoPivot = "ve_gizmopivot";
constexpr const char *VoxEditGizmoAllowAxisFlip = "ve_gizmoallowaxisflip";
constexpr const char *VoxEditGizmoSnap = "ve_gizmosnap";
constexpr const char *VoxEditModelGizmo = "ve_modelgizmo";
constexpr const char *VoxEditBrushGizmo = "ve_brushgizmo";
constexpr const char *VoxEditViewportHud = "ve_viewporthud";
constexpr const char *VoxEditViewdistance = "ve_viewdistance";
constexpr const char *VoxEditShowlockedaxis = "ve_showlockedaxis";
constexpr const char *VoxEditRendershadow = "ve_rendershadow";
constexpr const char *VoxEditShadingMode = "ve_shadingmode";
constexpr const char *VoxEditAnimationSpeed = "ve_animspeed";
constexpr const char *VoxEditAutoNormalMode = "ve_autonormalmode";
constexpr const char *VoxEditNetPort = "ve_netport";
constexpr const char *VoxEditNetPassword = "ve_netpassword";
constexpr const char *VoxEditNetRconPassword = "ve_netrconpassword";
constexpr const char *VoxEditNetHostname = "ve_nethostname";
constexpr const char *VoxEditNetServerInterface = "ve_netserverinterface";
constexpr const char *VoxEditNetServerMaxConnections = "ve_netservermaxconnections";
constexpr const char *VoxEditAutoSelect = "ve_autoselect";
constexpr const char *VoxEditSceneMode = "ve_scenemode";
constexpr const char *VoxEditAddNode = "ve_addnode";
constexpr const char *VoxEditAddNodeIgnoreOverlap = "ve_addnodeignoreoverlap";
constexpr const char *VoxEditAddNodeCloneVoxels = "ve_addnodeclonevoxels";
constexpr const char *VoxEditTouchDraw = "ve_touchdraw";
constexpr const char *VoxEditPenPressureAffectsRadius = "ve_penpressureaffectsradius";
constexpr const char *VoxEditPenRadiusMin = "ve_penradiusmin";
constexpr const char *VoxEditPenRadiusMax = "ve_penradiusmax";
constexpr const char *VoxEditPenEraserSwitchesMode = "ve_peneraserswitchesmode";
constexpr const char *VoxEditEmulatePen = "ve_emulatepen";

} // namespace cfg
