// Scarab's in-game menu: the Arcadia game menu that Coppermine, Titan and Reality show
// (same tiles, order, fonts, sizes and colours as Coppermine's), drawn with Dear ImGui.
// Its Settings, Load state, Manage saves and Change disc pages are Scarab's own.
//
// The menu knows nothing about windows or controllers: the front end feeds it
// navigation input and the emulator's state, and carries out the action it returns.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "input.h"
#include "settings.h"

struct ImDrawData;

namespace scarab
{
enum class MenuAction
{
	None,
	Resume,
	SaveState,
	LoadState,
	ChangeDisc,
	Screenshot,
	Restart,
	Quit,
};

// What the tiles show; read from the emulator each frame.
struct MenuState
{
	int slot = 0;
	bool launched_by_arcadia = false;
	float ui_scale = 1.0f; // the display's DPI over 96, at least 1 (as Coppermine works it out)
	std::vector<std::string> discs; // more than one: Change disc is available
	int disc = 0;
};

// Where this game's saves are, for Load state and Manage saves.
struct SaveLocation
{
	std::filesystem::path saves, states;
	std::string name; // the game's file name without its extension
};

class GameMenu
{
public:
	GameMenu();
	~GameMenu();
	GameMenu(const GameMenu &) = delete;
	GameMenu &operator=(const GameMenu &) = delete;

	// fonts: the folder with the menu's fonts. create_texture makes the font atlas.
	bool init(const std::string &fonts, std::function<uintptr_t(const unsigned char *, int, int)> create_texture,
	          std::function<void(uintptr_t)> destroy_texture);
	void set_settings(Settings *settings, std::function<void(const Setting &)> changed);
	void set_saves(const SaveLocation &where);

	void open();
	void close();
	bool is_open() const;
	bool wants_text() const;
	bool capturing() const;
	// The page wants the game dimmed behind it (0 = not at all).
	float veil() const;

	// Lays out one frame for an output of width x height pixels and returns the tile
	// that was chosen this frame, if any.
	MenuAction update(const MenuKeys &input, const MenuState &state, unsigned width, unsigned height, float seconds);
	ImDrawData *draw_data() const;

	// A short message in the corner while the menu is closed ("State saved to slot 3").
	void notify(const std::string &text, float seconds = 2.5f);
	bool showing_toast() const;

	int chosen_slot() const; // for LoadState
	int chosen_disc() const; // for ChangeDisc

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};
} // namespace scarab
