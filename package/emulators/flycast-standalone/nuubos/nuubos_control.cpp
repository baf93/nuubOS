// nuubOS: the emulation service (nuubos-emud) drives this standalone Flycast
// as it drives RetroArch: one command a line on stdin, RetroArch's replies on
// stdout (docs/dev/emulation.md "Standalone emulators"; PPSSPP's twin is
// UI/NuubosControl.cpp of its patch 0010).
//
// Environment:
//   NUUBOS_STATE_BASE   <states folder>/<content name>: slot n is .state<n>
//                       (.state for 0, .state.auto for -1), as RetroArch
//   NUUBOS_ENTRY_STATE  state to start from
//   NUUBOS_SCREENSHOTS  folder for SCREENSHOT (<content name>-<date>.png)
//   NUUBOS_SAVES        folder of the arcade games' settings and scores
//   NUUBOS_CONFIG       the user's settings
//   NUUBOS_PICTURE_*    Aspect, Position and Filter of nuubOS's settings
//   NUUBOS_RA_BEZEL     the bezel (NUUBOS_RA_THEME_BEZEL: the theme's parts)
//   NUUBOS_OSD_FONT     font of the performance overlay
//
// Commands: SAVE_STATE_SLOT n, LOAD_STATE_SLOT n ("<cmd> n OK|FAILED"),
// SET_PAUSED 0|1, QUIT, RESET, SCREENSHOT, FAST_FORWARD, SET_MUTED 0|1,
// GET_FPS, GET_DISK, SET_DISK_EJECTED 0|1, SET_DISK_INDEX n (.m3u games),
// MENU_TOGGLE (Flycast's own menu), OSD_TEXT <line>.
#include "nuubos_control.h"
#include "nuubos_bezel.h"

#include "archive/rzip.h"
#include "cfg/option.h"
#include "emulator.h"
#include "gui.h"
#include "gui_util.h"
#include "hw/pvr/Renderer_if.h"
#include "hw/pvr/pvr_regs.h"
#include "imgread/common.h"
#include "imgui_driver.h"
#include "input/gamepad.h"
#include "oslib/storage.h"
#include "serialize.h"
#include "stdclass.h"
#include <stb_image_write.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <sys/resource.h>
#include <unistd.h>
#include <zlib.h>

extern bool game_started;
extern u32 kcode[4];
extern u16 rt[4], lt[4];

namespace nuubos {

static bool isActive;
static std::string stateBase, screenshots;
static std::mutex queueLock, outLock;
static std::deque<std::string> queue;
static bool wantPause, paused;
static std::string osdText;
static std::vector<std::string> discs;
static int disc;
static bool trayOpen;
static std::thread writer;
static std::atomic<u32> vblanks;

static std::string env(const char *name) {
	const char *v = getenv(name);
	return v ? v : "";
}

bool active() {
	return isActive;
}

static void reply(const std::string& line) {
	std::lock_guard<std::mutex> _(outLock);
	std::string out = line + "\n";
	(void)!write(STDOUT_FILENO, out.data(), out.size());
}

// read(2), not stdio: a thread blocked in fgets() holds stdin's lock and
// exit() then waits for it for ever.
static void readerThread() {
	std::string pending;
	char buf[512];
	for (;;) {
		ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			break;
		pending.append(buf, n);
		size_t eol;
		while ((eol = pending.find('\n')) != std::string::npos) {
			std::string line = pending.substr(0, eol);
			pending.erase(0, eol + 1);
			if (!line.empty() && line.back() == '\r')
				line.pop_back();
			std::lock_guard<std::mutex> _(queueLock);
			queue.push_back(line);
		}
	}
	// emud went away: nobody can end the game any more.
	std::lock_guard<std::mutex> _(queueLock);
	queue.push_back("QUIT");
}

// ---- discs: an .m3u is a list of them, one a line ----

static void readDiscs() {
	std::string& path = settings.content.path;
	if (get_file_extension(path) != "m3u")
		return;
	std::string folder = path.substr(0, get_last_slash_pos(path) == std::string::npos ? 0 : get_last_slash_pos(path) + 1);
	std::ifstream list(path);
	for (std::string line; std::getline(list, line); ) {
		while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
			line.pop_back();
		if (line.compare(0, 3, "\xef\xbb\xbf") == 0)
			line.erase(0, 3);
		if (line.empty() || line[0] == '#')
			continue;
		discs.push_back(line[0] == '/' ? line : folder + line);
	}
	if (!discs.empty())
		path = discs[0];
}

static bool insertDisc(int index) {
	if (index < 0 || index >= (int)discs.size())
		return false;
	try {
		emu.insertGdrom(discs[index]);
	} catch (const FlycastException& e) {
		WARN_LOG(COMMON, "nuubos: disc %d: %s", index, e.what());
		return false;
	}
	disc = index;
	trayOpen = false;
	return true;
}

// ---- states: Flycast's own file, under RetroArch's names ----

// The start of the file, as in nullDC.cpp's SavestateHeader. nuubOS keeps
// the disc in the drive where upstream may have a picture.
struct Header {
	char magic[8];
	u64 creationDate;
	u32 version;
	u32 extraSize;
};
struct Extra {
	char magic[8];
	u32 disc;
	u32 zero;
};
static const char MAGIC[] = "FLYSAVE1", DISC_MAGIC[] = "NUUBDISC";

static std::string statePath(int slot) {
	if (slot < 0)
		return stateBase + ".state.auto";
	return stateBase + (slot == 0 ? ".state" : ".state" + std::to_string(slot));
}

static bool writeState(const std::string& path, const std::vector<u8>& data, const std::vector<u8>& extra) {
	const u32 chunk = 1024 * 1024;
	std::string tmp = path + ".tmp";
	FILE *f = fopen(tmp.c_str(), "wb");
	if (f == nullptr)
		return false;
	Header header{};
	memcpy(header.magic, MAGIC, sizeof(header.magic));
	header.creationDate = time(nullptr);
	header.version = Deserializer::Current;
	header.extraSize = extra.size();
	const u8 zipMagic[8] = { '#', 'R', 'Z', 'I', 'P', 'v', 1, '#' };
	const u64 size = data.size();
	bool ok = fwrite(&header, sizeof(header), 1, f) == 1
		&& fwrite(extra.data(), 1, extra.size(), f) == extra.size()
		&& fwrite(zipMagic, sizeof(zipMagic), 1, f) == 1
		&& fwrite(&chunk, sizeof(chunk), 1, f) == 1
		&& fwrite(&size, sizeof(size), 1, f) == 1;
	std::vector<u8> zipped(compressBound(chunk));
	for (size_t at = 0; ok && at < data.size(); at += chunk) {
		uLongf len = zipped.size();
		ok = compress2(zipped.data(), &len, &data[at], std::min<size_t>(chunk, data.size() - at), 1) == Z_OK;
		const u32 len32 = len;
		ok = ok && fwrite(&len32, sizeof(len32), 1, f) == 1 && fwrite(zipped.data(), 1, len, f) == len;
	}
	ok = fflush(f) == 0 && ok;
	ok = fsync(fileno(f)) == 0 && ok;
	ok = fclose(f) == 0 && ok;
	if (ok)
		ok = rename(tmp.c_str(), path.c_str()) == 0;
	if (!ok)
		unlink(tmp.c_str());
	return ok;
}

static void pngBytes(void *context, void *data, int size) {
	auto& out = *(std::vector<u8> *)context;
	out.insert(out.end(), (u8 *)data, (u8 *)data + size);
}

struct Picture {
	std::vector<u8> rgb;
	int w = 0, h = 0;
};

static Picture lastPicture(int width) {
	Picture p;
	p.w = width;
	if (renderer == nullptr || !renderer->GetLastFrame(p.rgb, p.w, p.h))
		p.rgb.clear();
	return p;
}

static bool writePicture(const std::string& path, const Picture& p) {
	std::vector<u8> png;
	if (p.rgb.empty())
		return false;
	stbi_flip_vertically_on_write(0);
	stbi_write_png_to_func(pngBytes, &png, p.w, p.h, 3, p.rgb.data(), 0);
	FILE *f = fopen((path + ".tmp").c_str(), "wb");
	if (f == nullptr)
		return false;
	bool ok = fwrite(png.data(), 1, png.size(), f) == png.size();
	ok = fclose(f) == 0 && ok;
	return ok && rename((path + ".tmp").c_str(), path.c_str()) == 0;
}

static void waitWriter() {
	if (writer.joinable())
		writer.join();
}

// The game stands still only while its memory is copied; the file is
// squeezed and written behind it.
static bool saveState(int slot) {
	if (!dc_savestateAllowed())
		return false;
	waitWriter();
	Serializer count;
	dc_serialize(count);
	auto data = std::make_shared<std::vector<u8>>(count.size());
	Serializer ser(data->data(), data->size());
	dc_serialize(ser);
	Extra extra{};
	memcpy(extra.magic, DISC_MAGIC, sizeof(extra.magic));
	extra.disc = disc;
	auto picture = std::make_shared<Picture>(lastPicture(320));
	writer = std::thread([=]() {
		ThreadName _("Flycast-state");
		setpriority(PRIO_PROCESS, 0, 5);
		const std::string path = statePath(slot);
		std::vector<u8> bytes((const u8 *)&extra, (const u8 *)(&extra + 1));
		writePicture(path + ".png", *picture);
		bool ok = writeState(path, *data, bytes);
		reply("SAVE_STATE_SLOT " + std::to_string(slot) + (ok ? " OK" : " FAILED"));
	});
	return true;
}

static bool loadState(const std::string& path) {
	waitWriter();
	hostfs::File *f = hostfs::storage().openFile(path, "rb");
	if (f == nullptr)
		return false;
	Header header{};
	RZipFile zip;
	if (f->read(&header, sizeof(header), 1) != 1 || memcmp(header.magic, MAGIC, sizeof(header.magic))) {
		// Another emulator's (the libretro core's): emud starts those there.
		WARN_LOG(SAVESTATE, "nuubos: %s is not a Flycast state", path.c_str());
		delete f;
		return false;
	}
	Extra extra{};
	if (header.extraSize == sizeof(extra))
		(void)!f->read(&extra, sizeof(extra), 1);
	else
		f->seek(header.extraSize, SEEK_CUR);
	if (!zip.Open(f, false)) {
		delete f;
		return false;
	}
	std::vector<u8> data(zip.Size());
	const bool whole = zip.Read(data.data(), data.size()) == data.size();
	zip.Close();
	if (!whole)
		return false;
	try {
		if (!memcmp(extra.magic, DISC_MAGIC, sizeof(extra.magic)) && (int)extra.disc != disc)
			insertDisc(extra.disc);
		Deserializer deser(data.data(), data.size());
		emu.loadstate(deser);
	} catch (const std::exception& e) {
		WARN_LOG(SAVESTATE, "nuubos: %s: %s", path.c_str(), e.what());
		return false;
	}
	trayOpen = false;
	return true;
}

void loadEntryState() {
	const std::string path = env("NUUBOS_ENTRY_STATE");
	if (isActive && !path.empty())
		NOTICE_LOG(SAVESTATE, "nuubos: starting from %s: %s", path.c_str(), loadState(path) ? "ok" : "failed");
}

void finish() {
	waitWriter();
}

// ---- commands ----

// Runs f with the machine standing still.
template<typename F>
static bool standing(F f) {
	const bool run = gui_state == GuiState::Closed;
	bool ok = false;
	if (run)
		emu.stop();
	ok = f();
	if (run)
		emu.start();
	return ok;
}

static bool inGame() {
	return game_started && gui_state != GuiState::Loading && gui_state != GuiState::Main;
}

static void screenshot() {
	char stamp[32];
	time_t now = time(nullptr);
	struct tm tm;
	if (screenshots.empty())
		return;
	localtime_r(&now, &tm);
	strftime(stamp, sizeof(stamp), "%y%m%d-%H%M%S", &tm);
	const std::string name = stateBase.substr(stateBase.rfind('/') + 1);
	auto picture = std::make_shared<Picture>(lastPicture(0));
	waitWriter();
	writer = std::thread([=]() { writePicture(screenshots + "/" + name + "-" + stamp + ".png", *picture); });
}

// The speed of the machine: its vertical blanks a second.
static void replyFps() {
	static u32 lastCount;
	static u64 lastTime;
	static float fps;
	const u64 now = getTimeMs();
	const float nominal = SPG_CONTROL.isPAL() ? 50.f : 59.94f;
	if (now - lastTime >= 300) {
		const u32 count = vblanks;
		fps = lastTime != 0 && now - lastTime < 5000 ? (count - lastCount) * 1000.f / (now - lastTime) : nominal;
		lastCount = count;
		lastTime = now;
	}
	char out[64];
	snprintf(out, sizeof(out), "GET_FPS %.2f 0 %.2f", fps, nominal);
	reply(out);
}

static void run(const std::string& line) {
	const size_t space = line.find(' ');
	const std::string cmd = line.substr(0, space);
	const std::string arg = space == std::string::npos ? "" : line.substr(space + 1);
	const int n = atoi(arg.c_str());

	if (cmd == "SAVE_STATE_SLOT") {
		if (!inGame() || !standing([n]() { return saveState(n); }))
			reply(cmd + " " + std::to_string(n) + " FAILED");
	} else if (cmd == "LOAD_STATE_SLOT") {
		const bool ok = inGame() && standing([n]() { return loadState(statePath(n)); });
		reply(cmd + " " + std::to_string(n) + (ok ? " OK" : " FAILED"));
	} else if (cmd == "SET_PAUSED") {
		wantPause = n != 0;
		reply(wantPause ? "SET_PAUSED 1" : "SET_PAUSED 0");
	} else if (cmd == "QUIT") {
		waitWriter();
		gui_cancel_load();
		dc_exit();
	} else if (cmd == "RESET") {
		if (inGame())
			emu.run([]() { emu.requestReset(); });
	} else if (cmd == "SCREENSHOT") {
		if (inGame())
			screenshot();
	} else if (cmd == "FAST_FORWARD") {
		settings.input.fastForwardMode = !settings.input.fastForwardMode;
	} else if (cmd == "SET_MUTED") {
		settings.aica.muteAudio = n != 0;
	} else if (cmd == "GET_FPS") {
		replyFps();
	} else if (cmd == "GET_DISK") {
		const int count = discs.size() > 1 ? (int)discs.size() : 0;
		reply("GET_DISK " + std::to_string(disc) + " " + std::to_string(count) + (trayOpen ? " 1" : " 0"));
	} else if (cmd == "SET_DISK_EJECTED") {
		bool ok = inGame() && discs.size() > 1;
		if (ok && n != 0 && !trayOpen) {
			standing([]() { emu.openGdrom(); return true; });
			trayOpen = true;
		} else if (ok && n == 0 && trayOpen) {
			ok = standing([]() { return insertDisc(disc); });
		}
		if (!ok)
			reply(cmd + " FAILED");
	} else if (cmd == "SET_DISK_INDEX") {
		if (trayOpen && n >= 0 && n < (int)discs.size())
			disc = n;
		else
			reply(cmd + " FAILED");
	} else if (cmd == "MENU_TOGGLE") {
		wantPause = false;
		if (inGame()) {
			if (paused)
				gui_setState(GuiState::Commands);
			else
				gui_open_settings();
			paused = false;
		}
	} else if (cmd == "CHEATS_LOAD") {
		if (!arg.empty())
			reply("CHEATS_LOAD FAILED");
	} else if (cmd == "NETPLAY_STOP" || cmd == "SET_CORE_OPTION") {
		reply(cmd + " FAILED");
	} else if (cmd == "OSD_TEXT") {
		osdText = arg;
	}
}

bool process() {
	static u64 lastDraw;
	std::deque<std::string> lines;
	{
		std::lock_guard<std::mutex> _(queueLock);
		lines.swap(queue);
	}
	try {
		for (const std::string& line : lines)
			run(line);
		if (wantPause && !paused && gui_state == GuiState::Closed && game_started) {
			emu.stop();
			gui_setState(GuiState::Pause);
			paused = true;
			lastDraw = 0;
		} else if (!wantPause && paused) {
			paused = false;
			if (gui_state == GuiState::Pause) {
				gui_setState(GuiState::Closed);
				emu.start();
			}
		}
	} catch (const FlycastException& e) {
		gui_stop_game(e.what());
	}
	// Standing still the picture stays on the screen by itself; drawn again
	// twice a second for a screen that changed meanwhile (HDMI).
	if (paused) {
		const u64 now = getTimeMs();
		if (now - lastDraw < 500) {
			std::this_thread::sleep_for(std::chrono::milliseconds(16));
			return false;
		}
		lastDraw = now;
	}
	return true;
}

// What the first controller sends the game, in the log of the diagnostic mode
// (QA test EMU-15: every button of the console).
static bool padLog;

static void logPad() {
	// A game that stood still: the console's button of that moment is lost.
	static std::chrono::steady_clock::time_point last;
	const auto now = std::chrono::steady_clock::now();
	const auto gap = std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count();
	if (last.time_since_epoch().count() != 0 && gap >= 100)
		fprintf(stderr, "nuubos: stood still %d ms\n", (int)gap);
	last = now;
	static u32 buttons = ~0u, triggers;
	const u32 trig = (lt[0] >> 8) << 8 | rt[0] >> 8;
	if (kcode[0] == buttons && trig == triggers)
		return;
	buttons = kcode[0];
	triggers = trig;
	fprintf(stderr, "nuubos: pad %04x %04x\n", ~buttons & 0xffff, triggers);
}

static void onVblank(Event, void *) {
	vblanks++;
	if (padLog)
		logPad();
}

static int filterOf(const std::string& name) {
	return name == "sharp" ? 1 : name == "crt" ? 2 : name == "grid" ? 3 : 0;
}

static int pictureFilter;
static std::string pictureAspect, picturePosition;
static bool bezelOn;

void init() {
	stateBase = env("NUUBOS_STATE_BASE");
	if (stateBase.empty())
		return;
	isActive = true;
	screenshots = env("NUUBOS_SCREENSHOTS");
	pictureAspect = env("NUUBOS_PICTURE_ASPECT");
	picturePosition = env("NUUBOS_PICTURE_POSITION");
	pictureFilter = filterOf(env("NUUBOS_PICTURE_FILTER"));
	bezelOn = bezelInit();
	padLog = access("/run/nuubos/diagnostics/active", F_OK) == 0;
	readDiscs();
	EventManager::listen(Event::VBlank, onVblank);
	std::thread(readerThread).detach();
}

// ---- the picture ----

int filter() {
	return pictureFilter;
}

void placePicture(int w, int h, float& aspect) {
	if (!isActive || h == 0)
		return;
	if (pictureAspect == "full")
		aspect = (float)w / h;
	else if (pictureAspect == "4:3")
		aspect = 4.f / 3.f;
	else if (pictureAspect == "16:9")
		aspect = 16.f / 9.f;
}

static int picX, picY, picW, picH;

void pictureOrigin(int w, int h, int dx, int dy, int& x, int& y) {
	x = dx;
	y = !isActive ? dy : picturePosition == "top" ? 0 : picturePosition == "bottom" ? 2 * dy : dy;
	picX = x;
	picY = y;
	picW = w - 2 * dx;
	picH = h - 2 * dy;
}

static void drawBezel(int w, int h) {
	static int key[6];
	static ImTextureID texture;
	if (!bezelOn || picW <= 0 || (picW >= w && picH >= h))
		return;
	const int now[6] = { w, h, picX, picY, picW, picH };
	if (memcmp(key, now, sizeof(key)) || !imguiDriver->getTexture("nuubos-bezel")) {
		std::vector<u8> pixels((size_t)w * h * 4);
		bezelRender(pixels.data(), w, h, picX, picY, picW, picH);
		if (imguiDriver->getTexture("nuubos-bezel"))
			imguiDriver->deleteTexture("nuubos-bezel");
		texture = imguiDriver->updateTexture("nuubos-bezel", pixels.data(), w, h, true);
		if (texture == ImTextureID{})
			return;	// the driver has just started: at the next frame
		memcpy(key, now, sizeof(key));
	}
	const float x1 = picX + picW, y1 = picY + picH;
	const float bands[4][4] = {
		{ 0, 0, (float)w, (float)picY },
		{ 0, y1, (float)w, (float)h },
		{ 0, (float)picY, (float)picX, y1 },
		{ x1, (float)picY, (float)w, y1 },
	};
	ImDrawList *dl = ImGui::GetBackgroundDrawList();
	for (const auto& b : bands)
		if (b[2] > b[0] && b[3] > b[1])
			dl->AddImage(texture, ImVec2(b[0], b[1]), ImVec2(b[2], b[3]),
				ImVec2(b[0] / w, b[1] / h), ImVec2(b[2] / w, b[3] / h));
}

// Bottom left, broken between items (three spaces apart), further lines
// above; white with a dark edge, as RetroArch's (patches 0004 and 0007).
static void drawText(int w, int h) {
	// RetroArch's font for it (the user's language), and its size.
	static ImFont *osdFont;
	static bool tried;
	if (!tried) {
		tried = true;
		const std::string file = env("NUUBOS_OSD_FONT");
		if (!file.empty() && access(file.c_str(), R_OK) == 0)
			osdFont = ImGui::GetIO().Fonts->AddFontFromFileTTF(file.c_str());
	}
	ImFont *font = osdFont ? osdFont : ImGui::GetFont();
	const float px = h / 480.f, size = 18.f * px, left = 0.012f * w;
	std::vector<std::string> lines;
	std::string cur;
	for (size_t at = 0; at < osdText.size(); ) {
		const size_t sep = osdText.find("   ", at);
		const std::string item = osdText.substr(at, sep == std::string::npos ? sep : sep - at);
		at = sep == std::string::npos ? osdText.size() : sep + 3;
		const std::string next = cur.empty() ? item : cur + "   " + item;
		if (!cur.empty() && font->CalcTextSizeA(size, FLT_MAX, 0.f, next.c_str()).x > w - 2 * left) {
			lines.push_back(cur);
			cur = item;
		} else {
			cur = next;
		}
	}
	if (!cur.empty())
		lines.push_back(cur);
	ImDrawList *dl = ImGui::GetForegroundDrawList();
	float y = h - 5.f * px - size * lines.size();
	for (const std::string& line : lines) {
		for (int ey = -1; ey <= 1; ey++)
			for (int ex = -1; ex <= 1; ex++)
				if (ex || ey)
					dl->AddText(font, size, ImVec2(left + ex, y + ey), 0xe0000000, line.c_str());
		dl->AddText(font, size, ImVec2(left, y), 0xffffffff, line.c_str());
		y += size;
	}
}

void drawOverlay() {
	const int w = settings.display.width, h = settings.display.height;
	drawBezel(w, h);
	if (!osdText.empty())
		drawText(w, h);
}

// ---- files ----

// <saves>/<game> without the extension: the libretro core's names.
std::string arcadeSavePath() {
	return env("NUUBOS_SAVES") + "/" + get_file_basename(settings.content.fileName);
}

std::string cachePath(const std::string& file) {
	return env("NUUBOS_CONFIG") + "/" + file;
}

}  // namespace nuubos
