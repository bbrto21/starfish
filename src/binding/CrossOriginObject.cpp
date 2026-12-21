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
#include "binding/CrossOriginObject.h"

#include "binding/ScriptBindingInstance.h"
#include "binding/ScriptBindingSecurity.h"
#include "binding/ScriptBindingWindowInstance.h"
#include "core/dom/Document.h"
#include "core/dom/DOMException.h"
#include "core/page/Location.h"
#include "core/page/Window.h"

using namespace Escargot;

namespace Starfish {

// PostMessageCustomBinding.cpp
ValueRef* postMessageWindowFunction(ExecutionStateRef* state,
                                    ValueRef* thisValue, size_t argc,
                                    ValueRef** argv, bool isNewExpression);

// GENERATE_WINDOW() lets the functions below run on a cross-origin window by
// their names, which are those of the generated binding.

static ValueRef* windowGetterFunction(ExecutionStateRef* state,
                                      ValueRef* thisValue, size_t argc,
                                      ValueRef** argv, bool isNewExpression)
{
    GENERATE_WINDOW();
    return window->window()->scriptValue();
}

static ValueRef* lengthGetterFunction(ExecutionStateRef* state,
                                      ValueRef* thisValue, size_t argc,
                                      ValueRef** argv, bool isNewExpression)
{
    GENERATE_WINDOW();
    return ValueRef::create(window->length());
}

static ValueRef* topGetterFunction(ExecutionStateRef* state,
                                   ValueRef* thisValue, size_t argc,
                                   ValueRef** argv, bool isNewExpression)
{
    GENERATE_WINDOW();
    return window->top()->scriptValue();
}

static ValueRef* parentGetterFunction(ExecutionStateRef* state,
                                      ValueRef* thisValue, size_t argc,
                                      ValueRef** argv, bool isNewExpression)
{
    GENERATE_WINDOW();
    Optional<WindowProxy*> parent = window->parent();
    return parent ? parent.value()->scriptValue() : ValueRef::createNull();
}

// The [Custom] getter of Window.location. A page can apply its own getter to
// a window of another origin, so it hides that window's Location as well.
ValueRef* locationWindowGetterFunction(ExecutionStateRef* state,
                                       ValueRef* thisValue, size_t argc,
                                       ValueRef** argv, bool isNewExpression)
{
    GENERATE_WINDOW();
    Location* location = window->location();
    if (ScriptBindingSecurity::canAccess(fetchDocument(state->context()),
                                         window->document())) {
        return location->scriptValue();
    }
    if (!location->crossOriginProxy) {
        auto* proxy = GlobalObjectProxyObjectRef::createWithCrossOriginHandler(
            state, location->scriptObject(),
            CrossOriginObject::locationHandler());
        proxy->setExtraData(location);
        location->crossOriginProxy = proxy;
    }
    return location->crossOriginProxy.value();
}

static ValueRef* locationSetterFunction(ExecutionStateRef* state,
                                        ValueRef* thisValue, size_t argc,
                                        ValueRef** argv, bool isNewExpression)
{
    GENERATE_WINDOW();
    window->location()->setHref(toBrowserString(state, argv[0]));
    return ValueRef::createUndefined();
}

static ValueRef* closeFunction(ExecutionStateRef* state, ValueRef* thisValue,
                               size_t argc, ValueRef** argv,
                               bool isNewExpression)
{
    GENERATE_WINDOW();
    window->close(fetchResponsibleDocument(state));
    return ValueRef::createUndefined();
}

static ValueRef* closedGetterFunction(ExecutionStateRef* state,
                                      ValueRef* thisValue, size_t argc,
                                      ValueRef** argv, bool isNewExpression)
{
    GENERATE_WINDOW();
    return ValueRef::create(window->closed());
}

// The window the engine keeps, not what a page may have put on its own
// `opener` property.
static ValueRef* openerGetterFunction(ExecutionStateRef* state,
                                      ValueRef* thisValue, size_t argc,
                                      ValueRef** argv, bool isNewExpression)
{
    GENERATE_WINDOW();
    return window->opener();
}

static ValueRef* focusFunction(ExecutionStateRef* state, ValueRef* thisValue,
                               size_t argc, ValueRef** argv,
                               bool isNewExpression)
{
    GENERATE_WINDOW();
    window->focus();
    return ValueRef::createUndefined();
}

static ValueRef* blurFunction(ExecutionStateRef* state, ValueRef* thisValue,
                              size_t argc, ValueRef** argv,
                              bool isNewExpression)
{
    GENERATE_WINDOW();
    window->blur();
    return ValueRef::createUndefined();
}

static ValueRef* hrefSetterFunction(ExecutionStateRef* state,
                                    ValueRef* thisValue, size_t argc,
                                    ValueRef** argv, bool isNewExpression)
{
    GENERATE_THIS_AND_CHECK_TYPE(Location);
    originalObj->setHref(toBrowserString(state, argv[0]));
    return ValueRef::createUndefined();
}

static ValueRef* replaceFunction(ExecutionStateRef* state, ValueRef* thisValue,
                                 size_t argc, ValueRef** argv,
                                 bool isNewExpression)
{
    GENERATE_THIS_AND_CHECK_TYPE(Location);
    if (!argc) {
        THROW_EXCEPTION("replace requires a URL argument");
    }
    originalObj->replace(toBrowserString(state, argv[0]));
    return ValueRef::createUndefined();
}

struct CrossOriginProperty {
    const char* name;
    // An operation has `method`, an attribute one or both of the others.
    ScriptNativeFunctionPointer method;
    size_t length;
    ScriptNativeFunctionPointer getter;
    ScriptNativeFunctionPointer setter;
};

// https://html.spec.whatwg.org/multipage/nav-history-apis.html#crossoriginproperties-(-o-)
static const CrossOriginProperty windowProperties[] = {
    { "window", nullptr, 0, windowGetterFunction, nullptr },
    { "self", nullptr, 0, windowGetterFunction, nullptr },
    { "location", nullptr, 0, locationWindowGetterFunction,
      locationSetterFunction },
    { "close", closeFunction, 0, nullptr, nullptr },
    { "closed", nullptr, 0, closedGetterFunction, nullptr },
    { "focus", focusFunction, 0, nullptr, nullptr },
    { "blur", blurFunction, 0, nullptr, nullptr },
    { "frames", nullptr, 0, windowGetterFunction, nullptr },
    { "length", nullptr, 0, lengthGetterFunction, nullptr },
    { "top", nullptr, 0, topGetterFunction, nullptr },
    { "opener", nullptr, 0, openerGetterFunction, nullptr },
    { "parent", nullptr, 0, parentGetterFunction, nullptr },
    { "postMessage", postMessageWindowFunction, 1, nullptr, nullptr },
};

static const CrossOriginProperty locationProperties[] = {
    { "href", nullptr, 0, nullptr, hrefSetterFunction },
    { "replace", replaceFunction, 1, nullptr, nullptr },
};

static FunctionObjectRef* createFunction(ExecutionStateRef* state,
                                         const std::string& name,
                                         ScriptNativeFunctionPointer function,
                                         size_t length)
{
    FunctionObjectRef::NativeFunctionInfo info(
        AtomicStringRef::create(state->context(), name.data(), name.size()),
        function, length, true, false);
    return FunctionObjectRef::create(state, info);
}

static void defineProperty(ExecutionStateRef* state, ObjectRef* exposed,
                           const CrossOriginProperty& property)
{
    std::string name(property.name);
    auto* key = StringRef::createFromASCII(property.name, name.length());
    if (property.method) {
        exposed->defineDataProperty(
            state, key,
            createFunction(state, name, property.method, property.length),
            false, false, true);
        return;
    }
    ValueRef* getter = ValueRef::createUndefined();
    if (property.getter) {
        getter = createFunction(state, "get " + name, property.getter, 0);
    }
    OptionalRef<ValueRef> setter;
    if (property.setter) {
        setter = createFunction(state, "set " + name, property.setter, 1);
    }
    exposed->defineAccessorProperty(
        state, key,
        ObjectRef::AccessorPropertyDescriptor(getter, setter,
                                              ObjectRef::ConfigurablePresent));
}

// Defines the property on `exposed` and returns true when `key` names one of
// `properties`.
template <size_t N>
static bool defineIfListed(ExecutionStateRef* state, ObjectRef* exposed,
                           StringRef* key,
                           const CrossOriginProperty (&properties)[N])
{
    for (const auto& property : properties) {
        if (key->equalsWithASCIIString(property.name, strlen(property.name))) {
            defineProperty(state, exposed, property);
            return true;
        }
    }
    return false;
}

template <size_t N>
static void appendNames(ExecutionStateRef* state, ValueVectorRef* keys,
                        const CrossOriginProperty (&properties)[N])
{
    for (const auto& property : properties) {
        keys->pushBack(
            StringRef::createFromASCII(property.name, strlen(property.name)));
    }
    keys->pushBack(StringRef::createFromASCII("then"));
    auto* vm = state->context()->vmInstance();
    keys->pushBack(vm->toStringTagSymbol());
    keys->pushBack(vm->hasInstanceSymbol());
    keys->pushBack(vm->isConcatSpreadableSymbol());
}

static void denyAccess(ExecutionStateRef* state)
{
    auto* exception =
        new DOMException(fetchDocument(state->context())->executionContext(),
                         DOMException::Code::SECURITY_ERR);
    state->throwException(exception->scriptValue());
}

// https://html.spec.whatwg.org/multipage/nav-history-apis.html#crossoriginpropertyfallback-(-p-)
static ValueRef* propertyFallback(ExecutionStateRef* state, ValueRef* key)
{
    bool readsAsUndefined = false;
    if (key->isString()) {
        readsAsUndefined = key->asString()->equalsWithASCIIString("then", 4);
    } else if (key->isSymbol()) {
        auto* symbol = key->asSymbol();
        auto* vm = state->context()->vmInstance();
        readsAsUndefined = symbol == vm->toStringTagSymbol() ||
                           symbol == vm->hasInstanceSymbol() ||
                           symbol == vm->isConcatSpreadableSymbol();
    }
    if (!readsAsUndefined) {
        denyAccess(state);
    }
    return ValueRef::createUndefined();
}

static OptionalRef<ObjectRef> exposedProperties(
    ExecutionStateRef* state, Document* target,
    Optional<ObjectRef*> ScriptBindingWindowInstance::*cache)
{
    // The document of the running function's own global object. The WindowProxy
    // of that realm may show another document by now, as a function outlives
    // the document that defined it.
    Document* current = fetchDocument(state->context());
    if (current == target ||
        ScriptBindingSecurity::canAccess(current, target)) {
        return {};
    }
    auto* instance = static_cast<ScriptBindingWindowInstance*>(
        fetchScriptBindingInstance(state->context()));
    if (!(instance->*cache)) {
        instance->*cache = ObjectRef::create(state);
    }
    return (instance->*cache).value();
}

static Window* targetWindow(GlobalObjectProxyObjectRef* proxy)
{
    return static_cast<Window*>(proxy->extraData());
}

const GlobalObjectProxyObjectRef::CrossOriginHandler*
CrossOriginObject::windowHandler()
{
    static const GlobalObjectProxyObjectRef::CrossOriginHandler handler = {
        [](ExecutionStateRef* state, GlobalObjectProxyObjectRef* proxy) {
            return exposedProperties(
                state, targetWindow(proxy)->document(),
                &ScriptBindingWindowInstance::crossOriginWindowProperties);
        },
        [](ExecutionStateRef* state, GlobalObjectProxyObjectRef* proxy,
           ObjectRef* exposed, ValueRef* key) -> OptionalRef<ValueRef> {
            Window* window = targetWindow(proxy);
            // https://html.spec.whatwg.org/multipage/nav-history-apis.html#windowproxy-getownproperty
            uint32_t index = key->tryToUseAsIndexProperty(state);
            if (index != ValueRef::InvalidIndexPropertyValue) {
                if (Window* child = window->defaultIndexedGetter(index)) {
                    return child->window()->scriptValue();
                }
                denyAccess(state);
            }
            if (key->isString()) {
                if (defineIfListed(state, exposed, key->asString(),
                                   windowProperties)) {
                    return {};
                }
                if (auto child =
                        window->namedChildWindow(toBrowserString(state, key))) {
                    return child.value()->scriptValue();
                }
            }
            return propertyFallback(state, key);
        },
        [](ExecutionStateRef* state, GlobalObjectProxyObjectRef* proxy) {
            auto* keys = ValueVectorRef::create();
            uint32_t length = targetWindow(proxy)->length();
            for (uint32_t i = 0; i < length; ++i) {
                keys->pushBack(ValueRef::create(i)->toString(state));
            }
            appendNames(state, keys, windowProperties);
            return keys;
        },
        denyAccess,
    };
    return &handler;
}

const GlobalObjectProxyObjectRef::CrossOriginHandler*
CrossOriginObject::locationHandler()
{
    static const GlobalObjectProxyObjectRef::CrossOriginHandler handler = {
        [](ExecutionStateRef* state, GlobalObjectProxyObjectRef* proxy) {
            return exposedProperties(
                state, static_cast<Location*>(proxy->extraData())->document(),
                &ScriptBindingWindowInstance::crossOriginLocationProperties);
        },
        [](ExecutionStateRef* state, GlobalObjectProxyObjectRef*,
           ObjectRef* exposed, ValueRef* key) -> OptionalRef<ValueRef> {
            if (key->isString() &&
                defineIfListed(state, exposed, key->asString(),
                               locationProperties)) {
                return {};
            }
            return propertyFallback(state, key);
        },
        [](ExecutionStateRef* state, GlobalObjectProxyObjectRef*) {
            auto* keys = ValueVectorRef::create();
            appendNames(state, keys, locationProperties);
            return keys;
        },
        denyAccess,
    };
    return &handler;
}

} // namespace Starfish
