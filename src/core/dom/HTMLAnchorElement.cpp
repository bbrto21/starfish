/*
 * Copyright (c) 2017-present Samsung Electronics Co., Ltd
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

#include "core/dom/HTMLAnchorElement.h"

#include "Starfish.h"
#include "core/dom/Document.h"
#include "core/dom/DOMTokenList.h"
#include "core/dom/Event.h"
#include "core/page/Window.h"

namespace Starfish {

void* HTMLAnchorElement::operator new(size_t size)
{
    STARFISH_ASSERT(size == sizeof(HTMLAnchorElement));
    bool& typeInited = GCDescriptorCache<HTMLAnchorElement>::inited;
    GC_descr& descr = GCDescriptorCache<HTMLAnchorElement>::descr;
    if (!typeInited) {
        GC_word desc[GC_BITMAP_SIZE(HTMLAnchorElement)] = { 0 };
        GC_set_bit(desc, GC_WORD_OFFSET(HTMLAnchorElement, m_relList));
        HTMLElement::fillGCDescriptor(desc);
        descr = GC_make_descriptor(desc, GC_WORD_LEN(HTMLAnchorElement));
        typeInited = true;
    }
    return GC_MALLOC_EXPLICITLY_TYPED(size, descr);
}

int HTMLAnchorElement::tabIndex()
{
    Optional<String*> result =
        getAttribute(starfish()->staticStrings()->m_tabindex);
    if (result.hasValue()) {
        return String::parseInt(result.getValue());
    }
    return 0;
}

void HTMLAnchorElement::didAttributeChanged(QualifiedName name,
                                            Optional<String*> old, String* val,
                                            bool attributeCreated,
                                            bool attributeRemoved)
{
    HTMLElement::didAttributeChanged(name, old, val, attributeCreated,
                                     attributeRemoved);

    StaticStrings* ss = starfish()->staticStrings();
    if (name == ss->m_tabindex) {
        m_tabIndexWasSetExplicitly = true;
    }
}

DOMTokenList* HTMLAnchorElement::relList()
{
    if (!m_relList) {
        m_relList = new DOMTokenList(this, starfish()->staticStrings()->m_rel);
    }
    return m_relList;
}

String* HTMLAnchorElement::referrerPolicy()
{
    return getAttributeOrEmpty(starfish()->staticStrings()->m_referrerpolicy);
}

void HTMLAnchorElement::setReferrerPolicy(String* policy)
{
    if (ReferrerURL::isValidPolicy(policy)) {
        setAttribute(starfish()->staticStrings()->m_referrerpolicy, policy);
    }
}

bool HTMLAnchorElement::handleDefaultEvent(Event* event)
{
    if (HTMLElement::handleDefaultEvent(event)) {
        return true;
    }
    if (event->type()->equals("click")) {
        const auto& href = starfish()->staticStrings()->m_href;
        Optional<String*> hrefAttr = getAttribute(href);
        if (hrefAttr.hasValue()) {
            followHyperlink(hrefAttr.getValue());
            return true;
        }
    }
    return false;
}

bool HTMLAnchorElement::supportsFocus()
{
    auto href = starfish()->staticStrings()->m_href;
    return const_cast<HTMLAnchorElement*>(this)->hasAttribute(href) != SIZE_MAX
               ? true
               : false;
}
} // namespace Starfish
