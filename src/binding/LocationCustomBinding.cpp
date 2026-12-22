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
#include "binding/BindingInterface.h"
#include "binding/ScriptBindingInstance.h"
#include "binding/ScriptBindingSecurity.h"
#include "binding/ScriptWrappable.h"
#include "core/dom/Document.h"
#include "core/dom/DOMException.h"
#include "core/page/Location.h"
#include "core/page/Window.h"

#include <EscargotPublic.h>
using namespace Escargot;

namespace Starfish {

typedef void (Location::*NavigateMethod)(Document* entry, Document* incumbent,
                                         String* url);

// The document of the function that is running, which called into the engine.
// Not every such function belongs to the document whose script was entered: a
// page can call a function of its frame.
// https://html.spec.whatwg.org/multipage/webappapis.html#incumbent-global-object
static Document* fetchIncumbentDocument(ExecutionStateRef* state)
{
    OptionalRef<ExecutionStateRef> caller = state->parent();
    return fetchDocument(caller ? caller->context() : state->context());
}

// Navigates a location for the script that is running. That script can belong
// to another document than the location does: an opener sets the location of
// the window it opened.
static ValueRef* navigateFromScript(ExecutionStateRef* state,
                                    Optional<Location*> location,
                                    ValueRef* value,
                                    NavigateMethod method = &Location::setHref)
{
    String* url = toBrowserString(state, value);
    if (location) {
        try {
            (location.value()->*method)(fetchResponsibleDocument(state),
                                        fetchIncumbentDocument(state), url);
        } catch (DOMException* e) {
            rethrowBindingDOMException(state, e, __MODULE__, __LINE__);
        }
    }
    return ValueRef::createUndefined();
}

ValueRef* assignLocationFunction(ExecutionStateRef* state, ValueRef* thisValue,
                                 size_t argc, ValueRef** argv,
                                 bool isNewExpression)
{
    GENERATE_THIS_AND_CHECK_TYPE(Location);
    try {
        if (!ScriptBindingSecurity::
                shouldAllowCrossOriginScriptAPIAccessToLocation(state,
                                                                originalObj)) {
            return ValueRef::createUndefined();
        }
    } catch (DOMException* e) {
        rethrowBindingDOMException(state, e, __MODULE__, __LINE__);
    }
    if (argc < 1) {
        throwBindingArgumentCountError(state, "Location", "assign", "1", argc,
                                       __MODULE__, __LINE__);
    }
    return navigateFromScript(state, originalObj, argv[0], &Location::assign);
}

ValueRef* replaceLocationFunction(ExecutionStateRef* state, ValueRef* thisValue,
                                  size_t argc, ValueRef** argv,
                                  bool isNewExpression)
{
    GENERATE_THIS_AND_CHECK_TYPE(Location);
    if (argc < 1) {
        throwBindingArgumentCountError(state, "Location", "replace", "1", argc,
                                       __MODULE__, __LINE__);
    }
    return navigateFromScript(state, originalObj, argv[0], &Location::replace);
}

ValueRef* hrefLocationSetterFunction(ExecutionStateRef* state,
                                     ValueRef* thisValue, size_t argc,
                                     ValueRef** argv, bool isNewExpression)
{
    GENERATE_THIS_AND_CHECK_TYPE(Location);
    return navigateFromScript(state, originalObj, argv[0]);
}

ValueRef* locationWindowSetterFunction(ExecutionStateRef* state,
                                       ValueRef* thisValue, size_t argc,
                                       ValueRef** argv, bool isNewExpression)
{
    GENERATE_WINDOW();
    return navigateFromScript(state, window->location(), argv[0]);
}

ValueRef* locationDocumentSetterFunction(ExecutionStateRef* state,
                                         ValueRef* thisValue, size_t argc,
                                         ValueRef** argv, bool isNewExpression)
{
    GENERATE_THIS_AND_CHECK_TYPE(Document);
    return navigateFromScript(state, originalObj->location(), argv[0]);
}

} // namespace Starfish
