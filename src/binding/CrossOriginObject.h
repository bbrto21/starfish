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

#ifndef __StarfishCrossOriginObject__
#define __StarfishCrossOriginObject__

#include <EscargotPublic.h>

namespace Starfish {

// What a Window or Location shows to a document that is not same
// origin-domain with it: a few members, whose functions belong to the realm of
// the caller.
// https://html.spec.whatwg.org/multipage/nav-history-apis.html#cross-origin-objects
//
// Those functions act on their receiver, so each realm needs one set for all
// the windows it reaches, and creates a function when it first asks for it.
class CrossOriginObject {
public:
    static const Escargot::GlobalObjectProxyObjectRef::CrossOriginHandler*
    windowHandler();
    static const Escargot::GlobalObjectProxyObjectRef::CrossOriginHandler*
    locationHandler();
};

} // namespace Starfish

#endif
