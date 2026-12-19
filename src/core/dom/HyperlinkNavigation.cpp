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
#include "HyperlinkNavigation.h"

#include "Starfish.h"

#include "core/dom/Document.h"
#include "core/dom/Element.h"
#include "core/dom/Traverse.h"
#include "core/page/BrowsingContext.h"
#include "core/page/Location.h"
#include "core/page/WebView.h"
#include "core/page/Window.h"
#include "browser/history/HistoryManager.h"
#include "platform/loader/ResourceURL.h"

namespace Starfish {

String* hyperlinkTarget(Element* subject, Optional<String*> target)
{
    StaticStrings* ss = subject->starfish()->staticStrings();
    if (!target) {
        target = subject->getAttribute(ss->m_target);
    }
    if (target) {
        return target.value();
    }
    Node* base = subject->document()->childMatchedBy(
        subject->document(), [ss](Node* node) {
            return node->isHTMLBaseElement() &&
                   node->asElement()->hasAttribute(ss->m_target) != SIZE_MAX;
        });
    if (base) {
        return base->asElement()->getAttributeOrEmpty(ss->m_target);
    }
    return String::emptyString;
}

static bool isASCIIWhitespace(char32_t c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\f' || c == '\r';
}

static bool hasLinkType(String* rel, const char* type)
{
    size_t length = rel->length();
    size_t typeLength = strlen(type);
    size_t i = 0;
    while (i < length) {
        while (i < length && isASCIIWhitespace(rel->charAt(i))) {
            i++;
        }
        size_t start = i;
        while (i < length && !isASCIIWhitespace(rel->charAt(i))) {
            i++;
        }
        if (i - start != typeLength) {
            continue;
        }
        bool matches = true;
        for (size_t j = 0; j < typeLength && matches; j++) {
            matches = toASCIILower(rel->charAt(start + j)) ==
                      (char32_t)(unsigned char)type[j];
        }
        if (matches) {
            return true;
        }
    }
    return false;
}

static bool isBlankTarget(String* target)
{
    return target->length() == 6 &&
           target->toASCIILower()->equals(String::createASCIIString("_blank"));
}

bool hyperlinkNoopener(Element* subject, String* target)
{
    String* rel = subject->getAttributeOrEmpty(
        subject->starfish()->staticStrings()->m_rel);
    if (hasLinkType(rel, "noopener") || hasLinkType(rel, "noreferrer")) {
        return true;
    }
    return !hasLinkType(rel, "opener") && isBlankTarget(target);
}

bool hyperlinkNoreferrer(Element* subject)
{
    return hasLinkType(subject->getAttributeOrEmpty(
                           subject->starfish()->staticStrings()->m_rel),
                       "noreferrer");
}

bool navigateOtherNavigable(Element* subject, String* target, ResourceURL* url,
                            ReferrerURL* referrer, bool noopener,
                            bool noreferrer)
{
    BrowsingContext* own = subject->document()->browsingContext();
    auto chosen = own->chooseNavigable(target);
    if (chosen.createNew) {
        WebView* webView = subject->document()->webView();
        if (!webView->canCreateWindow()) {
            return false;
        }
        auto* request = new WindowOpenRequest;
        request->url = url;
        request->targetName = target;
        request->features.noopener = noopener;
        request->features.noreferrer = noreferrer;
        if (auto created = webView->createWindow(request)) {
            created.value()->navigateAsync(url, HistoryManagerAction::Add,
                                           referrer);
        }
        return true;
    }
    if (!chosen.existing || chosen.existing.value() == own) {
        return false;
    }
    chosen.existing.value()->window()->location()->assign(
        url, referrer, false, Location::NavigationSource::AnchorClick);
    return true;
}

} // namespace Starfish
