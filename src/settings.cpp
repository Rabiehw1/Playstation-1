// See settings.h.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#include "settings.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace scarab
{
namespace fs = std::filesystem;

std::string lower(std::string s)
{
	for (char &c : s)
		if (c >= 'A' && c <= 'Z')
			c = char(c - 'A' + 'a');
	return s;
}

std::string trim(const std::string &s)
{
	const auto a = s.find_first_not_of(" \t\r\n");
	if (a == std::string::npos)
		return {};
	const auto b = s.find_last_not_of(" \t\r\n");
	return s.substr(a, b - a + 1);
}

bool Settings::parse_bool(const std::string &text)
{
	const std::string t = lower(trim(text));
	if (t == "true" || t == "yes" || t == "on" || t == "enabled")
		return true;
	if (t == "false" || t == "no" || t == "off" || t == "disabled" || t.empty())
		return false;
	return std::atof(t.c_str()) != 0.0;
}

// The text form a setting keeps: "true"/"false", a number, or one of the choices.
std::string Settings::normalise(const Setting &s, const std::string &text, bool *ok)
{
	if (ok)
		*ok = true;
	const std::string t = trim(text);
	switch (s.kind)
	{
	case Kind::Bool:
		return parse_bool(t) ? "true" : "false";
	case Kind::Int:
	{
		char *end = nullptr;
		const double v = std::strtod(t.c_str(), &end);
		if (t.empty() || (end && *end) || !std::isfinite(v))
		{
			if (ok)
				*ok = false;
			return s.fallback;
		}
		long n = std::lround(v);
		if (s.control == Control::Range)
			n = long(std::clamp(double(n), s.min, s.max));
		return std::to_string(n);
	}
	case Kind::Float:
	{
		char *end = nullptr;
		double v = std::strtod(t.c_str(), &end);
		if (t.empty() || (end && *end) || !std::isfinite(v))
		{
			if (ok)
				*ok = false;
			return s.fallback;
		}
		if (s.control == Control::Range)
			v = std::clamp(v, s.min, s.max);
		char buf[64];
		std::snprintf(buf, sizeof(buf), "%g", v);
		return buf;
	}
	case Kind::Choice:
		for (const auto &c : s.choices)
			if (c.first == t)
				return t;
		// Also accept a label, or the value in another case.
		for (const auto &c : s.choices)
			if (lower(c.first) == lower(t) || c.second == t)
				return c.first;
		if (ok)
			*ok = false;
		return s.fallback;
	case Kind::String:
		return t;
	}
	return t;
}

const Settings::Raw *Settings::raw_value(const std::string &section, const std::string &key) const
{
	const std::string ls = lower(section), lk = lower(key);
	for (const auto &r : raw_)
		if (lower(r.section) == ls && lower(r.key) == lk)
			return &r; // first assignment wins
	return nullptr;
}

Setting &Settings::define(Setting s)
{
	if (Setting *existing = find(s.section, s.key))
	{
		const std::string keep = existing->value;
		*existing = std::move(s);
		existing->value = keep.empty() ? existing->fallback : normalise(*existing, keep);
		return *existing;
	}
	bool ok = true;
	if (const Raw *r = raw_value(s.section, s.key))
		s.value = normalise(s, r->value, &ok);
	else
		s.value = s.fallback;
	if (!ok)
		s.value = s.fallback;
	settings_.push_back(std::move(s));
	return settings_.back();
}

Setting *Settings::find(const std::string &section, const std::string &key)
{
	const std::string ls = lower(section), lk = lower(key);
	for (auto &s : settings_)
		if (lower(s.section) == ls && lower(s.key) == lk)
			return &s;
	return nullptr;
}

const Setting *Settings::find(const std::string &section, const std::string &key) const
{
	return const_cast<Settings *>(this)->find(section, key);
}

std::string Settings::get(const std::string &section, const std::string &key) const
{
	const Setting *s = find(section, key);
	return s ? s->value : std::string();
}

bool Settings::get_bool(const std::string &section, const std::string &key) const
{
	return parse_bool(get(section, key));
}

int Settings::get_int(const std::string &section, const std::string &key) const
{
	return int(std::lround(std::atof(get(section, key).c_str())));
}

double Settings::get_float(const std::string &section, const std::string &key) const
{
	return std::atof(get(section, key).c_str());
}

bool Settings::set(const std::string &section, const std::string &key, const std::string &value)
{
	Setting *s = find(section, key);
	if (!s || s->control == Control::ReadOnly)
		return false;
	bool ok = true;
	const std::string v = normalise(*s, value, &ok);
	if (!ok)
		return false;
	if (v != s->value)
	{
		s->value = v;
		dirty_ = true;
		generation_++;
	}
	return true;
}

bool Settings::load(const fs::path &file)
{
	raw_.clear();
	section_order_.clear();
	std::ifstream in(file, std::ios::binary);
	if (!in)
		return false;
	std::string line, section;
	while (std::getline(in, line))
	{
		line = trim(line);
		if (line.empty() || line[0] == '#' || line[0] == ';')
			continue;
		if (line.front() == '[' && line.back() == ']')
		{
			section = trim(line.substr(1, line.size() - 2));
			if (std::none_of(section_order_.begin(), section_order_.end(),
			                 [&](const std::string &n) { return lower(n) == lower(section); }))
				section_order_.push_back(section);
			continue;
		}
		const auto eq = line.find('=');
		if (eq == std::string::npos)
			continue;
		Raw r;
		r.section = section;
		r.key = trim(line.substr(0, eq));
		std::string v = trim(line.substr(eq + 1));
		if (v.size() >= 2 && v.front() == '"' && v.back() == '"')
		{
			v = v.substr(1, v.size() - 2);
			r.quoted = true;
		}
		r.value = v;
		if (!r.key.empty())
			raw_.push_back(std::move(r));
	}
	for (auto &s : settings_)
	{
		bool ok = true;
		if (const Raw *r = raw_value(s.section, s.key))
			s.value = normalise(s, r->value, &ok);
		if (!ok)
			s.value = s.fallback;
	}
	dirty_ = false;
	return true;
}

namespace
{
std::string literal(const Setting &s)
{
	switch (s.kind)
	{
	case Kind::Bool:
		return Settings::parse_bool(s.value) ? "True" : "False";
	case Kind::Int:
	case Kind::Float:
		return s.value;
	default:
		break;
	}
	// Arcadia writes numbers that are choices without quotes; do the same.
	const bool number = !s.value.empty() && s.value.find_first_not_of("-0123456789.") == std::string::npos;
	return number ? s.value : "\"" + s.value + "\"";
}

std::string comment(std::string text)
{
	for (char &c : text)
		if (c == '\n' || c == '\r')
			c = ' ';
	if (text.size() > 400)
		text = text.substr(0, 397) + "...";
	return text;
}
} // namespace

bool Settings::save(const fs::path &file) const
{
	// Sections in the order they were defined, then any others from the file.
	std::vector<std::string> sections;
	auto add = [&](const std::string &name) {
		if (std::none_of(sections.begin(), sections.end(),
		                 [&](const std::string &n) { return lower(n) == lower(name); }))
			sections.push_back(name);
	};
	for (const auto &s : settings_)
		add(s.section);
	for (const auto &n : section_order_)
		add(n);

	std::ostringstream out;
	out << "# Scarab settings. Arcadia edits this file too; Scarab rewrites it when you\n"
	       "# change a setting in the game menu. Unknown entries are kept.\n";
	for (const auto &sec : sections)
	{
		out << "\n[" << sec << "]\n";
		for (const auto &s : settings_)
		{
			if (lower(s.section) != lower(sec))
				continue;
			out << "\n";
			if (!s.label.empty() || !s.help.empty())
				out << "# " << comment(s.label.empty() ? s.help : s.help.empty() ? s.label : s.label + ". " + s.help)
				    << "\n";
			out << s.key << " = " << literal(s) << "\n";
		}
		for (const auto &r : raw_)
		{
			if (lower(r.section) != lower(sec) || find(r.section, r.key))
				continue;
			if (&r != raw_value(r.section, r.key))
				continue; // a later duplicate, which nothing reads
			out << "\n" << r.key << " = " << (r.quoted ? "\"" + r.value + "\"" : r.value) << "\n";
		}
	}

	std::error_code ec;
	fs::create_directories(file.parent_path(), ec);
	const fs::path tmp = file.string() + ".new";
	{
		std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
		if (!f)
			return false;
		const std::string text = out.str();
		f.write(text.data(), std::streamsize(text.size()));
		if (!f)
			return false;
	}
	fs::rename(tmp, file, ec);
	if (ec)
	{
		fs::remove(file, ec);
		fs::rename(tmp, file, ec);
	}
	return !ec;
}

namespace
{
std::string json_text(const std::string &v)
{
	std::string out = "\"";
	for (unsigned char c : v)
	{
		if (c == '"' || c == '\\')
		{
			out += '\\';
			out += char(c);
		}
		else if (c == '\n')
			out += "\\n";
		else if (c < 0x20)
		{
			char buf[8];
			std::snprintf(buf, sizeof(buf), "\\u%04x", c);
			out += buf;
		}
		else
			out += char(c);
	}
	return out + "\"";
}
} // namespace

std::string Settings::catalogue_json() const
{
	std::string out = "[\n";
	bool first = true;
	for (const auto &s : settings_)
	{
		if (!s.visible || s.control == Control::ReadOnly)
			continue;
		const char *kind = "string";
		std::string fallback = json_text(s.fallback);
		switch (s.kind)
		{
		case Kind::Bool:
			kind = "bool";
			fallback = parse_bool(s.fallback) ? "true" : "false";
			break;
		case Kind::Int:
			kind = "integer";
			fallback = s.fallback.empty() ? "0" : s.fallback;
			break;
		case Kind::Float:
			kind = "float";
			fallback = s.fallback.empty() ? "0" : s.fallback;
			break;
		case Kind::Choice:
			kind = "enum";
			break;
		case Kind::String:
			break;
		}
		if (!first)
			out += ",\n";
		first = false;
		out += "  {\"section\": " + json_text(s.section) + ", \"key\": " + json_text(s.key) + ", \"kind\": \"" + kind +
		       "\", \"default\": " + fallback + ", \"choices\": [";
		for (size_t i = 0; i < s.choices.size(); i++)
			out += (i ? ", " : "") + json_text(s.choices[i].first);
		out += "], \"title\": " + json_text(s.label) + ", \"page\": " + json_text(s.page) + ", \"group\": \"\"";
		if (!s.help.empty())
			out += ", \"hint\": " + json_text(s.help);
		out += "}";
	}
	return out + "\n]\n";
}
} // namespace scarab
