// Scarab's settings: one registry for its own settings and Beetle PSX's core options,
// kept in <config>/scarab.cfg.
//
// The file uses Mupen64Plus's INI conventions, which Arcadia already edits for
// Reality: "[Section]" headings, "Key = value" lines, "#" comments, True / False,
// quoted strings and bare numbers. Sections and keys ignore case and the first
// assignment of a key wins. Entries Scarab doesn't know are kept as they are.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace scarab
{
enum class Kind
{
	Bool,
	Int,
	Float,
	String,
	Choice, // one of `choices`
};

using Choices = std::vector<std::pair<std::string, std::string>>; // value, label

enum class Control
{
	Automatic, // by kind
	Range,     // a number between min and max, stepped by step
	PadButton, // an SDL controller button or trigger name
	Key,       // an SDL key name
	ReadOnly,  // shown, not editable
};

struct Setting
{
	std::string section, key;
	std::string label, help;
	std::string page; // settings page this belongs on ("Video", "Emulation"...)
	Kind kind = Kind::String;
	Control control = Control::Automatic;
	Choices choices;
	std::string fallback; // default value
	double min = 0, max = 0, step = 1;
	bool live = true;     // applies straight away (otherwise from the next game)
	bool visible = true;  // the core can hide options that don't apply
	bool core = false;    // a Beetle PSX core option
	std::string value;    // current value, as text ("true"/"false" for Bool)
};

class Settings
{
public:
	// Adds a setting; its value comes from the loaded file when it has one.
	Setting &define(Setting s);
	Setting *find(const std::string &section, const std::string &key);
	const Setting *find(const std::string &section, const std::string &key) const;
	std::vector<Setting> &all() { return settings_; }
	const std::vector<Setting> &all() const { return settings_; }

	std::string get(const std::string &section, const std::string &key) const;
	bool get_bool(const std::string &section, const std::string &key) const;
	int get_int(const std::string &section, const std::string &key) const;
	double get_float(const std::string &section, const std::string &key) const;
	// Returns false when the value isn't valid for the setting.
	bool set(const std::string &section, const std::string &key, const std::string &value);
	// Bumped by every change, so others can notice.
	unsigned generation() const { return generation_; }

	// Every visible, editable setting as Arcadia's settings catalogue (JSON).
	std::string catalogue_json() const;

	bool load(const std::filesystem::path &file);
	bool save(const std::filesystem::path &file) const;
	bool dirty() const { return dirty_; }
	void mark_saved() { dirty_ = false; }

	static std::string normalise(const Setting &s, const std::string &text, bool *ok = nullptr);
	static bool parse_bool(const std::string &text);

private:
	struct Raw
	{
		std::string section, key, value; // as written, quotes removed
		bool quoted = false;
	};
	std::vector<Setting> settings_;
	std::vector<Raw> raw_; // everything read from the file, in order
	std::vector<std::string> section_order_;
	unsigned generation_ = 0;
	bool dirty_ = false;
	const Raw *raw_value(const std::string &section, const std::string &key) const;
};

std::string lower(std::string s);
std::string trim(const std::string &s);
} // namespace scarab
