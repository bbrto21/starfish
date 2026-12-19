/*
 * Copyright (c) 2026-present Samsung Electronics Co., Ltd
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2.1 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301
 *  USA
 */

#include "StarfishConfig.h"
#include "WindowFeatures.h"

#include <climits>
#include <map>
#include <string>

namespace Starfish {

using FeatureMap = std::map<std::string, std::string>;

static bool isFeatureSeparator(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\f' || c == '\r' ||
           c == '=' || c == ',';
}

static std::string toASCIILower(std::string s)
{
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') {
            c = c - 'A' + 'a';
        }
    }
    return s;
}

// https://html.spec.whatwg.org/multipage/nav-history-apis.html#concept-window-open-features-tokenize
static FeatureMap tokenize(const std::string& features)
{
    FeatureMap tokenized;
    size_t position = 0;
    size_t length = features.length();
    while (position < length) {
        while (position < length && isFeatureSeparator(features[position])) {
            position++;
        }
        size_t start = position;
        while (position < length && !isFeatureSeparator(features[position])) {
            position++;
        }
        std::string name =
            toASCIILower(features.substr(start, position - start));
        // https://html.spec.whatwg.org/multipage/nav-history-apis.html#normalizing-the-feature-name
        if (name == "screenx") {
            name = "left";
        } else if (name == "screeny") {
            name = "top";
        } else if (name == "innerwidth") {
            name = "width";
        } else if (name == "innerheight") {
            name = "height";
        }
        while (position < length && features[position] != '=') {
            if (features[position] == ',' ||
                !isFeatureSeparator(features[position])) {
                break;
            }
            position++;
        }
        std::string value;
        if (position < length && isFeatureSeparator(features[position])) {
            while (position < length &&
                   isFeatureSeparator(features[position])) {
                if (features[position] == ',') {
                    break;
                }
                position++;
            }
            start = position;
            while (position < length &&
                   !isFeatureSeparator(features[position])) {
                position++;
            }
            value = toASCIILower(features.substr(start, position - start));
        }
        if (!name.empty()) {
            tokenized[name] = value;
        }
    }
    return tokenized;
}

// https://html.spec.whatwg.org/multipage/common-microsyntaxes.html#rules-for-parsing-integers
static Optional<int> parseInteger(const std::string& input)
{
    size_t position = 0;
    size_t length = input.length();
    while (position < length &&
           (input[position] == ' ' || input[position] == '\t' ||
            input[position] == '\n' || input[position] == '\f' ||
            input[position] == '\r')) {
        position++;
    }
    bool negative = false;
    if (position < length &&
        (input[position] == '-' || input[position] == '+')) {
        negative = input[position] == '-';
        position++;
    }
    if (position >= length || input[position] < '0' || input[position] > '9') {
        return {};
    }
    long long value = 0;
    while (position < length && input[position] >= '0' &&
           input[position] <= '9') {
        if (value <= INT_MAX) {
            value = value * 10 + (input[position] - '0');
        }
        position++;
    }
    if (value > INT_MAX) {
        value = INT_MAX;
    }
    return static_cast<int>(negative ? -value : value);
}

// https://html.spec.whatwg.org/multipage/nav-history-apis.html#concept-window-open-features-parse-boolean
static bool parseBoolean(const std::string& value)
{
    if (value.empty() || value == "yes" || value == "true") {
        return true;
    }
    Optional<int> parsed = parseInteger(value);
    return parsed && parsed.value() != 0;
}

// https://html.spec.whatwg.org/multipage/nav-history-apis.html#window-feature-is-set
static bool isFeatureSet(const FeatureMap& features, const char* name,
                         bool defaultValue)
{
    auto it = features.find(name);
    if (it == features.end()) {
        return defaultValue;
    }
    return parseBoolean(it->second);
}

// https://html.spec.whatwg.org/multipage/nav-history-apis.html#popup-window-is-requested
static bool isPopupRequested(const FeatureMap& features)
{
    if (features.empty()) {
        return false;
    }
    auto it = features.find("popup");
    if (it != features.end()) {
        return parseBoolean(it->second);
    }
    bool location = isFeatureSet(features, "location", false);
    bool toolbar = isFeatureSet(features, "toolbar", false);
    if (!location && !toolbar) {
        return true;
    }
    return !isFeatureSet(features, "menubar", false) ||
           !isFeatureSet(features, "resizable", true) ||
           !isFeatureSet(features, "scrollbars", false) ||
           !isFeatureSet(features, "status", false);
}

static Optional<int> integerFeature(const FeatureMap& features,
                                    const char* name)
{
    auto it = features.find(name);
    if (it == features.end()) {
        return {};
    }
    return parseInteger(it->second);
}

WindowFeatures WindowFeatures::parse(String* features)
{
    auto utf8 = features->toUTF8NonGCString();
    FeatureMap tokenized = tokenize(std::string(utf8.data(), utf8.size()));
    WindowFeatures result;
    result.popup = isPopupRequested(tokenized);
    auto it = tokenized.find("noopener");
    if (it != tokenized.end()) {
        result.noopener = parseBoolean(it->second);
    }
    it = tokenized.find("noreferrer");
    if (it != tokenized.end()) {
        result.noreferrer = parseBoolean(it->second);
    }
    if (result.noreferrer) {
        result.noopener = true;
    }
    result.left = integerFeature(tokenized, "left");
    result.top = integerFeature(tokenized, "top");
    result.width = integerFeature(tokenized, "width");
    result.height = integerFeature(tokenized, "height");
    return result;
}

} // namespace Starfish
