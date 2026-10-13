/*
 * mulle-quickjs: host half of the Objective-C message-send syntax.
 *
 * The parser desugars
 *
 *     [recv a:x b:y]   ->   recv.__mulle_objc_send( "a:", x, "b:", y)
 *
 * i.e. selector fragments interleaved with their arguments in source order,
 * each fragment carrying its own colon. The receiver arrives as this_val and
 * the fragments are the arguments at even indices, so joining the fragments
 * reproduces the selector ("a:" + "b:" == "a:b:").
 *
 * This function assembles that selector and then defers to the context's send
 * hook (JS_SetObjCSendFunc), which is where a real implementation calls
 * mulle_objc_methodid_from_string() and mulle_objc_object_call(). That split is
 * deliberate: resolving a selector needs the Objective-C runtime, and this
 * engine has no dependency on it. With no hook installed the selector string
 * is returned, which is what makes the syntax exercisable on its own -- mqjs
 * and example both link the standard library, which refers to js_objc_send().
 *
 * This runs on every interpreted message send, so it is kept cheap: the
 * selector goes into a stack buffer and only falls back to the heap for the
 * rare long one, and when a hook is installed no JavaScript string is built at
 * all -- the hook receives the assembled C string directly.
 *
 * Defined static in a header on purpose: the standard library is generated
 * once per program (example_stdlib.c defines CONFIG_CLASS_EXAMPLE and
 * includes mqjs_stdlib.c), so every program that links it needs its own copy
 * rather than a shared one in the library.
 *
 * The include list is complete: this header is installed (see the
 * mulle-quickjs craftinfo) and included by generated standard libraries, so it
 * cannot rely on the includer having pulled in mquickjs.h and the libc string/
 * allocation declarations first.
 */
#ifndef mulle_objc_send_h__
#define mulle_objc_send_h__

#include <stdlib.h>
#include <string.h>

#include "mquickjs.h"

static JSValue js_objc_send(JSContext *ctx, JSValue *this_val, int argc,
                            JSValue *argv)
{
    JSCStringBuf   buf;
    JSObjCSendFunc func;
    JSValue        rval;
    char           stack_buf[256];
    char           *sel, *q;
    const char     *str;
    void           *opaque;
    size_t         len, size;
    int            i;

    /* Selectors are short, so size up first and only reach for the heap when
       one does not fit: the common send must not allocate. */
    size = 0;
    for (i = 0; i < argc; i += 2)
    {
        str = JS_ToCStringLen(ctx, &len, argv[i], &buf);
        if (!str)
            return JS_EXCEPTION;
        size += len;
    }

    sel = stack_buf;
    if (size + 1 > sizeof(stack_buf))
    {
        sel = malloc(size + 1);
        if (!sel)
            return JS_ThrowOutOfMemory(ctx);
    }

    q = sel;
    for (i = 0; i < argc; i += 2)
    {
        str = JS_ToCStringLen(ctx, &len, argv[i], &buf);
        if (!str)
        {
            if (sel != stack_buf)
                free(sel);
            return JS_EXCEPTION;
        }
        /* copy immediately: JSCStringBuf is tiny, so a longer fragment points
           into the JS string, which the compacting GC may move */
        memcpy(q, str, len);
        q += len;
    }
    *q = '\0';

    func = JS_GetObjCSendFunc(ctx, &opaque);
    if (func)
        rval = (*func)(ctx, this_val, sel, argc, argv, opaque);
    else
        /* no runtime attached: hand the selector back so it stays observable */
        rval = JS_NewStringLen(ctx, sel, size);

    if (sel != stack_buf)
        free(sel);
    return rval;
}

#endif /* mulle_objc_send_h__ */
