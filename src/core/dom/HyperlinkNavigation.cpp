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
#include "core/page/Window.h"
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

bool navigateOtherNavigable(Element* subject, String* target, ResourceURL* url,
                            ReferrerURL* referrer)
{
    BrowsingContext* own = subject->document()->browsingContext();
    auto chosen = own->chooseNavigable(target);
    if (chosen.createNew || !chosen.existing ||
        chosen.existing.value() == own) {
        return false;
    }
    chosen.existing.value()->window()->location()->assign(
        url, referrer, false, Location::NavigationSource::AnchorClick);
    return true;
}

} // namespace Starfish
