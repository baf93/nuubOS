#pragma once
#include <string>

class Serializer;

// nuubOS: nuubos-emud drives this Flycast over stdin (nuubos_control.cpp).
namespace nuubos {
// NUUBOS_STATE_BASE is set: started by nuubos-emud. Without it Flycast
// behaves as upstream.
bool active();
// After the command line is read, before the settings are loaded.
void init();
// Main loop, before each frame: runs the commands received. False = nothing
// to draw now (loading or paused).
bool process();
// The game is loaded: the state it was started from (NUUBOS_ENTRY_STATE).
void loadEntryState();
// Exit: the last state is on the disk.
void finish();
// Bezel and performance overlay, inside the frame's ImGui pass.
void drawOverlay();
// Where the picture goes on a w x h screen, for a picture of shape aspect
// that Flycast would put at (dx, dy) with equal borders: nuubOS's Aspect
// Ratio and Picture Position.
void placePicture(int w, int h, float& aspect);
void pictureOrigin(int w, int h, int dx, int dy, int& x, int& y);
// Filter of the picture on the screen: the FILTER of the quad shader.
int filter();
// Files shared with the libretro core.
std::string arcadeSavePath();
std::string cachePath(const std::string& file);
}
