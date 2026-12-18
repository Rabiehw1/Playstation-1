// Scarab's in-game menu. See menu.h.
//
// The main page is the Arcadia game menu, built as Coppermine builds it
// (ui/xui/popup-menu.cc, RootPopupMenu): a 720-pixel cream card; "Game menu" in
// Roboto Condensed 26 with a close button; the "ARCADIA / ..." caption; tiles in
// Roboto Condensed 34 with Font Awesome icons, 1.85 lines tall: Resume game; Save
// state, Load state; Controllers, Settings; Change disc, Screenshot; Restart game,
// Manage saves; and, below a rule, a borderless blue "Return to library". Change disc
// is greyed out for single-disc games.
//
// The Settings page lists every setting: Scarab's own and all of Beetle PSX's core
// options, on pages named after the core's option categories.
//
// Ported from Reality's menu. Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.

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

constexpr ImU32 kBlue = IM_COL32(15, 35, 173, 255);
constexpr ImU32 kPaper = IM_COL32(249, 246, 241, 255);
constexpr ImU32 kInk = IM_COL32(24, 24, 25, 255);
const ImVec4 kGrey(0.4f, 0.4f, 0.4f, 1.0f);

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
		tiles = menu_font("RobotoCondensed-Regular.ttf", 34.0f);
		has_fa = false;
		const std::string fa = font_file("font_awesome_6_1_1_solid.min.otf");
		if (tiles != body && file_exists(fa))
		{
			ImFontConfig icons;
			icons.MergeMode = true;
			icons.GlyphOffset = ImVec2(0, -3 * scale);
			icons.GlyphMinAdvanceX = 32.0f * scale;
			has_fa = io.Fonts->AddFontFromFileTTF(fa.c_str(), 18.0f * scale, &icons, kFaRanges) != nullptr;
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

	void move(int dx, int dy)
	{
		const int i = item;
		if (dy < 0 && i > 0)
			item = i == kFooter ? kLastTile - 1 : std::max(0, i - 2);
		else if (dy > 0 && i < kFooter)
			item = i == 0 ? 1 : std::min(kFooter, i + 2);
		else if (dx < 0 && i > 0 && i <= kLastTile && i % 2 == 0)
			--item;
		else if (dx > 0 && i > 0 && i < kLastTile && i % 2 == 1)
			++item;
		// Change disc is greyed out for single-disc games: step past it, or stay put.
		if (item == TileChangeDisc && !disc_enabled)
		{
			if (dy > 0)
				item = TileRestart;
			else if (dy < 0)
				item = TileControllers;
			else
				item = i;
		}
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
		page = 0;
		for (size_t i = 0; i < pages.size(); i++)
			if (first_page && pages[i].name == first_page)
				page = int(i);
		row = 0;
		previous_row = -1;
		mode = Mode::Browse;
		message.clear();
	}

	void close_settings()
	{
		page_kind = PageKind::Main;
		mode = Mode::Browse;
	}

	void change_page(int dir)
	{
		const int n = int(pages.size());
		if (n == 0)
			return;
		page = (page + dir + n) % n;
		row = 0;
		previous_row = -1;
		message.clear();
	}

	// One frame of input on the Settings page; returns true when it should close.
	bool settings_input(const MenuKeys &in)
	{
		if (pages.empty())
			return in.cancel;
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
			else if (in.key == 27)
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

		if (in.cancel)
			return true;
		if (in.page_prev || in.page_next)
		{
			change_page(in.page_next ? 1 : -1);
			return false;
		}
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
			if (in.accept && file_row < int(files.size()))
			{
				std::error_code ec;
				fs::remove(files[size_t(file_row)].path, ec);
				fs::remove(fs::path(files[size_t(file_row)].path.string() + ".png"), ec);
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
				confirm_delete = true;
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
					value = "A delete   B keep";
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
				    focused ? IM_COL32_WHITE : (f.path.empty() && !discs ? IM_COL32(120, 120, 120, 255) : kBlue),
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
		if (pages.empty())
		{
			ImGui::TextWrapped("%s", "The emulator's settings could not be read.");
			ImGui::TextColored(kGrey, "%s", "B back");
			return;
		}
		Page &pg = pages[size_t(page)];

		// Page switcher: < LB   Video (1 of 12)   RB >
		const std::string left = has_icons ? utf8(kIconChevronLeft) + " LB" : "< LB";
		const std::string right = has_icons ? "RB " + utf8(kIconChevronRight) : "RB >";
		char title[160];
		std::snprintf(title, sizeof(title), "%s   (%d of %d)", pg.name.c_str(), page + 1, int(pages.size()));
		const float arrow_w = line * 3.2f;
		const float spacing = ImGui::GetStyle().ItemSpacing.x;
		int turn = 0;
		if (ImGui::Button(left.c_str(), ImVec2(arrow_w, line * 1.6f)))
			turn = -1;
		ImGui::SameLine();
		ImGui::PushStyleColor(ImGuiCol_Button, kBlue);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kBlue);
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, kBlue);
		ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_WHITE);
		ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, 0.5f));
		ImGui::Button(title, ImVec2(std::max(1.0f, full - 2.0f * (arrow_w + spacing)), line * 1.6f));
		ImGui::PopStyleVar();
		ImGui::PopStyleColor(4);
		ImGui::SameLine();
		if (ImGui::Button(right.c_str(), ImVec2(arrow_w, line * 1.6f)))
			turn = 1;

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
			            focused ? IM_COL32_WHITE : (locked ? IM_COL32(120, 120, 120, 255) : kBlue), value.c_str());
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

		const char *hint = "A change   Left / right adjust   LB / RB page   B back";
		if (mode == Mode::CapturePad)
			hint = "Press the button or trigger to use   Esc cancels";
		else if (mode == Mode::EditText)
			hint = "Type, then Enter   Esc cancels";
		ImGui::TextColored(kGrey, "%s", hint);

		if (turn != 0 && mode == Mode::Browse)
			change_page(turn);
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
	impl->open = true;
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
			d.page_kind = PageKind::Main;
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
	if (!d.open && d.toast_left > 0.0f)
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
	if (d.open && d.page_kind == PageKind::Main)
	{
		// The Arcadia game menu, as Coppermine draws it (PopupMenu::Draw, RootPopupMenu).
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * scale, 12 * scale));
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10 * scale, 5 * scale));
		ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6 * scale);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8 * scale, 8 * scale));
		ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.0f, 0.5f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
		ImGui::PushStyleColor(ImGuiCol_WindowBg, kPaper);
		ImGui::PushStyleColor(ImGuiCol_Text, kInk);
		ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(238, 233, 226, 255));
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(210, 217, 250, 255));
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(181, 193, 249, 255));
		ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
		                        ImVec2(0.5f, 0.5f));
		ImGui::SetNextWindowSize(ImVec2(std::max(1.0f, std::min(720.0f * scale, io.DisplaySize.x - 16.0f)), 0),
		                         ImGuiCond_Always);
		ImGui::SetNextWindowBgAlpha(0.98f);
		ImGui::PushFont(d.caption);
		if (ImGui::Begin("###PopupMenu", nullptr,
		                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
		                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav))
		{
			const float panel_width = ImGui::GetContentRegionAvail().x;
			const float gap = ImGui::GetStyle().ItemSpacing.x;
			const float tile_width = (panel_width - gap) / 2.0f;

			ImGui::PushFont(d.medium);
			ImGui::TextUnformatted("Game menu");
			ImGui::PopFont();
			ImGui::SameLine();
			const float close_width = ImGui::CalcTextSize("x").x + 2.0f * ImGui::GetStyle().FramePadding.x;
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - close_width));
			if (ImGui::Button("x##CloseGameMenu"))
				close_requested = true;
			ImGui::TextColored(kGrey, "%s", state.launched_by_arcadia ? "ARCADIA / SCARAB" : "SCARAB");
			ImGui::PushFont(d.tiles);
			const float tile_height = ImGui::GetTextLineHeightWithSpacing() * 1.85f;
			ImGui::PopFont();

			auto tile = [&](int index, const std::string &label, float width, bool footer = false,
			                bool disabled = false) {
				ImGui::PushFont(d.tiles);
				ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, footer ? 0.0f : 1.0f);
				ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(179, 174, 165, 255));
				const bool focused = d.item == index;
				ImGui::PushStyleColor(ImGuiCol_Button, focused ? kBlue : kPaper);
				ImGui::PushStyleColor(ImGuiCol_ButtonHovered, focused ? kBlue : IM_COL32(226, 231, 252, 255));
				ImGui::PushStyleColor(ImGuiCol_ButtonActive, kBlue);
				ImGui::PushStyleColor(ImGuiCol_Text, focused ? IM_COL32_WHITE
				                                     : footer ? kBlue
				                                     : disabled ? IM_COL32(160, 156, 150, 255)
				                                                : kInk);
				if (disabled)
				{
					ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kPaper);
					ImGui::PushStyleColor(ImGuiCol_ButtonActive, kPaper);
				}
				ImGui::PushID(index);
				const bool pressed = ImGui::Button(label.c_str(), ImVec2(width, tile_height)) && !disabled;
				if (!disabled && ImGui::IsItemHovered() && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f))
					d.item = index;
				ImGui::PopID();
				ImGui::PopStyleColor(disabled ? 7 : 5);
				ImGui::PopStyleVar();
				ImGui::PopFont();
				if (pressed)
					chosen = index;
			};

			tile(TileResume, d.fa_label(kFaCirclePlay, "Resume game"), panel_width);
			tile(TileSave, d.fa_label(kFaDownload, "Save state"), tile_width);
			ImGui::SameLine();
			tile(TileLoad, d.fa_label(kFaClockRotateLeft, "Load state"), tile_width);
			tile(TileControllers, d.fa_label(kFaGamepad, "Controllers"), tile_width);
			ImGui::SameLine();
			tile(TileSettings, d.fa_label(kFaGears, "Settings"), tile_width);
			tile(TileChangeDisc, d.fa_label(kFaCompactDisc, "Change disc"), tile_width, false, !d.disc_enabled);
			ImGui::SameLine();
			tile(TileScreenshot, d.fa_label(kFaCamera, "Screenshot"), tile_width);
			tile(TileRestart, d.fa_label(kFaArrowsRotate, "Restart game"), tile_width);
			ImGui::SameLine();
			tile(TileManageSaves, d.fa_label(kFaFloppyDisk, "Manage saves"), tile_width);
			ImGui::Spacing();
			ImGui::Separator();
			tile(kFooter, d.fa_label(kFaArrowLeft, state.launched_by_arcadia ? "Return to library" : "Quit Scarab"),
			     panel_width, true);
		}
		ImGui::End();
		ImGui::PopFont();
		ImGui::PopStyleColor(5);
		ImGui::PopStyleVar(7);
	}
	else if (d.open)
	{
		// Scarab's own pages: Settings, Load state, Manage saves, Change disc.
		ImGui::PushFont(d.body);
		const float line = ImGui::GetTextLineHeightWithSpacing();
		const float card_width = std::max(1.0f, std::min(line * 39.0f, io.DisplaySize.x - line));
		const float card_height = std::max(1.0f, io.DisplaySize.y - line);
		ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
		                        ImVec2(0.5f, 0.5f));
		ImGui::SetNextWindowSizeConstraints(ImVec2(card_width, 0), ImVec2(card_width, card_height));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, line * 0.55f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(line * 0.65f, line * 0.65f));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(line * 0.45f, line * 0.4f));
		ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, line * 0.3f);
		ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.0f, 0.5f));
		ImGui::PushStyleColor(ImGuiCol_WindowBg, kPaper);
		ImGui::PushStyleColor(ImGuiCol_ChildBg, kPaper);
		ImGui::PushStyleColor(ImGuiCol_Text, kInk);
		ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(179, 174, 165, 255));
		ImGui::PushStyleColor(ImGuiCol_Button, kPaper);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(226, 231, 252, 255));
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(210, 218, 252, 255));
		if (ImGui::Begin("Scarab page###ScarabPage", nullptr,
		                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
		                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
		                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
		                     ImGuiWindowFlags_NoScrollbar))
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
				if (d.page_kind == PageKind::Settings)
					d.close_settings();
				else
					d.page_kind = PageKind::Main;
			}
			ImGui::TextColored(kGrey, "%s", state.launched_by_arcadia ? "ARCADIA / SCARAB" : "SCARAB");
			const float full = ImGui::GetContentRegionAvail().x;
			if (d.page_kind == PageKind::Settings)
			{
				const float top = ImGui::GetCursorPosY();
				ImGui::PushTextWrapPos(0.0f);
				ImGui::TextColored(kGrey, "%s", "PS1 core: Beetle PSX HW (Mednafen, GPL-2.0)\nBIOS based on OpenBIOS (PCSX-Redux, MIT)");
				ImGui::PopTextWrapPos();
				d.draw_settings(line, full, card_height - (ImGui::GetCursorPosY() - top));
			}
			else
				d.draw_files(state, line, full, card_height);
		}
		ImGui::End();
		ImGui::PopStyleColor(7);
		ImGui::PopStyleVar(6);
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
