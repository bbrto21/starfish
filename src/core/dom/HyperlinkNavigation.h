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

#ifndef __StarfishHyperlinkNavigation__
#define __StarfishHyperlinkNavigation__

namespace Starfish {

class Element;
class ReferrerURL;
class ResourceURL;
class String;

// https://html.spec.whatwg.org/multipage/semantics.html#get-an-element's-target
String* hyperlinkTarget(Element* subject, Optional<String*> target = {});

// https://html.spec.whatwg.org/multipage/links.html#get-an-element's-noopener
bool hyperlinkNoopener(Element* subject, String* target);
// https://html.spec.whatwg.org/multipage/links.html#link-type-noreferrer
bool hyperlinkNoreferrer(Element* subject);

// Navigates the navigable that target names, when that is not the
// subject's own: an existing one, or a new top-level one the embedder
// creates. Returns false when the subject's own navigable is to be
// navigated: also when a new one is asked for and the embedder has no
// handler to create it, so that such links keep working in one window.
// https://html.spec.whatwg.org/multipage/links.html#following-hyperlinks-2
bool navigateOtherNavigable(Element* subject, String* target, ResourceURL* url,
                            ReferrerURL* referrer, bool noopener,
                            bool noreferrer);

} // namespace Starfish

#endif
