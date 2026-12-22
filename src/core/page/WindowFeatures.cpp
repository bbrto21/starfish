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
#include "core/page/WindowFeatures.h"

#include "core/dom/parser/HTMLParserIdioms.h"

namespace Starfish {

namespace {

    using FeatureMap = std::vector<std::pair<std::string, std::string>>;

    // https://html.spec.whatwg.org/multipage/nav-history-apis.html#feature-separator
    bool isFeatureSeparator(char c)
    {
        return c == ' ' || c == '\t' || c == '\n' || c == '\f' || c == '\r' ||
               c == '=' || c == ',';
    }

    std::string collectFeatureToken(const std::string& input, size_t& position)
    {
        std::string token;
        while (position < input.size() &&
               !isFeatureSeparator(input[position])) {
            char c = input[position++];
            token += (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
        }
        return token;
    }

    // https://html.spec.whatwg.org/multipage/nav-history-apis.html#normalizing-the-feature-name
    std::string normalizeFeatureName(const std::string& name)
    {
        if (name == "screenx") {
            return "left";
        }
        if (name == "screeny") {
            return "top";
        }
        if (name == "innerwidth") {
            return "width";
        }
        if (name == "innerheight") {
            return "height";
        }
        return name;
    }

    // https://html.spec.whatwg.org/multipage/nav-history-apis.html#concept-window-open-features-tokenize
    FeatureMap tokenize(const std::string& input)
    {
        FeatureMap features;
        size_t position = 0;
        while (position < input.size()) {
            while (position < input.size() &&
                   isFeatureSeparator(input[position])) {
                position++;
            }
            std::string name =
                normalizeFeatureName(collectFeatureToken(input, position));

            while (position < input.size() && input[position] != '=') {
                if (input[position] == ',' ||
                    !isFeatureSeparator(input[position])) {
                    break;
                }
                position++;
            }

            std::string value;
            if (position < input.size() &&
                isFeatureSeparator(input[position])) {
                while (position < input.size() &&
                       isFeatureSeparator(input[position])) {
                    if (input[position] == ',') {
                        break;
                    }
                    position++;
                }
                value = collectFeatureToken(input, position);
            }

            if (name.empty()) {
                continue;
            }
            auto existing =
                std::find_if(features.begin(), features.end(),
                             [&](const std::pair<std::string, std::string>& f) {
                                 return f.first == name;
                             });
            if (existing == features.end()) {
                features.push_back(std::make_pair(name, value));
            } else {
                existing->second = value;
            }
        }
        return features;
    }

    Optional<int> parseInteger(const std::string& value)
    {
        int parsed = 0;
        if (parseHTMLInteger(String::fromUTF8(value.data(), value.size()),
                             parsed)) {
            return parsed;
        }
        return {};
    }

    // https://html.spec.whatwg.org/multipage/nav-history-apis.html#concept-window-open-features-parse-boolean
    bool parseBooleanFeature(const std::string& value)
    {
        if (value.empty() || value == "yes" || value == "true") {
            return true;
        }
        Optional<int> parsed = parseInteger(value);
        return parsed && parsed.value() != 0;
    }

    const std::string* find(const FeatureMap& features, const char* name)
    {
        for (const auto& feature : features) {
            if (feature.first == name) {
                return &feature.second;
            }
        }
        return nullptr;
    }

    bool takeBooleanFeature(FeatureMap& features, const char* name)
    {
        for (auto it = features.begin(); it != features.end(); ++it) {
            if (it->first == name) {
                bool result = parseBooleanFeature(it->second);
                features.erase(it);
                return result;
            }
        }
        return false;
    }

    bool isFeatureSet(const FeatureMap& features, const char* name,
                      bool defaultValue)
    {
        const std::string* value = find(features, name);
        return value ? parseBooleanFeature(*value) : defaultValue;
    }

    // https://html.spec.whatwg.org/multipage/nav-history-apis.html#popup-window-is-requested
    bool isPopupRequested(const FeatureMap& features)
    {
        if (features.empty()) {
            return false;
        }
        if (const std::string* popup = find(features, "popup")) {
            return parseBooleanFeature(*popup);
        }
        if (!isFeatureSet(features, "location", false) &&
            !isFeatureSet(features, "toolbar", false)) {
            return true;
        }
        if (!isFeatureSet(features, "menubar", false)) {
            return true;
        }
        if (!isFeatureSet(features, "resizable", true)) {
            return true;
        }
        if (!isFeatureSet(features, "scrollbars", false)) {
            return true;
        }
        return !isFeatureSet(features, "status", false);
    }

    Optional<int> integerFeature(const FeatureMap& features, const char* name)
    {
        const std::string* value = find(features, name);
        return value ? parseInteger(*value) : Optional<int>();
    }

    // https://drafts.csswg.org/cssom-view/#set-up-browsing-context-features
    // Zero, which an invalid value is read as, asks for no size. A size that
    // is too small is clamped to one the window can have.
    Optional<int> sizeFeature(const FeatureMap& features, const char* name)
    {
        Optional<int> size = integerFeature(features, name);
        if (!size || !size.value()) {
            return {};
        }
        return std::max(size.value(), 1);
    }

} // namespace

WindowFeatures WindowFeatures::parse(String* source)
{
    FeatureMap features = tokenize(source->toUTF8NonGCString());

    WindowFeatures result;
    if (find(features, "noopener")) {
        result.noopener = takeBooleanFeature(features, "noopener");
    }
    if (find(features, "noreferrer")) {
        result.noreferrer = takeBooleanFeature(features, "noreferrer");
    }
    // noreferrer implies noopener.
    result.noopener |= result.noreferrer;

    result.popup = isPopupRequested(features);
    result.left = integerFeature(features, "left");
    result.top = integerFeature(features, "top");
    result.width = sizeFeature(features, "width");
    result.height = sizeFeature(features, "height");
    return result;
}

} // namespace Starfish
