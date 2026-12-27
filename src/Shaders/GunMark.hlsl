// Marks the player's own gun in the game's depth pass target (see SceneDepth.h): drawn into blue alone,
// which the game always leaves at 0.
//
// Compile with tools/compile_shaders.py, which writes GunMark.ps.h.

float4 main() : COLOR0
{
    return float4(0, 0, 1, 0);
}
