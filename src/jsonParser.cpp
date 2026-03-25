// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Gwenhael Goavec-Merou <gwenhael.goavec-merou@trabucayre.com>
 */

#include <iostream>
#include <map>
#include <string>
#include <utility>

#include "display.hpp"

#include "jsonParser.hpp"

std::string JSONParser::replace_ff(const std::string& input) const
{
	std::string out;
	out.reserve(input.size());
	for (const char c : input)
		out.push_back((static_cast<unsigned char>(c) == 0xff) ? ' ' : c);
	return out;
}

bool JSONParser::parse()
{
	for (size_t idx = 0; idx < _raw_json.size(); idx++) {
		const std::string sanitized = replace_ff(_raw_json[idx]);
		size_t pos = 0;
		if (!parseObject(sanitized, pos, "")) {
			printError("JSONParser: failed to parse input " +
				std::to_string(idx));
			return false;
		}
		/* nothing allowed after the object */
		if (skipSpaces(sanitized, pos)) {
			printError("JSONParser: unexpected data at position " +
				std::to_string(pos) + " of input " + std::to_string(idx));
			return false;
		}
	}
	return true;
}

std::string JSONParser::get_value_from_key(const std::string &key) const
{
	std::map<std::string, std::string>::const_iterator value =
		_map_json.find(key);
	if (value == _map_json.end())
		return "";
	return value->second;
}

void JSONParser::display() const
{
	for (const std::pair<const std::string, std::string> &t : _map_json)
		std::cout << t.first << " = " << t.second << '\n';
}

bool JSONParser::skipSpaces(const std::string& s, size_t& i) const
{
	static constexpr const char* kSpaces = " \t\n\r\f\v";
	size_t next = s.find_first_not_of(kSpaces, i);
	i = (next == std::string::npos) ? s.size() : next;
	return i < s.size();
}

bool JSONParser::parseString(const std::string& s, size_t& i, std::string& out) const
{
	out.clear();
	if (i >= s.size()) {
		printError("JSONParser: unexpected end of input while parsing string");
		return false;
	}

	if (s[i] != '"') {
		printError("JSONParser: expected '\"' at position " + std::to_string(i));
		return false;
	}

	const size_t begin = i + 1;
	/* search closing quote */
	const size_t end = s.find('"', begin);
	/* not found: error */
	if (end == std::string::npos) {
		printError("JSONParser: unterminated string at position " +
			std::to_string(i));
		return false;
	}

	i = end + 1; // skip closing quote
	out = s.substr(begin, end - begin);
	return true;
}

bool JSONParser::parseValue(const std::string& s, size_t& i,
		const std::string& prefix, const std::string& key)
{
	if (i >= s.size()) {
		printError("JSONParser: unterminated object");
		return false;
	}

	switch (s[i]) {
		case '"': {
			std::string value;
			if (!parseString(s, i, value))
				return false;
			_map_json[prefix + key] = std::move(value);
			return true;
		}
		case '{':
			return parseObject(s, i, prefix + key + ".");
		default:
			printError("JSONParser: unsupported JSON value at position " +
				std::to_string(i));
			return false;
	}
}

bool JSONParser::parseObject(const std::string& s, size_t& i,
				 const std::string& prefix)
{
	/* Blank line */
	if (!skipSpaces(s, i))
		return true;

	if (s[i] != '{') {
		printError("JSONParser: expected '{' at position " + std::to_string(i));
		return false;
	}

	i++; // skip '{'

	while (i < s.size()) {
		if (!skipSpaces(s, i)) {
			printError("JSONParser: unterminated object");
			return false;
		}

		if (s[i] == '}') {
			i++;
			return true;
		}

		std::string key;
		if (!parseString(s, i, key))
			return false;

		if (!skipSpaces(s, i)) {
			printError("JSONParser: unterminated object");
			return false;
		}

		if (s[i] != ':') {
			printError("JSONParser: expected ':' at position " + std::to_string(i));
			return false;
		}
		i++;

		if (!skipSpaces(s, i)) {
			printError("JSONParser: unterminated object");
			return false;
		}

		if (!parseValue(s, i, prefix, key))
			return false;

		if (!skipSpaces(s, i)) {
			printError("JSONParser: unterminated object");
			return false;
		}

		switch (s[i]) {
			case ',':
				i++;
				continue;
			case '}':
				i++;
				return true;
			default:
				printError("JSONParser: expected ',' or '}' at position " +
					std::to_string(i));
				return false;
		}
	}

	printError("JSONParser: unterminated object");
	return false;
}
