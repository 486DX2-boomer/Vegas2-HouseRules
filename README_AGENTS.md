# Rainbow Six Vegas 2: House Rules

**Vegas 2 House Rules** is a small `dinput8.dll` mod for the Steam version of Tom Clancy's
Rainbow Six Vegas 2 that:

1. **Scales mouse sensitivity below the game's minimum.** The game assumes a low-DPI mouse; on a
   1000 DPI mouse even sensitivity 1 is too fast. `SensitivityScale` multiplies the in-game
   MOUSE SENSITIVITY (e.g. sensitivity 1 with `SensitivityScale=0.7` = 70% of sensitivity 1).
2. **Fixes walking up stairs too fast**, which gets worse the higher the frame rate.

It patches the game in memory only. No game files are modified.

## Install

Copy `dinput8.dll` into the game's `Binaries` folder, e.g.
`...\steamapps\common\Rainbow Six Vegas 2\Binaries\`. Works alongside DXVK/ReShade (`d3d9.dll`).
The first time the game starts, the mod creates `HouseRules.ini` next to it with every setting
at its default.

Uninstall by deleting `dinput8.dll` and `HouseRules.ini`, and the `ColorGrades` folder if there is one.

## Settings (`HouseRules.ini`)

Changes apply while the game is running, as soon as the file is saved, except where noted. A
missing or invalid value uses the default (and says so in `HouseRules.log`). Delete the file to
get a fresh one.

| Setting | Default | |
|---|---|---|
| `[Mouse] Enabled` | `1` | Mouse sensitivity scale and remainder carry. 0 = the game's original mouse handling. |
| `[Mouse] SensitivityScale` | `1` | Multiplier on the in-game sensitivity, 0.01 - 10. |
| `[Mouse] CarryRemainder` | `1` | Keep the fraction of a rotation step the game would otherwise drop each frame. |
| `[Controller] Enabled` | `1` | Makes USE XBOX 360 CONTROLLER in the game's options work with any XInput controller (Xbox One, Xbox Series and so on), plugged in at any time. The button prompts change with it. 0 = only the controllers the game knows. |
| `[Controller] AutoSwitch` | `1` | The option switches by itself: on when the controller is used, off when the mouse or keyboard is. 0 = only the options menu switches it. While it's on, the game ignores the mouse for looking around. |
| `[Controller] SmoothAiming` | `1` | Keep the small stick movements the game rounds away, so slow aiming works through scopes. |
| `[StairFix] Enabled` | `1` | Stairs fix. |
| `[ReflectionFix] Enabled` | `1` | Removes the black, shimmering pixels along the Desert Eagle's edges. |
| `[TextureBlotchFix] Enabled` | `1` | Removes the black blotches on weapon parts shown with very simple textures, such as the MTAR-21's sight and the magazines of squadmates' guns. |
| `[ShadowEdgeFix] Enabled` | `1` | Removes the dashed, bright lines along the outlines of characters and objects in shadow. |
| `[HeadMotionFix] Enabled` | `1` | Stops characters' heads and eyes from twitching at high frame rates. |
| `[HeadMotionFix] Rate` | `30` | Head and eye movement steps per second, 15 - 120. 30 = as on the consoles, 60 = as in the original game at 60 fps. Always shown smoothly. |
| `[RopeFix] Enabled` | `1` | Stops ropes, cables and strip curtains from jittering at high frame rates, and hanging ropes from bobbing up and down. |
| `[ObstacleFix] Enabled` | `1` | Stops squadmates from getting stuck on things that aren't solid, such as the headlight beams of the vans in the Mission 1 parking garage. |
| `[DoorwayOcclusionFix] Enabled` | `1` | Stops the next room from vanishing when its doorway is far away but still in plain view. |
| `[DoorwayOcclusionFix] SmallestDoorway` | `2` | How small a doorway can get on screen before the room beyond it isn't drawn, 0.25 - 16, in pixels of a 1280x720 screen. The original game's is 16. Lower draws more of the level. |
| `[MotionBlurFix] Enabled` | `1` | Makes the game's motion blur equally strong at any frame rate, instead of fading away as the frame rate rises. Needs motion blur switched on in the video options. |
| `[MotionBlurFix] Strength` | `0.5` | Length of the blur, 0 - 5. 1 = the original game's at 30 FPS. |
| `[FilmGrain] Enabled` | `1` | Turns the game's film grain off, or (with `Strength` above 0) keeps it and fixes the areas where it stands still on the screen like dirt on a lens. Night vision, thermal vision and the snake cam keep their own noise. |
| `[FilmGrain] Strength` | `0` | How strong the film grain is, 0 - 2. 0 = no film grain, 1 = the original game's, but always moving. |
| `[ScopeClippingFix] Enabled` | `1` | Stops the front sight of the MP5 and UMP45 from sticking through the rifle scope while aiming. |
| `[IronSightAlignment] Enabled` | `1` | Lines up the front and rear iron sights while aiming with the Mk46, M249, HK21E, MP5, MP9, MAC-11, G3KA4, 552 Commando, FAMAS, FNC, M468, AK47, AKS-74U and M3. Only for looks: shots go to the same place either way. |
| `[LaserSight] Enabled` | `1` | Laser sight overhaul. 0 = the original laser sight; the settings below are ignored. |
| `[LaserSight] Thickness` | `2` | Laser sight beam thickness, 0.1 - 20. The original game uses 6. |
| `[LaserSight] Brightness` | `2` | Glow of the beam, 0 - 10. 1 = original. Higher values widen the glow more than they brighten it. |
| `[LaserSight] Core` | `0.5` | White-hot center line, 0 - 10. 0 = off (original). |
| `[LaserSight] Shimmer` | `1` | Beam flicker, 0 - 4. 0 = steady, 1 = original, higher = stronger. |
| `[LaserSight] LengthFade` | `1` | Fade towards the far end, 0 - 10. 0 = none, 1 = original, higher = fades sooner. |
| `[LaserSight] Color` | `Red` | `Red` (original), `Green`, `Cyan`, `Blue`, `Purple`, or `Custom` to use `Hue`. |
| `[LaserSight] Hue` | `0` | Beam color for `Color=Custom`, in degrees: 0 red, 120 green, 240 blue. |
| `[LaserSight] Aim` | `Reorient` | `Reorient` = the gun is turned slightly, with or without a laser, so the beam comes straight out of the laser and lands on the crosshair (up close the beam bends to stay on it); each gun's turn is built in, and corrected if needed when you stand still with its laser on. `Zeroed` = the gun stays as it is and the beam is angled to land on the crosshair; it's fixed to the gun and swings with it during reloads and squad commands. `Original` (not recommended) = original laser behavior. `Free` (not recommended) = the beam points wherever the laser does, a few degrees off the crosshair. |
| `[LaserSight] AlignTime` | `0.25` | Seconds the beam takes to swing between the crosshair and the gun's own direction (reloads, squad commands). Otherwise it stays on the crosshair as the gun moves. 0 = original, nearly instant at high frame rates. Not used by `Aim=Original` or `Free`. |
| `[ReflexSight] Enabled` | `1` | Realistic reflex sight: the dot sits at infinity along the sight's line, so it moves across the glass and leaves it when you aren't looking straight through the sight. |
| `[ReflexSight] Size` | `6` | Dot size in MOA, 0.5 - 20. Keeps that angular size at any zoom (6 MOA is about 4.7 pixels at 1440p while aiming). |
| `[ReflexSight] MinSize` | `2` | Smallest dot in pixels across, 0 - 20, so small dots stay visible at low resolutions. |
| `[ReflexSight] Brightness` | `1.4` | Dot and glow, 0 - 10. Higher values widen the glow more than they brighten the dot. |
| `[ReflexSight] Core` | `0.8` | White-hot center, 0 - 10. 0 = off, for the deepest red. |
| `[ReflexSight] Color` | `Red` | `Red`, `Green`, `Amber`, `Blue`, or `Custom` to use `Hue`. |
| `[ReflexSight] Hue` | `0` | Dot color for `Color=Custom`, in degrees: 0 red, 120 green, 240 blue. |
| `[RearSightBlur] Enabled` | `1` | While aiming, the eye focuses on the front sight, so everything nearer (the rear sight, the receiver, the hands, an optic's eyepiece) is softly out of focus. The front sight, the target and scope reticles stay sharp. Off while in cover, where aiming is over the shoulder, and in thermal vision, whose sensor has everything in focus. |
| `[RearSightBlur] Style` | `Lens` | `Lens` = blurred like a camera lens focused on the front sight, with edges that fade into the background. `Simple` = a subtle softening that keeps the gun's outline. Costs less performance. |
| `[RearSightBlur] BlurStrength` | `1` | How strong the blur is, in either style, 0 - 4. 1 = the style's normal look, 2 = twice as wide. The nearer a part is to the eye, the more it blurs, so the AK47's rear sight, far forward, blurs less than most. |
| `[NearDepthOfField] Enabled` | `1` | Depth of field for what's close to the camera: it's softly out of focus while you look past it, and everything farther away stays sharp. In cover, that's mostly your own character, while the camera is behind their shoulder. Your gun in first person is left to `[RearSightBlur]`. Off in thermal vision. |
| `[NearDepthOfField] OutOfCover` | `1` | 1 = also out of cover, in first person: things right next to you, such as the corner of a wall, are soft while you look past them. 0 = only in cover. |
| `[NearDepthOfField] Strength` | `1` | How soft it gets, 0 - 2. 1 = the normal look, 0.5 = half as soft, 0 = not at all. |
| `[NearDepthOfField] NearDistance` | `2` | How close to the camera something has to be to get soft, in meters, 0.5 - 5. The closer, the softer. About 1.5 = hardly more than your own character. |
| `[MenuDepthOfField] Enabled` | `1` | Depth of field in the main menu and its Outfitting screen: your character is sharp, and the room behind them is softly out of focus. |
| `[MenuDepthOfField] Strength` | `1.25` | How soft the background gets, 0 - 4. 0 = not at all, 1.25 = the normal look, over 2 = overdone. |
| `[OutfittingLighting] Enabled` | `1` | Lights your character properly on the main menu's Outfitting screen, where the original game leaves them mostly in the dark. |
| `[OutfittingLighting] Setup` | `Fashion` | `Fashion` = a strong light from either side and a little from the front, as in fashion photography. `Broad` = full, even light from the front, which shows colors and patterns best. |
| `[OutfittingLighting] Brightness` | `1` | How bright the lights are, 0 - 3. 1 = the setup's normal look. |
| `[AmbientOcclusion] Enabled` | `1` | Ambient occlusion: softly darkens corners, creases and the places where things touch. Drawn before fog, smoke, glass and the HUD, so those aren't darkened. Off in thermal vision. |
| `[AmbientOcclusion] Strength` | `0.6` | How dark it gets, 0 - 4. 0 = not at all, higher = darker. |
| `[AmbientOcclusion] Radius` | `80` | How far from a corner the darkening reaches, 5 - 300, in the game's units (a person is about 180 tall). |
| `[ColorGrades] Enabled` | `0` | Color grades: a look for the whole picture, except the HUD, menus, night vision and thermal vision. |
| `[ColorGrades] Grade` | `Hacker` | `Hacker` = green tint, `WarDrama` = washed out and high contrast, `Thriller` = cold blue, `Neon` = rich magentas and teals, `Kawaii` = pink and soft, `Noir` = black and white (at any `Strength`), `Desert` = hot and dusty, or the name of one of your own (see [Your own color grades](#your-own-color-grades)). |
| `[ColorGrades] Strength` | `0.75` | How much of the grade, 0 - 1: 0 = none, 0.75 = the normal look, 1 = all of it. |
| `[ThermalVisionRework] Enabled` | `1` | Everything the mod changes in thermal vision: a flat picture instead of the fisheye lens, the smoke of suppressed guns, and other color palettes. |
| `[ThermalVisionRework] FisheyeDistortion` | `0` | How much of the original fisheye lens thermal vision keeps, 0 - 1. 0 = flat, 1 = original. |
| `[ThermalVisionRework] Palette` | `Original` | The colors of thermal vision: `Original` = the game's blue to yellow, `WhiteHot` = black and white, the hotter the brighter, `BlackHot` = black and white, the hotter the darker. In black and white, reticles look hot, too, and turn to the opposite over something hot, so they stay visible. |
| `[ThermalVisionRework] SuppressedSmoke` | `1` | The smoke of suppressed guns shows in thermal vision, where the original game leaves it out. Only used while `[RealisticMuzzleFlash]` is off: while that is on, its `ThermalSmokeHeat` decides, even at 0. |
| `[ThermalVisionRework] SuppressedSmokeHeat` | `0.4` | How hot that smoke looks, 0.1 - 1. Also only used while `[RealisticMuzzleFlash]` is off. |
| `[NightVisionRework] Enabled` | `1` | Everything the mod changes in night vision: dark places keep their contrast and bright ones their detail, no honeycomb pattern, no fisheye lens, and a second color. |
| `[NightVisionRework] Tint` | `Green` | The color of night vision: `Green` = the original game's, `WhitePhosphor` = the pale blue-green white of newer devices. |
| `[NightVisionRework] Exposure` | `1` | The mod's gain and brightness curve. 0 = the original game's brightness, without `Brightness`, `AutoGain` and `Gating`. |
| `[NightVisionRework] Brightness` | `1` | How bright the picture is, 0.3 - 3. |
| `[NightVisionRework] AutoGain` | `1` | Night vision adapts to the light: strong in the dark, turned down in bright rooms. |
| `[NightVisionRework] Gating` | `0.5` | How much a sudden bright light, such as a muzzle flash, darkens the picture for a moment, 0 - 1. |
| `[NightVisionRework] Bloom` | `0.5` | How much bright things glow, 0 - 1. 1 = original. |
| `[NightVisionRework] AmbientLight` | `0.2` | How much of the original game's extra light night vision adds everywhere, 0 - 1. It makes the picture flat. 1 = original. |
| `[NightVisionRework] Honeycomb` | `0` | 1 = the original game's honeycomb pattern over the picture. |
| `[NightVisionRework] FisheyeDistortion` | `0` | How much of the original fisheye lens night vision keeps, 0 - 1. 0 = flat, 1 = original. |
| `[NightVisionRework] DepthOfFieldStrength` | `2` | Multiplies `[NearDepthOfField] Strength` in night vision, 1 - 3, for the wide aperture of a real device. No effect while `[NearDepthOfField]` is off. 1 = no change. |
| `[NightVisionRework] DepthOfFieldDistance` | `2` | The same for its `NearDistance`, 1 - 5. |
| `[NightVisionRework] RearSightStrength` | `2` | Multiplies `[RearSightBlur] BlurStrength` in night vision, 1 - 3: the rear sight and the rest of the gun nearer than the front sight blur more. No effect while `[RearSightBlur]` is off. 1 = no change. |
| `[OpticsRework] Enabled` | `1` | Clear glass and sharp, realistic reticles for the magnified scopes: a red chevron in the ACOG, a Duplex in the 6x, a mil-dot in the 6-12x and a fine milling reticle in the 12x. They also replace the crosshair of the scope view when aiming from cover. 0 = the original scopes. |
| `[OpticsRework] GlassReflections` | `0` | Reflections on the glass while aiming, 0 - 1. 0 = clear, 1 = original. |
| `[OpticsRework] Scale` | `1` | Size of every reticle, 0.5 - 3. |
| `[OpticsRework] Opacity` | `1` | How solid the reticles are, 0.2 - 1. |
| `[OpticsRework] MinLineWidth` | `1.5` | Thinnest line in pixels, 1 - 10, so fine lines stay visible at low resolutions. |
| `[OpticsRework] AcogColor` | `Red` | ACOG: `Red`, `Green`, `Amber`, or `Custom` to use `AcogHue`. |
| `[OpticsRework] AcogHue` | `0` | ACOG color for `AcogColor=Custom`, in degrees: 0 red, 120 green, 240 blue. |
| `[OpticsRework] AcogBrightness` | `1` | ACOG: glow of the chevron, 0 - 2. 0 = black, above 1 it turns towards white. |
| `[OpticsRework] AcogSize` | `1` | ACOG: size of the reticle, 0.5 - 3. |
| `[OpticsRework] AcogChevronThickness` | `1` | ACOG: thickness of the chevron, 0.25 - 1.75 times the real one. It grows inwards, so the aim point stays put. |
| `[OpticsRework] AcogLineThickness` | `1` | ACOG: thickness of the post and range lines, 0.25 - 4 times the real ones. |
| `[OpticsRework] AcogHoldover` | `1` | ACOG: the post and range lines below the chevron. |
| `[OpticsRework] DuplexThinLine` | `1` | 6x: width of the thin lines, 0.25 - 4 times the real ones. |
| `[OpticsRework] DuplexThickLine` | `1` | 6x: width of the thick lines, 0.25 - 4 times the real ones. |
| `[OpticsRework] DuplexCenter` | `1` | 6x: size of the thin section in the middle, 0.5 - 3 times the real one. |
| `[OpticsRework] DuplexIlluminated` | `0` | 6x: 1 = light the center of the reticle. |
| `[OpticsRework] VariableLine` | `1` | 6-12x: width of the thin lines, 0.25 - 4 times the real ones. |
| `[OpticsRework] VariablePost` | `1` | 6-12x: width of the posts, 0.1 - 2 times the real ones. |
| `[OpticsRework] VariableFocalPlane` | `First` | 6-12x: `First` = the reticle grows with the zoom, `Second` = it stays the same size. |
| `[OpticsRework] VariableIlluminated` | `0` | 6-12x: 1 = light the center of the reticle. |
| `[OpticsRework] TmrLine` | `1` | 12x: width of the lines, 0.25 - 4 times the real ones. |
| `[OpticsRework] TmrHashMarks` | `1` | 12x: the hash marks every half mil. |
| `[OpticsRework] TmrIlluminated` | `0` | 12x: 1 = light the center of the reticle. |
| `[OpticsRework] IlluminatedColor` | `Red` | Color of the illuminated centers: `Red`, `Green`, `Amber`, or `Custom` to use `IlluminatedHue`. |
| `[OpticsRework] IlluminatedHue` | `0` | Their color for `IlluminatedColor=Custom`, in degrees: 0 red, 120 green, 240 blue. |
| `[OpticsRework] IlluminatedBrightness` | `1` | Glow of the illuminated centers, 0.1 - 2. Above 1 it turns towards white. |
| `[CrossMenu] Enabled` | `1` | Hold-R and hold-E cross menus with a mouse: each flick selects once, like a thumbstick, instead of selecting again every 100 mouse counts while the mouse keeps moving. 0 = original. |
| `[CrossMenu] Distance` | `100` | Mouse counts to move to select a slot, 20 - 2000. The original game uses 100. |
| `[CrossMenu] ReturnTime` | `150` | Milliseconds the mouse has to rest before the next flick selects again, 20 - 2000. |
| `[CharacterRotation] Enabled` | `1` | Turning around your character with the mouse, in the main menu and on the character screens: the view turns as far as you drag. The original game needs about ten drags for a full turn. |
| `[CharacterRotation] Speed` | `1` | How far a drag turns, 0.1 - 5. 1 = a full turn for half the width of a 16:9 screen. Doesn't depend on the in-game mouse sensitivity. |
| `[Crosshair] Enabled` | `1` | The crosshair shows the weapon's spread: tight when the shot is settled, wider while firing and turning, and faded out when the spread is too wide to aim with. 0 = original, which mostly shows the auto-aim radius and so widens as the aim settles. |
| `[Crosshair] Size` | `12` | Gap between the center and the arrows at the smallest spread, in pixels, 0 - 200. The original's settled crosshair has about 22. |
| `[Crosshair] Spread` | `1` | How far the spread pushes the arrows out, 0 - 10. 1 = the game's own scale, where the arrows mark about the farthest a shot can land; 0 = a fixed crosshair. |
| `[Crosshair] FadeStart` | `4.5` | Spread in degrees at which the crosshair starts to fade out, 0 - 20. About 0.2 at rest, 0.6 after a single shot, 0.8 in a fast turn, 6.6 walking. |
| `[Crosshair] FadeEnd` | `7` | Spread in degrees at which the crosshair is gone, 0 - 20. Both 20 = never (the game still fades it while moving). |
| `[QuickdrawPistol] Enabled` | `1` | Firing an empty primary or secondary weapon quickly draws the pistol instead of reloading (or switching to the secondary when it's out of ammo): the long gun is put away at once and the pistol comes up faster. Only when the pistol has rounds loaded. Reload still reloads, and the pistol key switches as usual. Mouse (or any button bound to Fire) only for now, not a gamepad trigger. |
| `[QuickdrawPistol] DrawSpeed` | `2` | How many times faster than normal the pistol comes up on an emergency draw, 1 - 10. 1 = the normal draw (0.67 s). |
| `[FieldOfView] Enabled` | `1` | Separate fields of view for first person, third person and the weapon in your hands. All are vertical degrees, the game's own unit: across a 16:9 screen, 51 is 81 degrees, 60 is 91, 70 is 102, 77 is 109 and 90 is 121. The defaults are the original game's. |
| `[FieldOfView] FirstPerson` | `51` | The view in first person, 40 - 120. Sights zoom in from it by their usual factor. |
| `[FieldOfView] ThirdPerson` | `51` | The view in third person: in cover, on ropes and ladders, 40 - 120. Aiming from cover zooms in from it by the usual factor. |
| `[FieldOfView] Weapon` | `29.7` | The first-person arms and weapon, 20 - 100. Higher makes them smaller and further away; from about 55 the ends of the sleeves can show. |
| `[WeaponRecentering] Enabled` | `1` | Where the gun is held at the hip. With `[FieldOfView] Weapon` wider than the original, most guns are also held closer to the camera, each by its own amount (all of it from 47.7), or the cut-off ends of the arms would show on some of them. Only for looks, and it works with any laser sight setting. |
| `[WeaponRecentering] Closer` | `0` | How far to move every gun towards the camera, -10 - 10. 0 = not at all, less than 0 = further away. |
| `[WeaponRecentering] Lower` | `0` | How far to lower every gun, -10 - 10. 0 = not at all. |
| `[WeaponRecentering] Center` | `0` | How far to move every gun towards the center of the view, -10 - 10. 0 = not at all. |
| `[VisualRecoil] Enabled` | `1` | Calmer-looking recoil on every weapon: the view moves smoothly to each shot's kick instead of jumping there, and a scope's reticle kicks up instead of dipping. Bullets go where they always did. |
| `[VisualRecoil] Vertical` | `0.8` | How much of the vertical kick is left, 0 - 1. The aim still climbs during automatic fire, which is real recoil. |
| `[VisualRecoil] Horizontal` | `0.2` | How much of the sideways kick is left, 0 - 1. |
| `[VisualRecoil] TravelTime` | `20` | Milliseconds the view takes to move most of the way to a shot's kick, 0 - 300. 0 = it jumps there in one frame, as in the original game. |
| `[RealisticMuzzleFlash] Enabled` | `1` | Realistic muzzle flash: smaller, dimmer and a muted orange instead of bright white, and different from shot to shot. Everybody's flashes, not just your own. |
| `[RealisticMuzzleFlash] Size` | `0.6` | Size of the flash, 0.2 - 1. 1 = the original game's. |
| `[RealisticMuzzleFlash] Brightness` | `1` | How bright and dense the flash is, 0.1 - 2. |
| `[RealisticMuzzleFlash] Light` | `0.4` | How much the flash lights up the surroundings, 0 - 1. 0 = not at all, 1 = the original game's. |
| `[RealisticMuzzleFlash] OriginalFlashesInThermal` | `1` | In thermal vision the flashes stay as big and white-hot as the original game's. |
| `[RealisticMuzzleFlash] Smoke` | `1` | Guns without a suppressor blast out smoke with every shot. Suppressed guns always have the original game's own, slower smoke. A change shows on guns drawn or picked up afterwards. |
| `[RealisticMuzzleFlash] SmokeAmount` | `2` | How much smoke guns without a suppressor give off, in groups of three puffs a shot, 1 - 8. A change shows on guns drawn or picked up afterwards. |
| `[RealisticMuzzleFlash] SmokeOpacity` | `0.09` | How dense a puff is, 0 - 1. A suppressed gun's are 0.08. |
| `[RealisticMuzzleFlash] SmokeSize` | `80` | How big the biggest puffs get, 5 - 300. A suppressed gun's are 40. |
| `[RealisticMuzzleFlash] SmokeSpeed` | `600` | How fast the fastest puffs leave the barrel, 0 - 3000. A suppressed gun's are 60. |
| `[RealisticMuzzleFlash] SmokeSpread` | `60` | How fast puffs drift sideways, 0 - 500. A suppressed gun's are 5. |
| `[RealisticMuzzleFlash] SmokeTime` | `0.8` | How long the longest puffs last, in seconds, 0.1 - 5. A suppressed gun's are 0.8. |
| `[RealisticMuzzleFlash] ThermalSmokeHeat` | `0.4` | How hot smoke looks in thermal vision, a suppressed gun's too, 0 - 1: 0.2 = like a wall, 1 = white-hot. It never hides anything hotter than itself, such as people. 0 = no smoke there, as in the original game. |
| `[Subtitles] Enabled` | `1` | Subtitles for the voice lines: story, radio, videos, your squad and your own orders. To correct or translate lines, see [docs/subtitles.md](docs/subtitles.md). |
| `[Subtitles] Style` | `Sharp` | `Sharp` = smooth letters at the screen's full resolution. `Soft` = the game's own low resolution letters, scaled up like the rest of its HUD. |
| `[BorderlessFullscreen] Enabled` | `1` | Fullscreen as a borderless window over the whole primary monitor, instead of exclusive fullscreen. Alt-tab is instant, and Windows keeps the monitor's color calibration and HDR. Switches while the game is running, but on a monitor with display scaling, restart the game after switching it on. |
| `[Supersampling] Enabled` | `0` | The game draws at a higher resolution than the one chosen in its video options, and the picture is scaled down to the screen. Smoother edges everywhere, at a high cost in performance. Needs `[BorderlessFullscreen]`. Restart the game after a change. |
| `[Supersampling] Factor` | `1.5` | How much higher, in each direction, 1 - 2. 1.5 = a bit over twice the pixels, 2 = four times. |
| `[HalfResolutionEffects] Enabled` | `0` | 1 = draws ambient occlusion and near depth of field at half their usual resolution: a little coarser, but much faster. Made for `[Supersampling]`, where the difference is hard to see. |
| `[Safety] PunkBusterGuard` | `0` | `1` = never run while PunkBuster's DLLs are loaded. |
| `[Debug] Log` | `0` | Write `HouseRules.log`. Warnings are always written. |
| `[FrameRateCap] Enabled` | `0` | Frame rate cap for testing. |
| `[FrameRateCap] Limit` | `60` | Frames per second, 1 - 1000. |
| `[WalkStats] Enabled` | `0` | Log the player's movement speed once a second (needs `Log=1`). |
| `[ExeDump] Enabled` | `0` | Write the decrypted game exe next to it (reverse engineering only). Read at game start. |

### Your own color grades

1. Switch `[ColorGrades]` on once. The mod creates a `ColorGrades` folder next to `HouseRules.ini`, with `Blank.png` in it.
2. Take a screenshot without a grade, and adjust its colors in a photo editor until you like it.
3. Do exactly the same to a copy of `Blank.png`, and save it as a PNG of the same size in that folder.
4. Set `Grade` to its file name, without `.png`. While the game runs, saving the file again updates the picture.

Only changes of color carry over, not blur, grain or vignettes. A file named like one of the mod's grades replaces it.

## Online play / PunkBuster

Single player only. **Remove `dinput8.dll` before playing online.** The game always loads its
PunkBuster DLLs, even with PunkBuster switched off in the multiplayer options; they stay idle
unless PunkBuster is enabled and you join a PunkBuster server. Modifying game code in memory is
exactly what PunkBuster looks for, so don't play on PunkBuster servers with this installed.

## Build

Requires Visual Studio with the C++ x86 tools. Run `build.bat`; output is `build\dinput8.dll`.
`install.bat` copies it into the game folder (found through Steam, or pass the `Binaries` path).

## Debugging tools (debug builds only)

`build.bat debug` builds a DLL with debugging tools for development and automated testing; player
builds leave them out entirely. They listen on the named pipe `\.\pipe\HouseRules` and are
driven by `tools/hr.py`, so an agent can start the game, set up a scene and check the result
without anyone at the keyboard. Single player only.

| Command | |
|---|---|
| `hr.py launch MAP` | Start the game straight into a map (e.g. `03_Convention_03`) and wait until the player has a pawn. |
| `hr.py maps [FILTER]` | Map names, from the game's files. |
| `hr.py open MAP` / `hr.py wait [MAP]` | Travel in a running game / wait until a map is loaded. |
| `hr.py state` | Map, location, view rotation, weapon, rounds loaded and in reserve. |
| `hr.py mark NOTE` | Save the player's map, location, view and weapon with a note to `docs/locations.tsv`, to find the place of an issue again: `open` the map, then `teleport` with the saved numbers. |
| F9 in the game, or `hr.py report [NOTE]` | Save this moment as an issue. F9 then pauses the game (in single player) and opens a text box for a description: Enter saves it, Esc leaves it for later. Adds a row to `docs/issues.tsv` and a folder `docs/issues/NNN` with a screenshot, the checkpoint save, the mod's settings and log, and `report.json` (position, weapon, cover, held keys, who and what is nearby, the player's properties, and the post-processing's live settings). |
| F8 in the game, `hr.py listen`, `hr.py say TEXT` | Prompt Claude Code from inside the game. F8 pauses the game (in single player) and opens a text box: Enter sends the prompt, Esc drops it. Each is saved in `docs/prompts` (not in the repository) with a screenshot, the map, position and weapon. `listen` waits for the next prompt that hasn't been taken, prints it and ends; `say` answers in the chat history above the text box. Prompts sent while nobody listens wait. In a Claude Code session started in this folder, `/listen` does the listening and answering. |
| `hr.py teleport X Y Z [PITCH YAW [ROLL]]` | Move the player (Unreal units) and optionally set the view (degrees). |
| `hr.py aim PITCH YAW [ROLL]` | Set the view. |
| `hr.py weapons` / `hr.py gadgets [FILTER]` | What can be given. |
| `hr.py weapon NAME` / `hr.py gadget NAME` | Give one, e.g. `weapon AK47`. Given weapons come with a cheat-sized reserve; follow with `ammo`. |
| `hr.py ammo [LOADED [RESERVE]]` | Set the rounds of the weapon in hand (default: a full magazine, reserve unchanged). |
| `hr.py attachment [NAME]` | The weapon in hand's attachment slots and the one fitted; with `NAME`, fit the matching one, e.g. `attachment reflex`. |
| `hr.py suppressor` | Put the weapon in hand's suppressor on. To take it off, give the weapon again. |
| `hr.py reflex` | The reflex sight: the weapon in hand's sight line, whether it's a measured one, whether the player is aimed in, and the first-person sight's last glass and dot draws. |
| `hr.py optics` | The magnified scope in hand: its type, zoom, the center and scale of the last reticle drawn, and the view in the gun's frame (its sight line, for `Vegas2::Weapons::SightLines`, while the gun holds still). |
| `hr.py cover [take | leave | peek left|right|up [aim] | ready]` | Take cover (holds the take-cover button until `leave`, or until the real button is pressed), lean or peek out, go back behind cover, leave; replies with the cover state. Aim and fire from cover with `exec NextScope` and `exec StartFire` / `exec StopFire`. |
| `hr.py pad [plug SLOT | unplug | real | hold BUTTONS [MS] | stick LX LY RX RY [MS] | option 0|1]` | The controller option, the slot in use and the vibration sent; simulate a controller in a slot, or none (`real` goes back to the real ones), press its buttons, move its sticks, or set the option. |
| `hr.py rearsight [trace]` | The rear sight blur: how much of it there is (0 at the hip, 1 aimed in), its focus distance (Unreal units), how many draws were marked as the gun's, whether the blur ran before the scene's small copies were made, and whether a scope reticle was masked. `trace` lists the last 500 frames instead: milliseconds, how far the gun is raised to the eye, and how much blur there is. |
| `hr.py draws [N]` | The next N draws (default 2000): each distinct one's pixel shader (size and hash), vertices, triangles (`call` is the draw method if it isn't DrawIndexedPrimitive: `up` marks the game's full-screen passes; `write` the color channels written, 1 2 4 8 = R G B A; `stencil` the stencil test, if it's on), blending, render target and count. |
| `hr.py gundraws [N] [sprites [fire]]` | Fires a shot and describes the blended draws of the first-person gun, such as the muzzle flash: shaders, textures, constants and vertices. `sprites` takes every draw of a few particle sprites instead, whoever's, and fires only with `fire`. |
| `hr.py textures PS [STAGES] [PREFIX]` | At the next draw with pixel shader `PS` (as `draws` prints it), save the textures bound to its first STAGES stages (default 4) as raw pixels, with their format, size and filtering (`D3DTEXTUREFILTERTYPE` numbers). |
| `hr.py vsconstants PS [COUNT] [SKIP]` | At the next draw with pixel shader `PS` (after skipping SKIP of them), its vertex shader (size and hash; the bytecode is saved to `Binaries\Screenshotss_<hash>.bin`) and its vertex shader constants c0 .. c(COUNT-1) (default 32). |
| `hr.py psconstants PS [COUNT] [SKIP]` | The same, with the pixel shader's constants instead. |
| `hr.py states PS [SKIP]` | Every render state and sampler state at the next draw with pixel shader `PS`, by their D3D9 numbers. |
| `hr.py recoil` | The last frames with a weapon in hand: milliseconds, the game's kick (up, right), the kick shown, the aim's pitch and yaw, and whether the view matrix was made by the mod. Rotator units (182 = 1 degree). |
| `hr.py motionblur` | The motion blur fix: how many frames of camera movement the last frame's blur covers, and the average frame time (ms). |
| `hr.py dof [show 0\|1]` | Near depth of field: whether it was drawn, or why not, its focus distance (Unreal units), whether the player is in cover and leaning out, how many draws were marked as the character's, and whether a reticle was masked. `show 1` shows the blur radius instead of the scene, white = the largest. |
| `hr.py menudof [show 0\|1]` | Menu depth of field: whether it was drawn, or why not, and its focus distance (Unreal units). `show 1` shows the blur radius instead of the scene: red beyond the focus, blue in front of it. |
| `hr.py ao [show 0\|1]` | Ambient occlusion: whether it was drawn, or why not. `show 1` shows the occlusion alone. |
| `hr.py hdr [fail \| specks 0\|1 \| curve 0\|1 \| measure\|shot [FILE] \| trace X Y \| profile FRAMES SKIP]` | HDR output: whether it's shown, or why not. `fail` acts as if setting it up had failed; switching HDR off and on tries again. `specks 0` leaves the white specks that anti-aliasing makes in 16 bits, to compare. `curve 0` shows highlights with the earlier curve, which went flat early and stayed saturated. Also check HDR with the game started through Steam (`steam://rungameid/15120`): its overlay changes how Direct3D behaves. `measure` tells how bright the picture is, in nits, and the scene's largest color values; `shot` does so in a muzzle flash. FILE (no spaces) gets the pixels as raw half floats, 1 = 80 nits. `trace` follows one pixel of the 16-bit scene through a frame's draws. `profile` times frames, also with HDR off, and leaves out parts of HDR (SKIP: the sum of 1 = excess, 2 = composition, 4 = showing) to find their cost. |
| `hr.py grade` | Color grades: whether one was drawn, or why not. |
| `hr.py voices [N]` / `hr.py voices show 0\|1` / `hr.py voices style hud\|debug` / `hr.py voices names 0\|1` / `hr.py voices wordless 0\|1` / `hr.py voices split 0\|1` / `hr.py voices say CUE SECONDS` | The last N voice lines (default 20): cue, speaker, when it started, how long it played / caption playing voice lines on the screen, from `subtitles/English.tsv`, or by cue name if not transcribed (on by default) / the captions' look: like the game's objective messages (`hud`, the default), or plain with cue names (`debug`) / show the cue name under each caption (on in the debug style) / show crying, screams and dying too (off by default) / show long captions in parts of at most two rows, in time with the voice (`subtitles/splits.tsv`; on by default) / caption a pretend line, to try the layout. |
| `hr.py videos` | The videos opened so far: name, whether it has timed captions (`subtitles/videos.tsv`), whether it is still open, frame and time. |
| `hr.py screenshot [nohud] [fire PS] [PATH]` | Save the next frame as a PNG (default `Binaries\Screenshots`) and print its path. `fire` fires a shot and saves the first frame that draws with pixel shader PS, to catch effects as short as a muzzle flash. |
| `hr.py cinematic 0\|1` | End or start cinematic mode, which locks the player's weapon and action buttons, e.g. after teleporting out of the prologue's opening. |
| `hr.py exec COMMAND` | Any console command, including R6's cheat commands; `exec exit` closes the game. |
| `hr.py crash main\|render\|thread` | Crash the game on that thread, to test the crash dumps. |
| `hr.py help` | Every command the running game accepts. |

Each prints the game's JSON reply and exits with 1 if the command failed. Known limits of starting
a map directly (with `launch` or `open`) instead of through the game's own loading: some maps have
a black sky (e.g. `01_OldVegas_01`, whose sky level isn't streamed in), and the engine can cull
visible objects (North Hall's resupply boxes stop being drawn from some spots). Neither is the mod.

**Crash dumps** (`src/Features/CrashDumps.h`). When the game crashes, a debug build writes
`crash_DATE_TIME.dmp` (some 25 MB) and a `.txt` summary to `Binaries\CrashDumps`, however the game was started, and a
`CRASH:` line to the log. The 10 newest are kept. `python tools\crash.py` reads the newest: where it crashed, the
registers and the calls that led there (`list` shows all, `all` adds the other threads). The mod's functions are
shown by name if the dump is from the installed build, whose `dinput8.pdb` `install.bat` copies along. There is
no dump if the game freezes or something ends its process from outside, or in the first moment of a start, until the
mod is loaded.

The test map is `03_Convention_03` (North Hall), which has resupply boxes for changing the loadout
in game. `teleport 6470 -1343 759 0 -90` puts the player in front of one (`R6InteractiveReplenish_3`).
To find actors around a spot, `python tools\frida\fr.py tools\frida\ue3.js near X Y Z RADIUS`
lists those within RADIUS units, nearest first.

## How it works

The Steam exe is wrapped by SteamStub, so its code is encrypted when Windows loads this DLL.
Patches are installed on the game's first `DirectInput8Create` call, after the stub has decrypted
the code. Every patch site is found by byte signature and checked before writing; if anything
doesn't match, that feature disables itself and the game runs unmodified.

**Mouse** (`src/Features/MouseSensitivity.h`). The game converts mouse input to view rotation as
`(int)(S * (int)aMouseX)`, where `S` is the menu sensitivity / 5 (sensitivity 1 = 0.2) and each
mouse count is 240 units of `aMouseX`, so sensitivity 1 turns 48 rotation units (~0.26 degrees)
per count. The hook replaces that block with the same math times `SensitivityScale`, optionally
carrying the sub-unit remainder over to the next frame.

While aiming, the game then multiplies the rotation by the zoom (1/12 at 12x) and drops the fraction of
each axis again, so slow movement does nothing and diagonals turn horizontal or vertical. A second
patch carries that remainder over too.

**Controller** (`src/Features/XInputController.h`). At startup the game keeps only the joysticks whose
product ID is listed in `PCKellerJoysticks.ini`, and reads only the wired Xbox 360 controller through
XInput. With any other controller it finds none and switches its own option off again. The mod adds a
joystick entry of its own for the game's XInput code to read, pointed at whichever slot the controller
is in, and pauses the game's entries for the same controller so a press doesn't count twice. It also
guards the options menu's 360 CONTROLLER tab, which the game could add twice, crashing on exit. The game
rounds the stick's turning down on every frame, up to three times, so at 12x a stick less than about
halfway out did nothing; `SmoothAiming` works it out from the game's own speeds and keeps the fractions.

**Stairs** (`src/Features/StairFix.h`). R6V2's stairs are ramps. In `APawn::physWalking`, R6 added a
branch for walking uphill on a slope that does the frame's move and then sets `Hit.Time = 0`,
so the following `stepUp(Delta * (1 - Hit.Time))` repeats the entire move. Because the pawn
floats ~2 units above the floor, the first move covers a fixed distance before touching the
ramp, so the shorter the frame the more of the move is doubled. Measured horizontal speed going
up stairs: 340 u/s walking speed on flat ground, ~1.15x on stairs at 60 fps and up to ~1.6x at
230 fps. The fix is a 2-byte jump that skips the forced `Hit.Time = 0`, which is the stock UE3
behavior; stair speed is then 340 u/s at any frame rate.

**Reflections** (`src/Features/ReflectionFix.h`). The Desert Eagle's metal reflects a cube map whose
smallest level (1x1) is black, and the GPU samples that level wherever the gun's normal map changes
sharply, which leaves hard black pixels that shimmer as the gun moves. The fix fills the 1x1 level
of any cube map with this flaw with the average color of the level above it.

**Texture blotches** (`src/Features/TextureBlotchFix.h`). The game's weapons package holds most weapon
textures only as 4x4 placeholders, and the full ones in `weapons.usdx`. The MTAR-21's sight has no full
ones, and a squadmate's gun shows its full ones only while the player carries the same gun. Nearly all placeholders have junk, often
black, in three of their 16 pixels. Stretched over a whole part that makes a dark blotch, and in a normal
map black also points into the surface, so no light reaches it. The fix gives those pixels the color of the
other 13. The parts stay as plain as the placeholder is.

**Shadow edges** (`src/Features/ShadowEdgeFix.h`). The game collects its shadows in a mask the size of
the screen, looking up each pixel's place in a shadow map or in a picture projected by a light. The GPU
picks how much of that texture to average by comparing neighboring pixels, and across an outline those
are far apart, so the pixels there get light from somewhere else: dashed, bright lines around anything in
shadow. The fix looks up single points instead. Anti-aliasing adds dots of its own, because the mask has one
value for a pixel that shows two objects; with it on, a pass over the mask spreads the shadow of the nearer
object by a pixel. It costs about 0.3 - 0.7 ms a frame at 2560x1440 on the development PC.
With the fix on, some textures also look very slightly sharper. Changing the texture filter and putting it
back is enough to cause that, although every setting reads the same afterwards; the graphics driver is the
likely reason, but that isn't proven.

**Head motion** (`src/Features/HeadMotionFix.h`). Characters' heads and eyes are moved by a
simulation that advances one step per frame without looking at the time, so at 250 fps their eyes
dart around about 13 times a second instead of 1.5 at 30 fps. The fix advances it at a fixed rate and blends
between steps on the frames in between.

**Ropes** (`src/Features/RopeFix.h`). The game moves ropes, cables and other soft bodies by a fixed
1/30 s per frame, so at 300 fps they run ten times too fast and jitter. The fix runs 30 steps a
second and blends between them. It also damps hanging ropes, which otherwise never come to rest:
they have an air resistance, but the game doesn't apply it. The points where someone holds a rope
still follow their hands every frame.

**Obstacles** (`src/Features/ObstacleFix.h`). Characters following a path walk around the actors in their
way, and the game counts actors without collision among them. In the Mission 1 parking garage, the headlight
beams of the vans are such actors, and squadmates in the corner next to one can't find a way around it. The
fix takes actors without collision off the list of obstacles.

**Doorway occlusion** (`src/Features/DoorwayOcclusionFix.h`, `src/Features/DoorwaySize.h`). The game finds
the rooms to draw by going through the doorways in view, and skips those under 16 pixels, measured as if the
screen were 1280x720. In a long room the next one vanishes while its doorway is still easy to see through.
Some zones of a level have other limits, so it can also come back a few steps further away. The fix counts
doorways as larger, which lowers all of these limits. A wide field of view makes doorways smaller on screen,
so `FieldOfView` sizes them as the original one would, with or without this fix.

**Motion blur** (`src/Features/MotionBlurFix.h`). The game blurs by how far things moved on the
screen since the previous frame, so the blur shrinks as the frame rate rises: the same turn blurs by
6.4 pixels at 30 fps and by about half a pixel at 400. The fix gives the game the camera's position
from 1/30 s ago as the previous one, and extends the movement of moving objects to match. The
first-person gun has a camera of its own and keeps the game's values, so it stays sharp.

**Ambient occlusion** (`src/Features/AmbientOcclusion.h`). Drawn between the lit scene and the fog, into
the game's own scene target, from the depth pass the game already makes. It compares the directions from
each point to pairs of points on opposite sides of it: 180 degrees apart on a flat surface, less in a
corner. That takes no surface normals, which the game doesn't store. It costs about 0.9 ms a frame at
2560x1440 on the development PC.

**Color grades** (`src/Features/ColorGrades.h`). Each grade is a lookup table, a 32 x 32 x 32 volume texture that says what
each color turns into, so they all cost the same: too little to measure at 2560x1440 on the development PC. The pass goes over
the picture right after the game's post-processing for normal vision and before the HUD. Night and thermal vision have
post-processing shaders of their own, which it doesn't touch.

**Borderless fullscreen** (`src/Features/BorderlessFullscreen.h`). The game stays in its own fullscreen mode, with the
resolution chosen in its menu, but its Direct3D device is made a windowed one (a patch of one instruction where the game
fills in the present parameters), and its window loses its frame and covers the primary monitor. Direct3D stretches the
picture over it. The game's Brightness is a gamma ramp for the monitor, which Direct3D only uses in exclusive
fullscreen, so a full-screen pass over the finished frame does the same. Switching it makes the game reset its device, as
after a change in its display settings. Below the desktop's resolution, the mouse position is converted from
the window's pixels to the game's, or the menu cursor would be in the wrong place. When the game's window opens, the mod
brings it to the front once, as Direct3D does in exclusive fullscreen; otherwise it would open behind any window clicked
while the game was loading. It also turns off Windows' "Not Responding" cover for the game: the game doesn't answer
Windows while it loads behind the startup movies, so clicking then made it look frozen.

**Supersampling** (`src/Features/Supersampling.h`). The game's viewport gets the chosen resolution times `Factor`, so its
views, HUD and menus follow by themselves, and that size is added to the display modes Direct3D lists, or the game would
pick a smaller one. Windows would shrink the picture by skipping pixels, so a pass over the finished frame averages them
first. The video options are given the chosen resolution back after each device update, or they'd save the higher one, and
the crosshair's parts, which have fixed sizes in pixels, are scaled while it's drawn.

**Half resolution effects** (`src/Features/HalfResolutionEffects.h`). Ambient occlusion works at a quarter of the
resolution instead of half, and near depth of field at half, with one more pass that lays its result over the sharp scene.
The rear sight blur always works at half. Frame times next to a planter in North Hall, on the development PC (RTX 3060,
2560x1440), without and with it: about 5 and 4 ms without supersampling, 10.4 and 8 ms at 1.5, 19 and 13 ms at 2.

**Rear sight blur** (`src/Features/RearSightBlur.h`, `src/Features/LensBlur.h`). While aiming, the farthest
part of the gun below the screen center is taken as the front sight, and parts nearer than it blur by the
difference between 1/distance and 1/focus distance, as in a camera. The gun's own pixels are marked in the
depth pass (`src/Features/SceneDepth.h`), so a wall close by is never taken for the front sight. Focal length and aperture would only
scale that same number, so there is one strength setting. The blurred parts are spread in a layer of their
own over the sharp scene, so their edges are soft too. The game never draws what the gun hides, so the scene
behind those edges is filled in from the colors around them, and the real background eases into
that, except around the aiming point, so the gun's outline doesn't show in it. The game's motion blur would
stop at that outline as well, so while aiming, the mod blurs the background behind the gun in its place. It costs about 1.1 ms a frame while aiming and turning (`Style=Simple` about 0.6), at
2560x1440 on the development PC.

**Near depth of field** (`src/Features/NearDepthOfField.h`). While the player is in cover with the camera behind their shoulder, leaning out or not, what is
closer to the camera than `NearDistance` blurs, more the closer it is, and spreads softly over the sharp scene behind. If
what the player aims at is closer than that, it's sharp, and only what is still closer blurs. It goes by the pawn's
cover action, not the take-cover button, which can be held with nothing to take cover behind. It costs about 1 ms a
frame at 2560x1440 on the development PC, and nothing while the camera faces the character, which it does when a tucked-in player looks towards the cover. `OutOfCover` adds the same in first person, except on the way into
cover and in the menus. The gun is marked in the depth pass (`src/Features/SceneDepth.h`) and left out there. It runs before the rear
sight blur, which fills in the background behind the gun's soft edges from the scene around it.

**Menu depth of field** (`src/Features/MenuDepthOfField.h`). In the main menu's map, which is also behind the Outfitting
screen, it focuses on the nearest substantial thing where the player's character stands and blurs the rest by the
difference between 1/distance and 1/focus distance, as in a camera. The aperture is wider than a real one, and the blur is
capped, and weaker in front of the focus. It does nothing in missions, the Outfitting screen at supply crates included.

**Character rotation** (`src/Features/CharacterRotation.h`). The menu's camera circles the character on a matinee, and a drag
sets its play rate, from the last mouse step of each frame. So the distance dragged hardly mattered, and the frame rate did.
The mod adds up the distance instead and sets the rate that covers it. Positions are the Windows cursor's, which the
in-game sensitivity doesn't affect. The controller's stick goes through another function and is unchanged.

**Outfitting lighting** (`src/Features/OutfittingLighting.h`). Three spotlights in the menu's map light only the character
on the Outfitting screen: from above, from behind and, dimly, from the front. `Broad` turns up the one in front.
`Fashion` moves the other two to the character's sides, opposite each other. The room isn't affected by these lights, so it stays as it is.

**Scope clipping** (`src/Features/ScopeClippingFix.h`). The rifle scope sits so low on the MP5 and UMP45
that their front sight sticks up through the bottom of its tube. The front sight is part of the gun's
mesh, so while you aim through that scope, the fix draws your gun without the front sight's triangles.

**Iron sight alignment** (`src/Features/IronSightAlignment.h`). Each weapon's config holds the position and angle of the
gun while aiming with iron sights, and on some guns they leave the front and rear sights out of line. The feature writes corrected ones,
worked out from the sights' own geometry, into the config in memory, never into the game's files. The G36C and Type 05 are left alone: their sights
are modeled wrong and need new geometry first. Mods that edit `DefaultWeaponsConfig.ini` can move the guns too. The sight alignment and
the laser's built-in turns are measured with the game's original file.

**Visual recoil reduction** (`src/Features/VisualRecoil.h`). Only changes how recoil looks: bullets follow the aim,
which the kick never touches. The game jumps to each shot's
kick in one frame, to one side and the other in turn, and only the view gets the kick, not the gun. A 6x scope
magnifies the gun about four times more than the world, so its reticle leaps around, and an upward kick makes it dip
below the target. The feature moves the view to the kick over `TravelTime`, scales it by `Vertical` and `Horizontal`,
and in such a scope turns the vertical kick over, so the reticle rises instead. It also makes the frame's view matrix itself while there
is a kick: the game's comes from a sine table with steps of 0.02 degrees, 20 pixels for a 6x scope's reticle at 1440p.

**Realistic muzzle flash** (`src/Features/RealisticMuzzleFlash.h`). The game's flash is eight or so sprites added on top
of each other, which makes it solid white. The feature draws the same sprites with its own shader: smaller, a muted
orange, and some shots a soft glow, others a broken flare with sparks. The smoke (`MuzzleSmoke.h`) is a copy of the
suppressed flash's particle emitter with faster, bigger puffs, added to every other flash.

**Night vision rework** (`src/Features/NightVisionRework.h`). The original picture is pale because of extra light from
everywhere, a color strip that is steep at the dark end, and a fixed gain of 1.5 that cuts off at white. The mod draws the
post-processing with its own copy of the game's shader (`src/Shaders/NightVision.hlsl`), where the gain adapts and a curve
leaves room at the top. `NightVisionGain.hlsl` measures the scene's smallest copy into a 1x1 target that eases from frame to
frame, so nothing is read back from the graphics card. Gating compares how much bright light is in view now with its slow
average, so a quick turn towards a lamp dims the picture for about a second too. The honeycomb is a HUD draw with a 16x16
tile, recognized by its content and skipped. The lens is game data, like thermal vision's (`VisionFisheye.h`, shared).
The depth of field multipliers only set two numbers in `NearDepthOfField.h`. With a strength above 1, its blur then runs at half
resolution with a shader of its own (`NearDepthOfFieldWide.hlsl`): the usual 40 samples show as stripes in discs that large, and
turning the samples per pixel costs 6 ms a frame at full size but 0.2 ms at half.
In debug builds `python tools\hr.py nightvision` tells the scene's average brightness, the gain and the gate. Many places
aren't dark even so: the parking garage at the start of `01_OldVegas_05` is the darkest tested.

**Thermal vision rework** (`src/Features/ThermalVisionRework.h`). The fisheye lens is two numbers in the game's
post-processing data, which the feature overwrites. The colors come from a palette texture, 256 steps from cold to
hot, and for `WhiteHot` and `BlackHot` the feature swaps in its own for the draw that uses it. The smoke
(`SmokeHeat.h`) is shared with the realistic muzzle flash, which decides about it whenever it's on. An emitter has a second material for thermal vision, and the
suppressed flash's smoke came without one, so it wasn't drawn there. The feature fills it in and draws the smoke with a
shader that gives it one warmth, however many puffs overlap, and fades it out in front of anything hotter.

**First-person shadow** (`src/Features/FirstPersonShadow.h`, debug builds only, experimental, `[FirstPersonShadow]
Enabled=1`). The player's body is there in first person, animated but hidden, and the game leaves hidden meshes out when
it picks what casts a shadow. The feature lets the player's own body through there, and keeps the body from shadowing
itself, which would be drawn across the view. It also keeps the body's shadow off the arms and gun in
view, which it would darken. Only lights with realtime shadows show it.

**HDR output** (`src/Features/HdrOutput.h`, debug builds only, experimental, `[HdrOutput] Enabled=1`). The game works out
light brighter than white, but its 8-bit scene cuts it off. The feature gives the scene 16 bits, makes the game's picture
from a copy that is cut off as before, and adds what was cut off at the end, under the HUD. Direct3D 9 can't show HDR, so
the result is shared with a Direct3D 11 device and laid over the window with DirectComposition. Needs HDR on in Windows and
`[BorderlessFullscreen]`.

- Cost at 2560x1440 on an RTX 3060, V-sync off: 0.95 ms a frame in North Hall (5.55 to 6.50), 1.2 in Three Kingdoms Casino,
  1.25 in Presidio, 1.6 in Theater. The render thread must never wait for the graphics card or for Direct3D 11: that
  cost 3 ms more.
- It shows best where the map is dark with lamps in it (Theater, `Mb02_Dantes_01`), and hardly at all in dark offices.
- Clouds near the sun come out brighter in the game's own picture too, since 16-bit blending isn't cut off at white.
- Color grades apply to what was cut off, too. Their tables end at white, so a brighter color is scaled down until its
  brightest channel is white, graded, and scaled up again. The copy that tells the HUD from the scene is taken after the
  grade (`g_afterGrade` in `ColorGrades.h`); taken before it, the grade counts as HUD and hides the highlights.
- Not seen on an HDR monitor yet. Small shiny spots may flicker, above all in Presidio (`Mb13_Presidio`).
- To compare frame times, turn the game's V-sync off and wait 12 seconds after any change of `Enabled`: it resets the
  device, and the game runs 2 ms slower for up to 10 seconds after a reset.

**Options menu** (`src/Features/OptionsMenu.h`, debug builds only, experimental, `[OptionsMenu] Enabled=1`, restart after
a change). A HOUSE RULES tab in the game's own options menu, in the main menu and in the pause menu, with a first selection
of settings. The page is an object of the game's own page class, with copies of the VIDEO page's function tables in which
the functions that fill and answer it are replaced, and a layout from the game's files that no menu uses. Choosing a value
writes it to `HouseRules.ini`, and the mod reloads it as usual. The menu's limit of five tabs is raised by one.
The game scrolls a list when it has more rows than its visible row count (`ListVisibleRows`): 14 on the page, and in a dropdown as
many as fit on the screen below its row. The game's `SetRow` resets that count to all rows, so `Refresh` sets it again.
A dropdown is centered on the current value only when it opens (`ListFlagCentered`): pointing at a value selects it, so a list that
stayed centered would run away under the pointer.

**Menu scrolling** (`src/Features/MenuScrolling.h`, debug builds only, experimental, `[MenuScrolling] Enabled=1`, live). The mouse
wheel in the game's menus. The game sends each notch as a key press and a release, and its menus count both: a notch moved two
rows, and wrapped around at the ends. Now it counts once and stops at the ends, and a list with more rows than it shows scrolls by
`RowsPerNotch` (3). Every menu uses the same list code, so this covers them all. Keyboard and controller aren't affected.

## Repository layout

- `src/` - the DLL: `main.cpp` (proxy exports, install/remove), `Core/` (config, log, signature
  scan, patches, MinHook wrapper), `Vegas2/` (facts about the game: signatures, offsets, names),
  `Features/` (one header per feature)
- `src/Subtitles.rc` - the subtitles' text as resources in the DLL. The build writes them from `subtitles/`
  (`tools/pack_subtitles.ps1`): approved lines only, without the notes
- `src/Shaders/` - the mod's HLSL shaders and their compiled headers (`tools/compile_shaders.py`)
- `third_party/minhook` - MinHook v1.3.4, unmodified, for function hooks
- `tools/crash.py` - reads the crash dumps of a debug build
- `tools/hr.py` - client for the debugging tools of a debug build
- `docs/weapon-properties.md` / `.csv` - every weapon's damage, spread, recoil and so on in the unmodified
  game, and how the game uses them (written by `tools/weapon_properties.py`)
- `docs/subtitles.md` - how players correct or translate subtitles; the ini's `[Subtitles]` comment points to it
- `docs/locations.tsv` - places of issues found while playing, saved with `hr.py mark`
- `docs/issues.tsv`, `docs/issues/` - issues reported with F9 while playing a debug build; the screenshots and saves aren't in the repository
- `tools/transcripts.py` - review page for the drafted voice lines (`python tools\transcripts.py`; needs the
  extracted audio, which isn't in the repository); saves to `subtitles/English.tsv`
- `tools/caption_splits.py` - splits long captions into timed parts (`subtitles/splits.tsv`); the review page runs it on every save
- `tools/frida` - Frida scripts for inspecting the running game (`ue3.js` browses UE3 objects)
- `tools/` - Python helpers used for the reverse engineering: `pe.py` / `disx.py` (PE reading and
  disassembly, needs `capstone`), `upk.py` (reads the game's UE3 packages: `.u` scripts, `.uppc` configs),
  `ghidra/DecompileAt.java` (headless decompile of chosen functions; Ghidra 11.4 can't load
  scripts under JDK 25, use JDK 21)
- `re/` - local analysis files; game binaries and Ghidra projects are not committed

## License

MIT, see [LICENSE](LICENSE). MinHook (`third_party/minhook`), compiled into `dinput8.dll`, is under its own
BSD 2-Clause license, reproduced in the same file. Distribute that notice with any build of the DLL.
