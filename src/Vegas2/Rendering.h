// The renderer's frame (Steam build, Direct3D 9; measured under DXVK at 2560x1440).
#pragma once
#include <stdint.h>

// Each frame, before the lit scene is drawn, every opaque mesh (the world, characters, the
// first-person weapon and arms) is drawn into a full-size A16B16G16R16F render target with one
// pixel shader. Its alpha is the linear view depth divided by 16, in Unreal units; red and green
// hold small screen velocities for motion blur. Nothing drawn (the sky) is 65504, half float's
// largest value. Translucent meshes such as scope lenses aren't in it, so pixels behind a lens
// have the depth of what is seen through it. In heat vision the first-person weapon and arms aren't
// either: pixels on them have the depth of what is behind.
//
// The game's fog shader (DepthBufferTexture) and post-processing shader (CurFramePixelVelSampler)
// read it. With the menu's motion blur option off, the pass is drawn all the same, but the
// post-processing gets a white 2x2 texture in its place. While aimed in, the first-person weapon's depths along the screen's center column
// (Unreal units):
//
//                   front sight or far end   rear sight
//   AK47            72                       22 - 36
//   G36C            56                       18 - 22
//   552 Commando    57                       16 - 17
//   SCAR-H CQC      62                       15
//   M8              46                       17
//   MP5N / MP7A1    55 / 43                  24 / 23
//   92FS / USP40    81 / 73                  50 - 68
//   M3              65                       (bead) 23 at the center
//   AK47 ACOG       78                       eyepiece 21 - 30
//   PSG1 scope      96                       eyepiece 85
//
// The screen center itself usually sees the world through the rear notch or the peep.
namespace Vegas2::Rendering::DepthPass
{
inline constexpr float DepthScale = 16.0f;  // view depth = alpha * DepthScale
// The pixel shader of the pass's first draw, a full-screen DrawPrimitiveUP into alpha only, once a frame.
inline constexpr unsigned BeginSize = 160;
inline constexpr uint64_t BeginHash = 0xa136fccac10d3974ull;  // FNV-1a 64 of the bytecode
// The pixel shader of its solid meshes, the first-person weapon among them (meshes with cut-out textures
// have others). It always writes 0 into blue, and nothing that reads the target uses blue.
inline constexpr unsigned SolidSize = 388;
inline constexpr uint64_t SolidHash = 0x0aef45c75cd80544ull;  // FNV-1a 64 of the bytecode
}  // namespace Vegas2::Rendering::DepthPass

// The order of a frame, all of it but the bloom at the screen's size:
//
//   depth pass         see above
//   depth only         the same meshes again, to fill the depth buffer
//   shadows            shadow maps, then each multiplied into a buffer that lit materials read. It
//                      dims the dynamic lights only, not ambient light or lightmaps
//   lit scene          every opaque mesh, with its material's shader
//   fog                a full-screen draw, if the level has fog
//   translucency       glass, smoke, beams, reticles
//   small copies       the scene at 1/2, 1/4 and 1/8 size, the smaller two blurred, for post-processing
//   post-processing    see below
//   HUD
//
// The first-person weapon is in every one of these passes together with the world, so whatever it hides
// is never lit: there is no picture of the scene behind it.
//
// From the lit scene to the translucency, everything is drawn into a plain surface (CreateRenderTarget), A8R8G8B8 and
// multisampled with anti-aliasing on. StretchRect then copies it into a texture, which the small copies and the
// post-processing read. The game creates the texture right after the surface, at a device reset and again when it loads
// a level. The lit shaders don't cut their colors off at white, only the 8 bits do: in 16 bits, sunlit walls reach
// 1.3 - 2, lamps and polished metal 3 - 6, and small highlights over 100.
//
// The scene's alpha is how much a surface glows: the bloom takes its color times 2^(8 * alpha). Lamps and neon have
// up to 0.4.
//
// Called once for every view between its lit scene and its fog, whether there is fog or not. (It draws a
// list of its own that is usually empty.) The function that calls it draws the lit scene, this, and the
// fog, in that order; everything translucent comes after.
//     void __thiscall DrawBeforeFog(void* list)
namespace Vegas2::Rendering::BeforeFog
{
inline constexpr const char* DrawSig =
    "55 8B EC 83 E4 F8 83 EC 38 53 55 56 57 8B F9 8B 5F 0C 85 DB 0F 8E ?? ?? ?? ?? A1 ?? ?? ?? ?? C7 80 88 08 00 00 "
    "01 00 00 00";
typedef void(__thiscall* Draw_t)(void* list);

// Binds the scene's color target (multisampled, with anti-aliasing on) and depth buffer, with the view's
// viewport and default render states.
//     void __cdecl BindSceneColor()
inline constexpr const char* BindSceneColorSig =
    "A1 ?? ?? ?? ?? 83 B8 5C 0A 00 00 00 74 09 83 B8 60 0A 00 00 00 75 59 83 78 08 00 8D 48 08";
typedef void(__cdecl* BindSceneColor_t)();

// Code in the renderer that loads the current view: a pointer to it is at this
// address (Rendering::MotionBlur::View has its layout).
inline constexpr const char* CurrentViewSig =
    "8B 0D ?? ?? ?? ?? 8B 91 D0 01 00 00 F3 0F 10 05 ?? ?? ?? ?? 0F 2F 42 7C";
inline constexpr size_t CurrentViewAddr = 2;  // in CurrentViewSig
}  // namespace Vegas2::Rendering::BeforeFog

// Post-processing: one full-screen DrawPrimitiveUP after the lit scene, fog and translucency,
// before the HUD. It reads the scene's color (A8R8G8B8, the size of the screen), cuts it off at white again, and applies
// motion blur, bloom, the edge blur while aimed, tone mapping and saturation, and the vision
// modes; one shader per vision mode (Globals.shaders).
//
// In heat vision the scene target holds no colors: red is the heat, which the post-processing
// maps through the heat palette (HeatVisionMapping), and blue marks reticles (the reflex dot),
// which it paints HeatReticuleColor instead. Green is a depth that heat vision materials test
// against; the post-processing doesn't read it.
namespace Vegas2::Rendering::PostProcess
{
struct Shader
{
    unsigned size;
    uint64_t hash;  // FNV-1a 64 of the bytecode
    unsigned motionBlurAmount;  // MotionBlurAmount's register, see MotionBlur below
};
inline constexpr Shader ThermalVision = { 3084, 0xbe2f62ad83ddd7cdull, 12 };
inline constexpr Shader NightVision = { 3044, 0x8db798d9d4fa9075ull, 12 };
inline constexpr Shader Shaders[] = {
    { 3428, 0x014644db0cadd417ull, 13 },  // normal vision
    NightVision,
    ThermalVision,
};

// Sampler registers, the same in every variant.
inline constexpr unsigned SceneColorSampler = 0;  // PreviousLightingTexture
inline constexpr unsigned DepthSampler = 2;       // CurFramePixelVelSampler: the depth pass's target,
                                                  // with motion blur on only
inline constexpr unsigned HeatPaletteSampler = 6;  // HeatVisionMapping, heat vision only: the color of each heat,
                                                   // cold to hot, plus noise. Reticles are painted after it.
inline constexpr unsigned HeatPaletteWidth = 256;  // by 1, A8R8G8B8
// The heat vision variant's reticles: HeatReticuleColor over something cold, and the hotter it is, the more of a
// second color, so that they stand out from people, too. That one, green, is written into the shader, as
// r1.yzy with 0 in y and 1 in z:
//     lrp r3.xyz, r0.x, r1.yzyw, c19    (r0.x = the heat)
inline constexpr unsigned HeatReticleColorRegister = 19;
inline constexpr uint32_t HeatReticleColors[] = { 0x80D90001, 0xA0E40013 };  // that instruction's last two operands
inline constexpr uint32_t HeatReticleOverHotBlack = 0x80550001;              // the first one as r1.yyyy
inline constexpr uint32_t HeatReticleOverHotWhite = 0x80AA0001;              // and r1.zzzz

// Night vision multiplies the picture's brightness by NightVisionScale (1.5, R6VisualConfig's
// m_fNightVisionSensitivity), cuts it off at white, and looks up its color in a strip, NvMapping_TEX: black, a muted
// green, white. The strip is steep at the dark end (a brightness of 64 of 255 already shows as 112) and pale from
// the middle on. The bloom comes before the scale.
inline constexpr unsigned SmallestCopySampler = 5;  // BlurTexture1: the scene at 1/8 size, blurred
inline constexpr unsigned NightStripSampler = 6;    // NightVisionMapping
inline constexpr unsigned NightStripWidth = 256;    // by 1, A8R8G8B8

// Makes each of the scene's small copies, the first from the scene's color itself (sampler 0). The
// post-processing uses them for bloom, and for the soft edge of the picture while aimed, so a change to
// the scene has to be made before the first copy to show there too.
inline constexpr unsigned ShrinkSize = 876;
inline constexpr uint64_t ShrinkHash = 0x37d452c223f8f4cdull;  // FNV-1a 64 of the bytecode
}  // namespace Vegas2::Rendering::PostProcess

// Motion blur. The depth pass (above) draws each mesh with this frame's and the previous frame's
// matrices, and writes how far each pixel moved on the screen:
//
//     velocity = clamp((position - previous position) / 2 * VelocityScale, -MaxVelocity, MaxVelocity)
//
// in texture coordinates. VelocityScale is 1 for the world and 0.25 or 0.0005 for some skinned meshes; the
// first-person weapon's is 0.25. The weapon stays sharp because it moves along with its own camera, whose
// previous matrix the view keeps, too (SetPreviousView). The post-processing then averages 6 samples
// from the pixel to 5/6 of velocity * MotionBlurAmount away. The menu's motion blur option is the
// shader's MOTIONBLUR; MaxVelocity and MotionBlurAmount are the R6PostProcessParam's
// m_fMotionBlurMaxVelocity and m_fMotionBlurBlurAmount, which levels set per area: 0.15 - 0.25 and
// 0.07 - 0.15.
//
// Nothing in it knows the frame rate. Turning at 170 degrees a second at 2560x1440, North Hall blurs
// by 6.4 pixels at 30 FPS, 3.2 at 60 and 0.5 at 400.
namespace Vegas2::Rendering::MotionBlur
{
inline constexpr double DesignFrameRate = 30;  // the Xbox 360 version's

// Draws the depth pass for the current view. It starts by taking the previous frame's view-projection
// matrices (the world's, and the first-person weapon's) from the view's state; a view without one
// (its first frame) has its own matrices instead, so nothing blurs.
//     void __thiscall DrawDepthPass(void* renderer)
inline constexpr const char* DrawDepthPassSig =
    "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 81 EC A4 04 00 00 55 56 8B 35 ?? ?? ?? ?? "
    "57 33 FF 39 BE F4 01 00 00 8B E9 6A 40 74 22 8B 86 F4 01 00 00 83 C0 50 50 68 ?? ?? ?? ?? E8";
inline constexpr size_t DrawDepthPassViewAddr = 31;  // in DrawDepthPassSig: the address of the current view pointer
typedef void(__thiscall* DrawDepthPass_t)(void* renderer);
namespace View
{
inline constexpr size_t ViewProjection = 0x40;  // float[16]
inline constexpr size_t State = 0x1F4;          // what is kept of the view between frames; may be null
}  // namespace View
namespace ViewState
{
inline constexpr size_t PreviousViewProjection = 0x50;  // float[16]
}  // namespace ViewState

// Set a mesh's matrices for a draw: vertex factories' methods, one for skinned meshes and two for the
// others with the same code. previousLocalToWorld is null for a mesh that can't move.
inline constexpr const char* SetSkinnedMeshSig =
    "51 53 55 8B 6C 24 14 56 8B 74 24 14 8B 46 08 83 F8 FF 57 8B F9 89 7C 24 10 74 15";
inline constexpr const char* SetMeshSig =
    "83 EC 10 53 8B 5C 24 1C 56 8B 74 24 1C 8B 46 08 83 F8 FF 57 74 15 8B 0D ?? ?? ?? ?? 8B 11 6A 04 53 50";
inline constexpr int SetMeshCount = 2;
inline constexpr size_t SetMeshDeviceAddr = 24;  // in SetMeshSig: the address of the IDirect3DDevice9 pointer
// In parameters: the vertex shader register of the previous matrix (int), -1 if the shader has none.
inline constexpr size_t SkinnedPreviousRegister = 0x34;
inline constexpr size_t MeshPreviousRegister = 0x60;
typedef void(__thiscall* SetMesh_t)(void* factory, void* parameters, const float* localToWorld,
                                    const float* worldToLocal, void*, void*, const float* previousLocalToWorld);

// Sets the camera's previous matrix, the world's or the first-person weapon's: a method of the depth pass's
// vertex shaders. Just before the draw of a first-person mesh, after its SetMesh, it is called with 1, and
// right after the draw with 0.
inline constexpr const char* SetPreviousViewSig =
    "83 EC 18 56 57 8B 7C 24 24 57 8B F1 E8 ?? ?? ?? ?? 85 FF 8B 0D ?? ?? ?? ?? 0F 84 C6 00 00 00 D9 81 50 01 00 00";
typedef void(__thiscall* SetPreviousView_t)(void* shader, int firstPerson);
}  // namespace Vegas2::Rendering::MotionBlur

// Reflection cube maps: shiny materials sample one along the reflected view direction. The Desert
// Eagle's, KellerGenericCubeMaps.GenericCubeMapA (128x128, DXT1, 8 levels, also used by the Raging
// Bull and by glass, car paint and other shiny materials), has a flaw: its 1x1 level is all zero
// (black) on all six faces, while the larger levels average a mid grey. Where the normal map
// changes sharply between neighboring pixels, the GPU samples that level: hard black pixels that
// move with the gun.
namespace Vegas2::Rendering::ReflectionCubes
{
inline constexpr uint32_t Format = 0x31545844;  // D3DFMT_DXT1, the flawed cube map's format
}  // namespace Vegas2::Rendering::ReflectionCubes

// Placeholder textures: RS5Weapons.uppc has most weapon textures only as a 4x4 DXT1 stand-in, until the
// full ones are loaded from weapons.usdx. The MTAR-21's sight (W_ReflexMars) has no full ones at all.
// The stand-in is really the texture's 1x1 level, so only the top left pixel means anything: nearly all
// have that color everywhere but in the first pixel of rows 2 to 4, which have the block's last choice, black
// or the darker end of the block. In a normal map black points into the surface, which then gets no light.
namespace Vegas2::Rendering::Placeholders
{
inline constexpr uint32_t Format = 0x31545844;      // D3DFMT_DXT1
inline constexpr uint32_t Size = 4;                 // width and height
inline constexpr uint32_t JunkPixels = 0x03030300;  // the block's choice bits of those three pixels
}  // namespace Vegas2::Rendering::Placeholders

// Film grain: the post-processing blends a noise texture over the picture. Its settings are the
// R6PostProcessParam's m_NoiseTexture, m_fNoiseScale, m_fNoiseBrightness and m_fNoiseSpeed. The texture
// is moved to a new random place whenever floor(time * speed) changes, whatever the frame rate, so a
// speed of 0 leaves it where it is. The speeds as shipped:
//
//   10       PostEffectsConfig's normal vision, healthy and wounded
//   0, 1     normal vision of some areas, e.g. 0 in 03_sfx.Postprocess.03_VISION_NORMAL_Convention_03_INT
//   12 - 16  not film grain but a sensor's noise: night vision 12, heat vision 15, the snake cam 16
namespace Vegas2::Rendering::FilmGrain
{
inline constexpr float StandardSpeed = 10;  // times a second

// Sets the noise for one post-processing draw, in every vision mode.
//     void __thiscall SetNoise(void* shader, void* texture, float scale, float brightness, float speed)
inline constexpr const char* SetNoiseSig =
    "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 20 56 8B F1 8B 8E 20 04 00 00 83 F9 FF "
    "57 0F 84 ?? ?? ?? ?? A1 ?? ?? ?? ?? 8B 7C 24 38";
typedef void(__thiscall* SetNoise_t)(void* shader, void* texture, float scale, float brightness, float speed);
}  // namespace Vegas2::Rendering::FilmGrain

// The post-processing pass's settings, one R6PostProcessParam object per vision mode and health
// state: PostEffectsConfig.<Full|Wounded|Critical|Incapacited|Dead>.VISION_<NORMAL|NIGHT|HEAT...>,
// plus the template Default__R6PostProcessManager.R6PostProcessParam0 and Transient copies the
// manager makes at runtime. The heat vision ones are those with an m_HeatVisionMapping (the
// heat palette texture); m_bHeatVisionEnable is set only on the runtime copies. The
// current mode's distortion reaches the shader through LocalPlayer and Canvas
// (m_fDistortionStrength/Scale); changing the params takes effect on the next frame.
//
// Lens distortion, in the shader (DistortionParams = strength, scale): the screen position p,
// centered (-0.5 - 0.5 on both axes), is sampled from
//     p * (1 + (|p| * strength)^2) / scale
// so strength bends straight lines into a barrel and scale magnifies the center to fill the
// screen. Strength 0 and scale 1 are flat. Heat vision's 1.3 and 1.8 magnify the center 1.8x.
namespace Vegas2::Rendering::PostProcessParam
{
inline constexpr const char* Class = "R6PostProcessParam";
inline constexpr const char* ClassOuter = "Engine";  // the class object's package
inline constexpr const char* ManagerClass = "R6PostProcessManager";  // same package
inline constexpr const char* PresetsOuter = "PostEffectsConfig";     // the presets' outermost object; they never change
inline constexpr const char* HeatVisionMappingProperty = "m_HeatVisionMapping";      // ObjectProperty
inline constexpr const char* DistortionStrengthProperty = "m_fDistortionStrength";  // FloatProperty
inline constexpr const char* DistortionScaleProperty = "m_fDistortionScale";        // FloatProperty

// Every heat vision param, in every health state.
inline constexpr float HeatDistortionStrength = 1.3f;
inline constexpr float HeatDistortionScale = 1.8f;

// Night vision's are those with an m_NightVisionMapping, its color strip. All have this lens but the preset for an
// incapacitated player, whose strength is 0.05.
inline constexpr const char* NightVisionMappingProperty = "m_NightVisionMapping";  // ObjectProperty
inline constexpr float NightDistortionStrength = 0.5f;
inline constexpr float NightDistortionScale = 1.12f;
}  // namespace Vegas2::Rendering::PostProcessParam

// Night vision's light: while it's on, the lit scene gets extra light from everywhere, so nothing is black. It's in
// visualConfig.VisualOptions, the only R6VisualConfig besides the class default, and a change shows at once.
namespace Vegas2::Rendering::NightVisionLight
{
inline constexpr const char* Class = "R6VisualConfig";
inline constexpr const char* ObjectOuter = "visualConfig";
inline constexpr const char* Object = "VisualOptions";
inline constexpr const char* AmbientBoostProperty = "m_fNightVisionAmbiantBoost";  // FloatProperty
inline constexpr float AmbientBoost = 0.25f;
}  // namespace Vegas2::Rendering::NightVisionLight

// Night vision's honeycomb: not part of the picture but of the HUD, which fills the screen with a small tile, a
// 16x16 DXT5 texture, drawn with its shader for pictures.
namespace Vegas2::Rendering::NightVisionHoneycomb
{
inline constexpr unsigned ShaderSize = 528;
inline constexpr uint64_t ShaderHash = 0x81dc1cfbd560b740ull;  // FNV-1a 64 of the bytecode
inline constexpr unsigned TileSize = 16;
inline constexpr uint32_t TileFormat = 0x35545844;             // D3DFMT_DXT5
inline constexpr unsigned TileBytes = 256;
inline constexpr uint64_t TileHash = 0xaeb371dbaadf4631ull;    // FNV-1a 64 of its largest level
}  // namespace Vegas2::Rendering::NightVisionHoneycomb

// The shadow mask, the buffer the shadows are multiplied into (see the order of a frame): each color
// channel belongs to one light. Two kinds of shaders draw into it, and both find a pixel's place in the
// world from the depth pass, then look that place up in a texture:
//
//   shadow projection   compares the pixel with a shadow map, 1 to 16 times around its place. Listed are
//                       the variants for shadow maps the graphics card compares itself
//                       (HWShadowDepthTexture, a depth texture)
//   light function      a picture projected from the light, like the shape of a window, for the light and
//                       shade of fixed lights: a full-screen DrawIndexedPrimitiveUP for each light. Each
//                       of these materials has its own shader (they have a ScreenToLight constant); listed
//                       are all of those in the game's files
//
// The lookups leave the graphics card to work out the size of a pixel in the texture from the
// neighbors in its 2x2 block. Where an outline runs through a block, that size is the distance from the
// near object to the background, so mipmaps and the anisotropic filter average a large part of the
// texture. The block's pixels then get light from somewhere else: a dashed, bright line along the outline.
namespace Vegas2::Rendering::ShadowMask
{
struct Shader
{
    uint32_t size;
    uint64_t hash;
};
inline constexpr Shader Shaders[] = {
    // Shadow projection
    { 1424, 0xf630f02285924ef2ull },  // 1 sample
    { 1644, 0x099c780f7c7569a1ull },  // 4
    { 1960, 0x7cf58f7121c72dfaull },  // 9
    { 2424, 0x5ead81b4b9fde1a6ull },  // 16
    // Light functions
    { 668, 0x72c8d5f90ed182a6ull },
    { 680, 0xa930da0aca5ad1e5ull },
    { 684, 0x2954b203da4e1ed6ull },
    { 684, 0x3f24d14d0fec16fcull },
    { 716, 0x5d83187fa51c9ffeull },
    { 716, 0xdf3d3733f67fae56ull },
    { 748, 0x5656f7254b26c38eull },
    { 768, 0xdbe026a7d43f3dafull },
    { 868, 0x18241f647bd91decull },
};
inline constexpr uint32_t Samplers = 3;  // the most textures one of them reads, the depth pass included
}  // namespace Vegas2::Rendering::ShadowMask

// Which meshes cast a shadow. For every light in view, the game goes through the meshes the light reaches
// and asks each one whether it's visible in this view (PrimitiveComponent's vtable +0x168). If so, it adds
// the mesh to the light's list, and if the mesh casts shadows and has no ShadowParent (a character's legs,
// armor and guns do), it sets up a shadow. Every mesh in the list is then drawn into the shadow it or its
// parent casts, and, if ShadowsItself says so, drawn again in the view to darken it where that shadow falls
// on the character itself. A mesh that isn't in the list is missing from its own shadow.
//
// The player's pawn has its whole body at all times, in first person too, where it's animated but not
// drawn: its meshes are ThirdPerson, the arms and gun in view FirstPerson. So in first person the body
// answers that it isn't visible, and casts no shadow.
namespace Vegas2::Rendering::ShadowCasters
{
//     mov eax, [esp+24h] / mov edx, [ebp] / add eax, 20h / push eax
//     mov eax, [edx+168h] / mov ecx, ebp / call eax      <- VisibleCall, VisibleCallSize bytes
//     test eax, eax / je (next mesh)
inline constexpr const char* VisibleSig =
    "8B 44 24 24 8B 55 00 83 C0 20 50 8B 82 68 01 00 00 8B CD FF D0 85 C0 0F 84 93 00 00 00";
inline constexpr size_t VisibleCall = 11;
inline constexpr size_t VisibleCallSize = 10;
inline constexpr int VisibleSlot = 0x168 / 4;
//     int __thiscall IsVisible(const SceneContext* context), on the component
typedef int(__thiscall* IsVisible_t)(void* component, void* const* context);  // context[0] is the view

// Whether a light reaches a mesh. Three places call it: two that draw the light on the mesh, so a mesh that's
// drawn goes dark if the answer is no, and the one that draws a mesh's own shadow on it. For the player's
// hidden body only the last matters.
inline constexpr const char* ShadowsItselfSig =
    "8B 4C 24 04 F7 81 48 01 00 00 00 80 00 00 56 74 36 8B 74 24 0C 8B 46 40 85 C0 74 2B F7 40 40 00 00 00 40 74";
typedef int(__cdecl* ShadowsItself_t)(void* light, uint8_t* component);

// A shadow is laid over everything in the depth buffer inside a box. Lights with SparesCasterFlag keep it off the
// character that casts it; in the light of others, such as the sun in Presidio, it falls on that too. For the
// first, each character that casts one gets a number in each view, counted up from SceneNextNumber. Its meshes
// are drawn into the stencil buffer with the number * 4, and the box is drawn where the stencil isn't that.
// The first-person arms are the ShadowParent of the gun in view, and the head that of the body's other
// meshes, so the two have different numbers.
//     mov ecx, [scene] / mov dl, [ecx+228h] / mov [eax+118h], dl
inline constexpr const char* TakeNumberSig = "8B 0D ?? ?? ?? ?? 8A 91 28 02 00 00 88 90 18 01 00 00";
inline constexpr size_t TakeNumberScene = 2;         // the address of the pointer to the scene being drawn
inline constexpr size_t SceneNextNumber = 0x228;     // an int
inline constexpr size_t ComponentLighting = 0x200;   // what the renderer keeps about the light on a mesh
inline constexpr size_t LightingNumber = 0x118;      // in there: the shadow number, a byte, 0 = none yet

//     mov eax, [esi+0CCh] / test byte ptr [eax+148h], 2     <- SparesCasterSize bytes; esi is the shadow
//     mov eax, [device] / je (draw the box everywhere)
inline constexpr const char* SparesCasterSig =
    "8B 86 CC 00 00 00 F6 80 48 01 00 00 02 A1 ?? ?? ?? ?? 74 7C 8B 10 8B 8E D0 00 00 00";
inline constexpr size_t SparesCasterSize = 13;
inline constexpr size_t ShadowLight = 0xCC;
inline constexpr size_t ShadowCaster = 0xD0;  // the component
inline constexpr size_t LightFlags = 0x148;
inline constexpr uint8_t SparesCasterFlag = 2;

// A character's torso, legs and armor are meshes of their own, posed by the head's skeleton. The game passes
// that pose on to them only while they've been drawn within the last 5 ticks:
//     mov eax, [tick] / sub eax, [edi+280h] / xor ecx, ecx / cmp eax, 5 / setl cl
inline constexpr const char* DrawnLatelySig = "A1 ?? ?? ?? ?? 2B 87 80 02 00 00 33 C9 83 F8 05 0F 9C C1";
inline constexpr size_t DrawnLatelyTick = 1;  // the address of the engine's tick number

// On the component
inline constexpr size_t ComponentOwner = 0x40;       // the actor
inline constexpr size_t ComponentVisibility = 0x44;  // m_eComponentVisibility, a byte, EComponentVisibility:
inline constexpr uint8_t ThirdPerson = 2;            // ECV_UseThirdPerson; 0 always, 1 first person
inline constexpr size_t ComponentFlags = 0x1D8;
inline constexpr size_t ComponentDrawnTick = 0x280;  // m_iLastRenderTick: the tick it was last drawn in
inline constexpr uint32_t HiddenGame = 1;
// On the view
inline constexpr size_t ViewActor = 0x12C;  // whose eyes it's seen through: the player's pawn
inline constexpr size_t ViewFlags = 0xE8;
inline constexpr uint32_t FirstPersonView = 8;
}  // namespace Vegas2::Rendering::ShadowCasters
