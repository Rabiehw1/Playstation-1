// Scarab's in-game menu. See menu.h.
//
// The five game actions use the same navigation as the other Arcadia emulators.
// The Settings page lists every setting: Scarab's own and all of Beetle PSX's core
// options, on pages named after the core's option categories.
//
// Ported from Reality's menu. Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#endif

#include "menu.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>

#include "imgui.h"
#include "console_menu.h"

namespace scarab
{
namespace
{
namespace fs = std::filesystem;

// Material Symbols code points (the same icons Titan's menu uses).
constexpr ImWchar kIconChevronLeft = 0xe5cb;
constexpr ImWchar kIconChevronRight = 0xe5cc;
constexpr ImWchar kIconLock = 0xe899;
constexpr ImWchar kIconDisc = 0xe019; // album
constexpr ImWchar kIconRanges[] = {kIconDisc, kIconDisc, kIconChevronLeft, kIconChevronRight, kIconLock, kIconLock, 0};

// Font Awesome 6 code points, as Coppermine's menu uses them (IconsFontAwesome6.h).
constexpr ImWchar kFaCirclePlay = 0xf144;
constexpr ImWchar kFaDownload = 0xf019;
constexpr ImWchar kFaClockRotateLeft = 0xf1da;
constexpr ImWchar kFaGamepad = 0xf11b;
constexpr ImWchar kFaGears = 0xf085;
constexpr ImWchar kFaCompactDisc = 0xf51f;
constexpr ImWchar kFaCamera = 0xf030;
constexpr ImWchar kFaArrowsRotate = 0xf021;
constexpr ImWchar kFaFloppyDisk = 0xf0c7;
constexpr ImWchar kFaArrowLeft = 0xf060;
constexpr ImWchar kFaRanges[] = {0xf000, 0xf8ff, 0}; // ICON_MIN_FA .. ICON_MAX_FA

// Main page: tile 0 spans the card, tiles 1-8 are two columns, the footer is below a rule.
constexpr int kLastTile = 8;
constexpr int kFooter = kLastTile + 1;
enum Tile
{
	TileResume, TileSave, TileLoad, TileControllers, TileSettings, TileChangeDisc, TileScreenshot,
	TileRestart, TileManageSaves,
};

constexpr ImU32 kBlue = IM_COL32(83,72,143,255);
constexpr ImU32 kPaper = console_menu::panel;
constexpr ImU32 kInk = IM_COL32_WHITE;
const ImVec4 kGrey(.76f, .78f, .86f, 1.0f);

std::string utf8(ImWchar cp)
{
	char out[4] = {};
	if (cp < 0x80)
		return std::string(1, char(cp));
	if (cp < 0x800)
	{
		out[0] = char(0xc0 | (cp >> 6));
		out[1] = char(0x80 | (cp & 0x3f));
		return std::string(out, 2);
	}
	out[0] = char(0xe0 | (cp >> 12));
	out[1] = char(0x80 | ((cp >> 6) & 0x3f));
	out[2] = char(0x80 | (cp & 0x3f));
	return std::string(out, 3);
}

bool file_exists(const std::string &path)
{
	if (path.empty())
		return false;
	std::ifstream f(fs::u8path(path), std::ios::binary);
	return f.good();
}

const Choices &pad_choices()
{
	static const Choices c = {
		{"none", "Not bound"}, {"a", "A"}, {"b", "B"}, {"x", "X"}, {"y", "Y"},
		{"leftshoulder", "Left bumper"}, {"rightshoulder", "Right bumper"},
		{"lefttrigger", "Left trigger"}, {"righttrigger", "Right trigger"},
		{"back", "Back / View"}, {"start", "Start / Menu"}, {"leftstick", "Left stick press"},
		{"rightstick", "Right stick press"}, {"dpup", "D-pad up"}, {"dpdown", "D-pad down"},
		{"dpleft", "D-pad left"}, {"dpright", "D-pad right"},
	};
	return c;
}

// "WindowWidth" -> "Window width"; core option keys are given labels by the core.
std::string readable(const std::string &key)
{
	std::string out;
	for (size_t i = 0; i < key.size(); i++)
	{
		const char c = key[i];
		const bool upper = c >= 'A' && c <= 'Z';
		const bool prev_lower = i > 0 && key[i - 1] >= 'a' && key[i - 1] <= 'z';
		if (upper && prev_lower)
		{
			out += ' ';
			out += char(c - 'A' + 'a');
		}
		else
			out += c == '_' ? ' ' : c;
	}
	return out;
}

// Pages in this order first; the core's categories follow in the order it lists them.
constexpr const char *kPageOrder[] = {"Display", "Audio", "Controllers", "Port 1 buttons", "Port 2 buttons"};

struct Page
{
	std::string name;
	std::vector<Setting *> entries;
};

enum class Mode
{
	Browse,
	CapturePad,
	EditText,
};
} // namespace

struct GameMenu::Impl
{
	std::function<uintptr_t(const unsigned char *, int, int)> create_texture;
	std::function<void(uintptr_t)> destroy_texture;
	uintptr_t font_texture = 0;
	uintptr_t artwork = 0;

	// Decode the original PNG once, with the game's OpenGL context current.
	// The font atlas may be rebuilt on resize independently of this texture.
	void load_artwork()
	{
#ifdef _WIN32
		if (artwork || !create_texture)
			return;
		HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(101), MAKEINTRESOURCEW(10));
		if (!resource)
			return;
		const DWORD length = SizeofResource(nullptr, resource);
		auto bytes = static_cast<BYTE *>(LockResource(LoadResource(nullptr, resource)));
		if (!bytes || !length)
			return;

		const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		if (FAILED(init) && init != RPC_E_CHANGED_MODE)
			return;
		struct Apartment
		{
			bool owned;
			~Apartment() { if (owned) CoUninitialize(); }
		} apartment{SUCCEEDED(init)};

		using Microsoft::WRL::ComPtr;
		ComPtr<IWICImagingFactory> factory;
		ComPtr<IWICStream> stream;
		ComPtr<IWICBitmapDecoder> decoder;
		ComPtr<IWICBitmapFrameDecode> frame;
		ComPtr<IWICFormatConverter> rgba;
		UINT w = 0, h = 0;
		if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
		                            IID_PPV_ARGS(factory.GetAddressOf()))) ||
		    FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(bytes, length)) ||
		    FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) ||
		    FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) ||
		    w != 1344 || h != 756 || FAILED(factory->CreateFormatConverter(&rgba)) ||
		    FAILED(rgba->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
		                            nullptr, 0.0, WICBitmapPaletteTypeCustom)))
			return;
		std::vector<BYTE> pixels(w * h * 4);
		if (SUCCEEDED(rgba->CopyPixels(nullptr, w * 4, UINT(pixels.size()), pixels.data())))
			artwork = create_texture(pixels.data(), int(w), int(h));
#endif
	}
	std::string text_font, icon_font, menu_fonts;
	ImGuiContext *context = nullptr;
	float font_px = 0.0f;
	float font_scale = 0.0f;
	ImFont *body = nullptr;    // Settings pages: Segoe UI + Material Symbols
	ImFont *caption = nullptr; // Roboto Medium 16
	ImFont *medium = nullptr;  // Roboto Condensed 26
	ImFont *tiles = nullptr;   // Roboto Condensed 34 + Font Awesome 18
	bool has_fa = false;
	bool has_icons = false;
	bool open = false;
	int item = 0;
	bool mouse_was_down = false;
	bool disc_enabled = false;

	enum class PageKind { Main, Settings, States, Saves, Discs } page_kind = PageKind::Main;
	struct SaveFile
	{
		fs::path path;
		std::string label, detail;
		int slot = -1;
	};
	std::vector<SaveFile> files;
	int file_row = 0, previous_file_row = -1;
	bool confirm_delete = false;
	int slot_chosen = 0, disc_chosen = 0;
	SaveLocation saves;
	std::vector<std::string> disc_names;

	// Settings page
	Settings *settings = nullptr;
	std::function<void(const Setting &)> changed;
	std::vector<Page> pages;
	int page = 0, row = 0, previous_row = -1;
	Mode mode = Mode::Browse;
	std::string edit_text;
	std::string message;
	int pending_click = 0;
	std::string toast;
	float toast_left = 0.0f;

	~Impl()
	{
		if (context)
		{
			ImGuiContext *previous = ImGui::GetCurrentContext();
			ImGui::SetCurrentContext(context);
			if (font_texture && destroy_texture)
				destroy_texture(font_texture);
			if (artwork && destroy_texture)
				destroy_texture(artwork);
			ImGui::SetCurrentContext(previous == context ? nullptr : previous);
			ImGui::DestroyContext(context);
		}
	}

	void build_fonts(float px, float scale)
	{
		ImGuiIO &io = ImGui::GetIO();
		io.Fonts->Clear();
		auto font_file = [&](const char *name) { return menu_fonts + name; };

		ImFontConfig text;
		text.OversampleH = 2;
		text.OversampleV = 2;
		body = nullptr;
		if (file_exists(text_font))
			body = io.Fonts->AddFontFromFileTTF(text_font.c_str(), px, &text);
		if (!body)
		{
			ImFontConfig fallback;
			fallback.SizePixels = px;
			body = io.Fonts->AddFontDefault(&fallback);
		}
		has_icons = false;
		if (file_exists(icon_font))
		{
			ImFontConfig icons;
			icons.MergeMode = true;
			icons.PixelSnapH = true;
			icons.GlyphOffset = ImVec2(0.0f, px * 0.2f);
			icons.GlyphMinAdvanceX = px * 1.2f;
			has_icons = io.Fonts->AddFontFromFileTTF(icon_font.c_str(), px * 1.15f, &icons, kIconRanges) != nullptr;
		}

		// The Arcadia game menu, at Coppermine's sizes (FontManager::Rebuild).
		auto menu_font = [&](const char *file, float size) -> ImFont * {
			const std::string path = font_file(file);
			if (file_exists(path))
				if (ImFont *f = io.Fonts->AddFontFromFileTTF(path.c_str(), size * scale))
					return f;
			return body;
		};
		caption = menu_font("Roboto-Medium.ttf", 16.0f);
		medium = menu_font("RobotoCondensed-Regular.ttf", 26.0f);
		tiles = menu_font("RobotoCondensed-Regular.ttf", px / scale);
		has_fa = false;
		const std::string fa = font_file("font_awesome_6_1_1_solid.min.otf");
		if (tiles != body && file_exists(fa))
		{
			ImFontConfig icons;
			icons.MergeMode = true;
			icons.GlyphOffset = ImVec2(0, 0);
			icons.GlyphMinAdvanceX = px * 1.1f;
			has_fa = io.Fonts->AddFontFromFileTTF(fa.c_str(), px * .85f, &icons, kFaRanges) != nullptr;
		}
		io.FontDefault = body;

		unsigned char *pixels = nullptr;
		int w = 0, h = 0;
		io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
		if (font_texture && destroy_texture)
			destroy_texture(font_texture);
		font_texture = create_texture ? create_texture(pixels, w, h) : 0;
		io.Fonts->SetTexID(ImTextureID(font_texture));
		io.Fonts->ClearTexData();
		font_px = px;
		font_scale = scale;

		ImGuiStyle &style = ImGui::GetStyle();
		style = ImGuiStyle();
		ImGui::StyleColorsLight(&style);
	}

	std::string fa_label(ImWchar icon, const char *text) const
	{
		return has_fa ? utf8(icon) + "  " + text : std::string(text);
	}

	bool restart = false, destructive = false;
	int command = -1, sessionRow = 0;
	int memory[5]{}, rows[5]{};
	bool firstVisit=true;
	static int group(std::string name)
	{
		for(auto& c:name) if(c>='A' && c<='Z') c+=32;
		auto has=[&](const char* part){return name.find(part)!=std::string::npos;};
		if(has("display")||has("video")||has("render")||has("pgxp")||has("graphic")||has("texture")) return 1;
		if(has("audio")||has("sound")) return 2;
		if(has("port ")||has("controller")||has("input")||has("pad")) return 3;
		if(has("general")||has("emulation")||has("save")||has("hotkey")) return 0;
		return 4;
	}
	int tab=0;
	bool session=true;
	void move(int, int dy)
	{
		const int order[]={TileResume,TileSave,TileLoad,TileSettings,kFooter};
		for(int i=0;i<5;++i) if(item==order[i]) {item=order[std::clamp(i+dy,0,4)];return;}
	}
	void selectTab(int t)
	{
		if(mode!=Mode::Browse) return;
		memory[tab]=session?-1:page;
		rows[tab]=row;
		tab=t;
		session=t==0;
		int target=-1;
		for(int i=0;i<int(pages.size());++i) if(group(pages[i].name)==t){
			if(target<0 || memory[t]==i) target=i;
		}
		if(target>=0) page=target;
		if(!session && target<0) page=-1;
		row=page>=0 && page<int(pages.size()) ? std::clamp(rows[tab],0,int(pages[page].entries.size())-1):0;
		previous_row=-1;message.clear();
	}

	// ----- settings model -----

	void load_pages()
	{
		pages.clear();
		if (!settings)
			return;
		auto page_for = [&](const std::string &name) -> Page & {
			for (auto &p : pages)
				if (p.name == name)
					return p;
			pages.push_back({name, {}});
			return pages.back();
		};
		for (const char *name : kPageOrder)
			page_for(name);
		for (auto &s : settings->all())
			if (s.visible)
				page_for(s.page.empty() ? "Other" : s.page).entries.push_back(&s);
		pages.erase(std::remove_if(pages.begin(), pages.end(), [](const Page &p) { return p.entries.empty(); }),
		            pages.end());
	}

	static bool read_only(const Setting &s)
	{
		return s.control == Control::ReadOnly;
	}

	static std::string entry_label(const Setting &s)
	{
		return s.label.empty() ? readable(s.key) : s.label;
	}

	static std::string value_text(const Setting &s)
	{
		if (s.control == Control::PadButton)
		{
			for (const auto &c : pad_choices())
				if (c.first == s.value)
					return c.second;
			return s.value.empty() ? "Not bound" : s.value;
		}
		for (const auto &c : s.choices)
			if (c.first == s.value)
				return c.second;
		if (s.kind == Kind::Bool)
			return Settings::parse_bool(s.value) ? "On" : "Off";
		if (s.kind == Kind::String && s.value.empty())
			return "(empty)";
		return s.value;
	}

	void set(Setting &s, const std::string &v)
	{
		if (!settings)
			return;
		if (!settings->set(s.section, s.key, v))
		{
			message = "That isn't a valid value for this setting.";
			return;
		}
		if (changed)
			changed(s);
	}

	// Left / right: step the value.
	void adjust(Setting &s, int dir)
	{
		if (read_only(s))
			return;
		const Choices &choices = s.control == Control::PadButton ? pad_choices() : s.choices;
		if (!choices.empty())
		{
			int at = -1;
			for (size_t i = 0; i < choices.size(); i++)
				if (choices[i].first == s.value)
					at = int(i);
			const int n = int(choices.size());
			at = at < 0 ? (dir > 0 ? 0 : n - 1) : (at + dir + n) % n;
			set(s, choices[size_t(at)].first);
			return;
		}
		if (s.kind == Kind::Bool)
		{
			set(s, Settings::parse_bool(s.value) ? "false" : "true");
			return;
		}
		if (s.kind == Kind::String)
			return;
		const double step = s.control == Control::Range ? s.step : (s.kind == Kind::Float ? 0.05 : 1.0);
		double v = std::atof(s.value.c_str()) + step * dir;
		if (s.control == Control::Range)
			v = std::clamp(v, s.min, s.max);
		char buf[64];
		if (s.kind == Kind::Float)
			std::snprintf(buf, sizeof(buf), "%g", std::round(v * 1000.0) / 1000.0);
		else
			std::snprintf(buf, sizeof(buf), "%ld", std::lround(v));
		set(s, buf);
	}

	// A / Enter: toggle, next choice, or start capturing / typing.
	void activate(Setting &s)
	{
		message.clear();
		if (read_only(s))
		{
			message = s.help.empty() ? "Scarab sets this itself, so it can't be changed here." : s.help;
			return;
		}
		if (s.control == Control::PadButton)
			mode = Mode::CapturePad;
		else if (s.kind == Kind::Bool || s.kind == Kind::Choice)
			adjust(s, 1);
		else
		{
			mode = Mode::EditText;
			edit_text = s.value;
		}
	}

	void open_settings(const char *first_page)
	{
		load_pages();
		page_kind = PageKind::Settings;
		if(firstVisit){selectTab(0);firstVisit=false;}
		if(first_page) selectTab(3);
		if(page>=int(pages.size())) selectTab(0);
		restart=false;
		previous_row = -1;
		mode = Mode::Browse;
		message.clear();
	}

	void close_settings()
	{
		page_kind = PageKind::Main;
		mode = Mode::Browse;
	}

	void cycleGroup(int dir)
	{
		if(mode!=Mode::Browse || pages.empty()) return;
		int n=int(pages.size());
		for(int j=1;j<n;++j){
			int target=(page+j*dir+n)%n;
			if(group(pages[target].name)==tab){
				page=target;row=0;previous_row=-1;message.clear();return;
			}
		}
	}
	void sessionAction(int dir,bool accept)
	{
		if(sessionRow==4 && settings){
			int v=settings->get_int("Scarab","StateSlot");
			settings->set("Scarab","StateSlot",std::to_string(std::clamp(v+dir,0,9)));
		}
		if(!accept) return;
		if(sessionRow==0) command=TileScreenshot;
		if(sessionRow==1 && disc_enabled) command=TileChangeDisc;
		if(sessionRow==2){restart=true;destructive=false;}
		if(sessionRow==3) command=TileManageSaves;
		if(sessionRow==5 && page>=0 && page<int(pages.size()) && group(pages[page].name)==0) session=false;
	}

	// One frame of input on the Settings page; returns true when it should close.
	bool settings_input(const MenuKeys &in)
	{
		if(restart) {
			if(in.left||in.right||in.up||in.down) destructive=!destructive;
			if(in.accept && destructive) command=TileRestart;
			if(in.cancel || in.accept) restart=false;
			return false;
		}
		if(mode==Mode::Browse && (in.page_prev || in.page_next)){
			selectTab((tab+(in.page_next?1:4))%5);
			return false;
		}
		if(session){
			if(in.up) sessionRow=std::max(0,sessionRow-1);
			const bool preferences=page>=0 && page<int(pages.size()) && group(pages[page].name)==0;
			if(in.down) sessionRow=std::min(preferences?5:4,sessionRow+1);
			if(in.left||in.right||in.accept) sessionAction(in.left?-1:1,in.accept);
			return in.cancel;
		}
		if(page<0 || pages.empty()) return in.cancel;
		page = std::clamp(page, 0, int(pages.size()) - 1);
		Page &pg = pages[size_t(page)];
		row = std::clamp(row, 0, int(pg.entries.size()) - 1);
		Setting &s = *pg.entries[size_t(row)];

		switch (mode)
		{
		case Mode::CapturePad:
			// Any button or trigger becomes the binding; Esc cancels. (Guide opens the menu.)
			if (!in.pad_control.empty())
			{
				set(s, in.pad_control);
				mode = Mode::Browse;
			}
			else if (in.key == 27 || in.cancel)
				mode = Mode::Browse;
			return false;
		case Mode::EditText:
			edit_text += in.text;
			if (in.backspace && !edit_text.empty())
			{
				size_t n = edit_text.size() - 1;
				while (n > 0 && (static_cast<unsigned char>(edit_text[n]) & 0xc0) == 0x80)
					n--;
				edit_text.erase(n);
			}
			if (in.accept)
			{
				set(s, edit_text);
				mode = Mode::Browse;
			}
			else if (in.cancel)
				mode = Mode::Browse;
			else if (s.kind != Kind::String && (in.left || in.right))
			{
				mode = Mode::Browse;
				adjust(s, in.left ? -1 : 1);
			}
			return false;
		case Mode::Browse:
			break;
		}

		if(in.cancel && tab==0){session=true;return false;}
		if (in.cancel) return true;
		if (in.up && row==0 && mode==Mode::Browse) {cycleGroup(-1);return false;}
		if (in.down && row+1==int(pg.entries.size())) {cycleGroup(1);return false;}
		if (in.up && row > 0)
			row--;
		if (in.down && row + 1 < int(pg.entries.size()))
			row++;
		if (in.up || in.down)
			message.clear();
		Setting &cur = *pg.entries[size_t(row)];
		if (in.left)
			adjust(cur, -1);
		if (in.right)
			adjust(cur, 1);
		if (in.accept)
			activate(cur);
		return false;
	}

	// ----- Load state, Manage saves, Change disc -----

	static std::string when(const fs::path &p)
	{
		std::error_code ec;
		const auto t = fs::last_write_time(p, ec);
		if (ec)
			return {};
		const auto sys = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
		    t - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
		const std::time_t tt = std::chrono::system_clock::to_time_t(sys);
		std::tm tm{};
#ifdef _WIN32
		localtime_s(&tm, &tt);
#else
		localtime_r(&tt, &tm);
#endif
		char buf[64];
		std::strftime(buf, sizeof(buf), "%d %b %Y  %H:%M", &tm);
		return buf;
	}

	void load_files(bool states_only)
	{
		files.clear();
		std::error_code ec;
		if (!states_only && !saves.name.empty() && fs::is_directory(saves.saves, ec))
		{
			// Memory card 1 is <game>.srm; the core keeps any others as <game>.<n>.mcr.
			std::vector<SaveFile> cards;
			for (const auto &entry : fs::directory_iterator(saves.saves, ec))
			{
				const std::string file = entry.path().filename().u8string();
				if (!entry.is_regular_file(ec) || file.compare(0, saves.name.size() + 1, saves.name + ".") != 0)
					continue;
				const std::string rest = file.substr(saves.name.size() + 1);
				std::string label;
				if (rest == "srm")
					label = "Memory card 1";
				else if (rest.size() > 4 && rest.compare(rest.size() - 4, 4, ".mcr") == 0)
					label = "Memory card " + rest.substr(0, rest.size() - 4);
				else
					continue;
				const auto bytes = fs::file_size(entry.path(), ec);
				cards.push_back({entry.path(), label, when(entry.path()) + "   " + std::to_string(bytes / 1024) + " KB"});
			}
			std::sort(cards.begin(), cards.end(), [](const SaveFile &a, const SaveFile &b) { return a.label < b.label; });
			files.insert(files.end(), cards.begin(), cards.end());
		}
		for (int slot = 0; slot < 10; slot++)
		{
			SaveFile f;
			f.slot = slot;
			f.label = "Save state, slot " + std::to_string(slot);
			const auto path = saves.states / fs::u8path(saves.name + ".state" + std::to_string(slot));
			if (!saves.name.empty() && fs::is_regular_file(path, ec))
			{
				f.path = path;
				f.detail = when(path);
			}
			if (!f.path.empty() || states_only)
			{
				if (f.path.empty())
					f.detail = "Empty";
				files.push_back(std::move(f));
			}
		}
		file_row = std::clamp(file_row, 0, std::max(0, int(files.size()) - 1));
		previous_file_row = -1;
		confirm_delete = false;
	}

	void open_files_page(PageKind kind, int current_slot)
	{
		page_kind = kind;
		message.clear();
		file_row = 0;
		if (kind == PageKind::Discs)
		{
			files.clear();
			for (size_t i = 0; i < disc_names.size(); i++)
				files.push_back({{}, disc_names[i], "", int(i)});
			file_row = std::clamp(current_slot, 0, std::max(0, int(files.size()) - 1));
			return;
		}
		load_files(kind == PageKind::States);
		if (kind == PageKind::States)
			file_row = std::clamp(current_slot, 0, 9);
	}

	// One frame of input on a list page. Returns 1 to close the page, 2 when a state or
	// disc was chosen.
	int files_input(const MenuKeys &in)
	{
		if (confirm_delete)
		{
			if(in.left||in.right||in.up||in.down) destructive=!destructive;
			if (in.accept && destructive && file_row < int(files.size()))
			{
				confirm_delete=false;
				std::error_code ec;
				fs::remove(files[size_t(file_row)].path, ec);
				if (!ec) fs::remove(fs::path(files[size_t(file_row)].path.string() + ".png"), ec);
				message = ec ? "Could not delete it: " + ec.message() : "Deleted " + files[size_t(file_row)].label + ".";
				load_files(false);
			}
			else if (in.cancel || in.accept)
				confirm_delete = false;
			return 0;
		}
		if (in.cancel)
			return 1;
		if (in.up && file_row > 0)
			file_row--;
		if (in.down && file_row + 1 < int(files.size()))
			file_row++;
		if (in.up || in.down)
			message.clear();
		if (in.accept && file_row < int(files.size()))
		{
			const SaveFile &f = files[size_t(file_row)];
			if (page_kind == PageKind::States)
			{
				if (f.path.empty())
					message = "Slot " + std::to_string(f.slot) + " is empty.";
				else
				{
					slot_chosen = f.slot;
					return 2;
				}
			}
			else if (page_kind == PageKind::Discs)
			{
				disc_chosen = f.slot;
				return 2;
			}
			else
				{ destructive=false; confirm_delete=true; }
		}
		return 0;
	}

	void draw_files(const MenuState &state, float line, float full, float card_height)
	{
		ImGuiIO &io = ImGui::GetIO();
		const bool states = page_kind == PageKind::States;
		const bool discs = page_kind == PageKind::Discs;
		if (files.empty())
			ImGui::TextWrapped("%s", "There are no saves for this game yet.");
		else
		{
			const float row_h = line * 1.5f;
			const float wanted = (row_h + ImGui::GetStyle().ItemSpacing.y) * float(files.size());
			const float list_h = std::max(row_h * 3.0f, std::min(wanted, card_height - line * 9.5f));
			ImGui::BeginChild("files", ImVec2(full, list_h));
			const float row_w = ImGui::GetContentRegionAvail().x;
			for (int i = 0; i < int(files.size()); i++)
			{
				const SaveFile &f = files[size_t(i)];
				const bool focused = i == file_row;
				std::string value = f.detail;
				if (discs && f.slot == state.disc)
					value = "In the drive";
				if (focused && confirm_delete)
					value = destructive?"Keep   [Delete]":"[Keep]   Delete";
				if (focused)
				{
					ImGui::PushStyleColor(ImGuiCol_Button, confirm_delete ? IM_COL32(160, 30, 30, 255) : kBlue);
					ImGui::PushStyleColor(ImGuiCol_ButtonHovered, confirm_delete ? IM_COL32(160, 30, 30, 255) : kBlue);
					ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_WHITE);
				}
				ImGui::PushID(i);
				const ImVec2 pos = ImGui::GetCursorScreenPos();
				const std::string label = discs && has_icons ? utf8(kIconDisc) + "  " + f.label : f.label;
				if (ImGui::Button(label.c_str(), ImVec2(row_w, row_h)) && !confirm_delete)
				{
					file_row = i;
					MenuKeys click;
					click.accept = true;
					pending_click = files_input(click);
				}
				if (ImGui::IsItemHovered() && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) && !confirm_delete)
					file_row = i;
				const float vw = ImGui::CalcTextSize(value.c_str()).x;
				ImGui::GetWindowDrawList()->AddText(
				    ImVec2(pos.x + row_w - line * 0.6f - vw, pos.y + (row_h - ImGui::GetTextLineHeight()) * 0.5f),
				    focused ? IM_COL32_WHITE : (f.path.empty() && !discs ? IM_COL32(120, 120, 120, 255) : console_menu::accent),
				    value.c_str());
				ImGui::PopID();
				if (focused)
				{
					ImGui::PopStyleColor(3);
					if (file_row != previous_file_row)
						ImGui::SetScrollHereY();
				}
			}
			previous_file_row = file_row;
			ImGui::EndChild();
		}
		ImGui::PushTextWrapPos(0.0f);
		if (!message.empty())
			ImGui::TextColored(kGrey, "%s", message.c_str());
		else if (states)
			ImGui::TextColored(kGrey, "%s", "Loading a state replaces the game's progress since then.");
		else if (discs)
			ImGui::TextColored(kGrey, "%s", "Swap discs when the game asks for the next one.");
		else
			ImGui::TextColored(kGrey, "%s",
			                   "A deleted memory card stays deleted unless the game saves again before it closes; "
			                   "it is then written back with what the game has loaded.");
		ImGui::PopTextWrapPos();
		ImGui::TextColored(kGrey, "%s", states ? "A load   B back" : discs ? "A insert   B back" : "A delete   B back");
	}

	void draw_settings(float line, float full, float card_height)
	{
		ImGuiIO &io = ImGui::GetIO();
		if(restart){
			ImGui::TextUnformatted("Restart this game?");
			if(console_menu::button("Cancel",!destructive,line*2)) restart=false;
			if(console_menu::button("Restart",destructive,line*2)) {command=TileRestart;restart=false;}
			return;
		}
		int next=console_menu::tabs(tab);
		if(next!=tab) selectTab(next);
		if(session){
			std::string slot="State slot     "+std::to_string(settings?settings->get_int("Scarab","StateSlot"):0);
			const char* labels[]={"Screenshot",disc_enabled?"Change disc":"Change disc   (no other discs)",
				"Restart game","Manage saves",slot.c_str(),"Emulation preferences"};
			ImGui::BeginChild("session",{0,-line*1.7f});
			for(int i=0;i<6;++i){
				if(i==0||i==3) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(console_menu::heading),"%s",i?"SAVES & STORAGE":"GAME SESSION");
				if(i==5 && (page<0 || page>=int(pages.size()) || group(pages[page].name)!=0)) continue;
				if(console_menu::button(labels[i],sessionRow==i,line*1.8f)){sessionRow=i;sessionAction(1,true);}
				if(i==sessionRow && sessionRow!=previous_row) ImGui::SetScrollHereY();
			}
			previous_row=sessionRow;
			ImGui::EndChild();
			ImGui::TextDisabled("LB / RB  Tabs    A  Select    B  Back");
			return;
		}
		if(page<0 || pages.empty()){ImGui::TextWrapped("No options reported by the current core.");return;}
		if(ImGui::SmallButton("<##previous")) cycleGroup(-1);
		ImGui::SameLine();
		if(ImGui::SmallButton(">##next")) cycleGroup(1);
		ImGui::SameLine();
		Page &pg = pages[size_t(page)];
		ImGui::TextUnformatted(pg.name.c_str());
		const float row_h = line * 1.5f;
		const float wanted = (row_h + ImGui::GetStyle().ItemSpacing.y) * float(pg.entries.size());
		const float list_h = std::max(row_h * 3.0f, std::min(wanted, card_height - line * 12.5f));
		ImGui::BeginChild("rows", ImVec2(full, list_h), ImGuiChildFlags_None, ImGuiWindowFlags_None);
		const float row_w = ImGui::GetContentRegionAvail().x;
		for (int i = 0; i < int(pg.entries.size()); i++)
		{
			Setting &s = *pg.entries[size_t(i)];
			const bool focused = i == row;
			const bool locked = read_only(s);
			std::string value = value_text(s);
			if (focused && mode == Mode::CapturePad)
				value = "Press a button...";
			else if (focused && mode == Mode::EditText)
				value = edit_text + "_";
			if (locked && has_icons)
				value = utf8(kIconLock) + " " + value;
			if (focused)
			{
				ImGui::PushStyleColor(ImGuiCol_Button, kBlue);
				ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kBlue);
				ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_WHITE);
			}
			ImGui::PushID(i);
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			if (ImGui::Button(entry_label(s).c_str(), ImVec2(row_w, row_h)) && mode == Mode::Browse)
			{
				row = i;
				activate(s);
			}
			if (ImGui::IsItemHovered() && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) && mode == Mode::Browse)
				row = i;
			const float vw = ImGui::CalcTextSize(value.c_str()).x;
			const float max_vw = row_w * 0.5f;
			auto *dl = ImGui::GetWindowDrawList();
			dl->PushClipRect(ImVec2(pos.x + row_w - max_vw - line * 0.6f, pos.y),
			                 ImVec2(pos.x + row_w - line * 0.4f, pos.y + row_h), true);
			dl->AddText(ImVec2(pos.x + row_w - line * 0.6f - std::min(vw, max_vw),
			                   pos.y + (row_h - ImGui::GetTextLineHeight()) * 0.5f),
			            focused ? IM_COL32_WHITE : (locked ? IM_COL32(120, 120, 120, 255) : console_menu::accent), value.c_str());
			dl->PopClipRect();
			ImGui::PopID();
			if (focused)
			{
				ImGui::PopStyleColor(3);
				if (row != previous_row)
					ImGui::SetScrollHereY();
			}
		}
		previous_row = row;
		ImGui::EndChild();

		// Help for the focused setting, in a fixed-height box so the card doesn't jump.
		const Setting &s = *pg.entries[size_t(std::clamp(row, 0, int(pg.entries.size()) - 1))];
		std::string help = message.empty() ? s.help : message;
		const char *when = read_only(s) ? "Set by Scarab." : s.live ? "Applies now." : "Applies the next time a game starts.";
		ImGui::BeginChild("help", ImVec2(full, line * 3.3f), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
		ImGui::PushTextWrapPos(0.0f);
		ImGui::TextColored(kGrey, "%s %s", when, help.c_str());
		ImGui::PopTextWrapPos();
		ImGui::EndChild();

		const char *hint = "A change   Left / right adjust   LB / RB tabs   B back";
		if (mode == Mode::CapturePad)
			hint = "Press the button or trigger to use   Esc cancels";
		else if (mode == Mode::EditText)
			hint = "Type, then Enter   Esc cancels";
		ImGui::TextColored(kGrey, "%s", hint);


	}
};

GameMenu::GameMenu() : impl(new Impl)
{
}

GameMenu::~GameMenu() = default;

bool GameMenu::init(const std::string &fonts, std::function<uintptr_t(const unsigned char *, int, int)> create_texture,
                    std::function<void(uintptr_t)> destroy_texture)
{
	auto &d = *impl;
	d.create_texture = std::move(create_texture);
	d.destroy_texture = std::move(destroy_texture);
	d.menu_fonts = fonts;
	if (!d.menu_fonts.empty() && d.menu_fonts.back() != '/' && d.menu_fonts.back() != '\\')
		d.menu_fonts += '/';
	d.icon_font = d.menu_fonts + "MaterialSymbolsOutlined_Filled-Regular.ttf";
#ifdef _WIN32
	// The Settings pages use Segoe UI, as Arcadia's other emulators do.
	if (const char *windir = std::getenv("WINDIR"))
		d.text_font = std::string(windir) + "\\Fonts\\segoeui.ttf";
#endif
	if (!file_exists(d.text_font))
		d.text_font = d.menu_fonts + "Roboto-Medium.ttf";

	ImGuiContext *previous = ImGui::GetCurrentContext();
	d.context = ImGui::CreateContext();
	ImGui::SetCurrentContext(d.context);
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.LogFilename = nullptr;
	io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
	ImGui::SetCurrentContext(previous);
	return true;
}

void GameMenu::set_settings(Settings *settings, std::function<void(const Setting &)> changed)
{
	impl->settings = settings;
	impl->changed = std::move(changed);
}

void GameMenu::set_saves(const SaveLocation &where)
{
	impl->saves = where;
}

void GameMenu::open()
{
	impl->load_artwork();
	impl->open = true;
	impl->confirm_delete = false;
	impl->restart = false;
	impl->page_kind = Impl::PageKind::Main;
	impl->item = 0;
}

void GameMenu::close()
{
	if (impl->page_kind == Impl::PageKind::Settings)
		impl->close_settings();
	impl->page_kind = Impl::PageKind::Main;
	impl->open = false;
}

bool GameMenu::is_open() const
{
	return impl->open;
}

bool GameMenu::wants_text() const
{
	return impl->open && impl->page_kind == Impl::PageKind::Settings && impl->mode == Mode::EditText;
}

bool GameMenu::capturing() const
{
	return impl->open && impl->page_kind == Impl::PageKind::Settings && impl->mode != Mode::Browse;
}

float GameMenu::veil() const
{
	// Coppermine leaves the game picture as it is behind the game menu; the busier pages
	// get a light veil so their text stays easy to read.
	return impl->open && impl->page_kind != Impl::PageKind::Main ? 90.0f / 255.0f : 0.0f;
}

void GameMenu::notify(const std::string &text, float seconds)
{
	impl->toast = text;
	impl->toast_left = seconds;
}

bool GameMenu::showing_toast() const
{
	return !impl->open && impl->toast_left > 0.0f;
}

ImDrawData *GameMenu::draw_data() const
{
	if (!impl->context || (!impl->open && impl->toast_left <= 0.0f))
		return nullptr;
	ImGuiContext *previous = ImGui::GetCurrentContext();
	ImGui::SetCurrentContext(impl->context);
	ImDrawData *data = ImGui::GetDrawData();
	ImGui::SetCurrentContext(previous);
	return data;
}

int GameMenu::chosen_slot() const
{
	return impl->slot_chosen;
}

int GameMenu::chosen_disc() const
{
	return impl->disc_chosen;
}

MenuAction GameMenu::update(const MenuKeys &input, const MenuState &state, unsigned width, unsigned height,
                            float seconds)
{
	auto &d = *impl;
	if (!d.context || width == 0 || height == 0)
		return MenuAction::None;
	ImGuiContext *previous = ImGui::GetCurrentContext();
	ImGui::SetCurrentContext(d.context);
	d.disc_enabled = state.discs.size() > 1;
	d.disc_names = state.discs;

	const float px = std::round(std::clamp(float(height) / 36.0f, 15.0f, 60.0f));
	const float scale = std::max(1.0f, state.ui_scale);
	if (std::fabs(px - d.font_px) > 0.5f || std::fabs(scale - d.font_scale) > 0.01f)
		d.build_fonts(px, scale);

	ImGuiIO &io = ImGui::GetIO();
	io.DisplaySize = ImVec2(float(width), float(height));
	io.DeltaTime = std::max(seconds, 1.0f / 1000.0f);
	if (input.mouse_valid)
		io.AddMousePosEvent(input.mouse_x, input.mouse_y);
	if (input.mouse_down != d.mouse_was_down)
	{
		io.AddMouseButtonEvent(0, input.mouse_down);
		d.mouse_was_down = input.mouse_down;
	}
	if (input.wheel != 0.0f)
		io.AddMouseWheelEvent(0.0f, input.wheel);

	using PageKind = Impl::PageKind;
	int chosen = -1;
	bool close_requested = false;
	MenuAction result = MenuAction::None;
	if (d.open && d.page_kind == PageKind::Settings)
	{
		if (d.settings_input(input))
			d.close_settings();
	}
	else if (d.open && d.page_kind != PageKind::Main)
	{
		const int r = d.files_input(input);
		if (r == 2)
			result = d.page_kind == PageKind::Discs ? MenuAction::ChangeDisc : MenuAction::LoadState;
		else if (r == 1)
			d.page_kind = d.item==TileSettings?PageKind::Settings:PageKind::Main;
	}
	else if (d.open)
	{
		if (input.up) d.move(0, -1);
		if (input.down) d.move(0, 1);
		if (input.left) d.move(-1, 0);
		if (input.right) d.move(1, 0);
		if (input.accept) chosen = d.item;
		close_requested = input.cancel;
	}

	ImGui::NewFrame();
	if (d.toast_left > 0.0f)
	{
		// The toast: bottom left, in the menu's caption font.
		d.toast_left -= std::max(seconds, 0.0f);
		const float alpha = std::clamp(d.toast_left / 0.4f, 0.0f, 1.0f);
		ImGui::PushFont(d.medium);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f * scale);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * scale, 8 * scale));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
		ImGui::PushStyleColor(ImGuiCol_WindowBg, kPaper);
		ImGui::PushStyleColor(ImGuiCol_Text, kInk);
		ImGui::SetNextWindowPos(ImVec2(16 * scale, io.DisplaySize.y - 16 * scale), ImGuiCond_Always, ImVec2(0, 1));
		ImGui::SetNextWindowBgAlpha(0.95f);
		if (ImGui::Begin("###ScarabToast", nullptr,
		                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
		                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing))
			ImGui::TextUnformatted(d.toast.c_str());
		ImGui::End();
		ImGui::PopStyleColor(2);
		ImGui::PopStyleVar(4);
		ImGui::PopFont();
	}
	if(d.open) console_menu::shade();
	if (d.open && d.page_kind == PageKind::Main)
	{
		ImGui::PushFont(d.tiles);
		console_menu::Skin skin;
		console_menu::Layout l;
		l.position(false);
		if(ImGui::Begin("###PopupMenu", nullptr,console_menu::flags|ImGuiWindowFlags_NoNav)){
			float h=std::max(ImGui::GetFrameHeight(),l.h*.088f);
			console_menu::art(ImTextureID(d.artwork), std::max(1.f,ImGui::GetContentRegionAvail().y-5*h-7*ImGui::GetStyle().ItemSpacing.y-2));
			auto tile=[&](int i,ImWchar icon,const char* name){
				if(console_menu::button(d.fa_label(icon,name).c_str(),d.item==i,h)) {d.item=i;chosen=i;}
			};
			tile(TileResume,kFaCirclePlay,"Resume game");
			tile(TileSave,kFaDownload,"Save state");
			tile(TileLoad,kFaClockRotateLeft,"Load state");
			tile(TileSettings,kFaGears,"Settings");
			ImGui::Separator();
			tile(kFooter,kFaArrowLeft,state.launched_by_arcadia?"Return to library":"Quit Scarab");
		}
		ImGui::End();
		ImGui::PopFont();
	}
	else if (d.open)
	{
		ImGui::PushFont(d.body);
		console_menu::Skin skin;
		console_menu::Layout l;
		const float card_height=l.h;
		const float line=ImGui::GetTextLineHeightWithSpacing();
		console_menu::parentCard(ImTextureID(d.artwork), state.launched_by_arcadia?"Return to library":"Quit Scarab");
		l.position(true);
		if(ImGui::Begin("###ScarabPage",nullptr,console_menu::flags|ImGuiWindowFlags_NoNav))
		{
			const char *title = d.page_kind == PageKind::Settings ? "Settings"
			                    : d.page_kind == PageKind::States ? "Load state"
			                    : d.page_kind == PageKind::Discs  ? "Change disc"
			                                                      : "Manage saves";
			ImGui::TextUnformatted(title);
			ImGui::SameLine();
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - line));
			if (ImGui::SmallButton("x##ClosePage"))
			{
				close_requested=true;
			}
			ImGui::TextColored(kGrey, "%s", state.launched_by_arcadia ? "ARCADIA / SCARAB" : "SCARAB");
			const float full = ImGui::GetContentRegionAvail().x;
			if (d.page_kind == PageKind::Settings)
				d.draw_settings(line, full, card_height);
			else
				d.draw_files(state, line, full, card_height);
		}
		ImGui::End();
		if(d.command>=0){chosen=d.command;d.command=-1;}
		ImGui::PopFont();
		if (d.pending_click == 2)
			result = d.page_kind == PageKind::Discs ? MenuAction::ChangeDisc : MenuAction::LoadState;
		else if (d.pending_click == 1)
			d.page_kind = PageKind::Main;
		d.pending_click = 0;
	}
	ImGui::Render();
	ImGui::SetCurrentContext(previous);

	if (result != MenuAction::None)
	{
		d.page_kind = PageKind::Main;
		return result;
	}
	if (close_requested && chosen < 0)
	{
		d.open = false;
		return MenuAction::Resume;
	}
	switch (chosen)
	{
	case TileResume: return MenuAction::Resume;
	case TileSave: return MenuAction::SaveState;
	case TileLoad: d.open_files_page(PageKind::States, state.slot); return MenuAction::None;
	case TileControllers: d.open_settings("Controllers"); return MenuAction::None;
	case TileSettings: d.open_settings(nullptr); return MenuAction::None;
	case TileChangeDisc: d.open_files_page(PageKind::Discs, state.disc); return MenuAction::None;
	case TileScreenshot: return MenuAction::Screenshot;
	case TileRestart: return MenuAction::Restart;
	case TileManageSaves: d.open_files_page(PageKind::Saves, state.slot); return MenuAction::None;
	case kFooter: return MenuAction::Quit;
	default: return MenuAction::None;
	}
}
} // namespace scarab
