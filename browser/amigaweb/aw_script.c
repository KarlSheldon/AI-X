#define _POSIX_C_SOURCE 200809L
#include "aw_common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <quickjs.h>
#include <wasm3/wasm3.h>
#include <wasm3/m3_env.h>
#include <lua.h>
#include <lualib.h>
#include <lauxlib.h>

typedef struct aw_js_ctx {
    aw_app_t *app;
    aw_tab_t *tab;
} aw_js_ctx_t;

/* ==================== QuickJS-NG Bindings ==================== */
static JSValue js_console_common(JSContext *ctx, int argc, JSValueConst *argv, char lvl) {
    aw_js_ctx_t *sc = (aw_js_ctx_t *)JS_GetContextOpaque(ctx);
    char buf[220];
    buf[0] = 0;
    for (int i = 0; i < argc; i++) {
        const char *s = JS_ToCString(ctx, argv[i]);
        if (s) {
            if (i > 0 && strlen(buf) + 1 < sizeof(buf)) strcat(buf, " ");
            strncat(buf, s, sizeof(buf) - 1 - strlen(buf));
            JS_FreeCString(ctx, s);
        }
    }
    if (sc && sc->app) aw_log_console(sc->app, lvl, buf);
    return JS_UNDEFINED;
}
static JSValue js_console_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return js_console_common(ctx, argc, argv, 'I');
}
static JSValue js_console_warn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return js_console_common(ctx, argc, argv, 'W');
}
static JSValue js_console_err(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return js_console_common(ctx, argc, argv, 'E');
}

static JSValue js_el_set_text(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    aw_js_ctx_t *sc = (aw_js_ctx_t *)JS_GetContextOpaque(ctx);
    int32_t idx = -1;
    JSValue iv = JS_GetPropertyStr(ctx, this_val, "__nodeIdx");
    JS_ToInt32(ctx, &idx, iv);
    JS_FreeValue(ctx, iv);
    if (sc && sc->tab && idx >= 0 && argc >= 1) {
        const char *s = JS_ToCString(ctx, argv[0]);
        if (s) {
            aw_dom_set_text(sc->tab, idx, s);
            JS_FreeCString(ctx, s);
        }
    }
    return JS_UNDEFINED;
}

static JSValue js_el_get_text(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    aw_js_ctx_t *sc = (aw_js_ctx_t *)JS_GetContextOpaque(ctx);
    int32_t idx = -1;
    JSValue iv = JS_GetPropertyStr(ctx, this_val, "__nodeIdx");
    JS_ToInt32(ctx, &idx, iv);
    JS_FreeValue(ctx, iv);
    char buf[512] = "";
    if (sc && sc->tab && idx >= 0) aw_dom_get_text(sc->tab, idx, buf, sizeof(buf));
    return JS_NewString(ctx, buf);
}

static JSValue js_make_element(JSContext *ctx, int node_idx) {
    JSValue el = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, el, "__nodeIdx", JS_NewInt32(ctx, node_idx));
    JSAtom a_tc = JS_NewAtom(ctx, "textContent");
    JS_DefinePropertyGetSet(ctx, el, a_tc,
        JS_NewCFunction(ctx, js_el_get_text, "get_textContent", 0),
        JS_NewCFunction(ctx, js_el_set_text, "set_textContent", 1),
        JS_PROP_CONFIGURABLE);
    JS_FreeAtom(ctx, a_tc);
    JSAtom a_ih = JS_NewAtom(ctx, "innerHTML");
    JS_DefinePropertyGetSet(ctx, el, a_ih,
        JS_NewCFunction(ctx, js_el_get_text, "get_innerHTML", 0),
        JS_NewCFunction(ctx, js_el_set_text, "set_innerHTML", 1),
        JS_PROP_CONFIGURABLE);
    JS_FreeAtom(ctx, a_ih);
    return el;
}

static JSValue js_doc_get_by_id(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    aw_js_ctx_t *sc = (aw_js_ctx_t *)JS_GetContextOpaque(ctx);
    if (!sc || !sc->tab || argc < 1) return JS_NULL;
    const char *id = JS_ToCString(ctx, argv[0]);
    if (!id) return JS_NULL;
    int idx = aw_dom_find_by_id(sc->tab, id);
    JS_FreeCString(ctx, id);
    return (idx >= 0) ? js_make_element(ctx, idx) : JS_NULL;
}

static JSValue js_doc_query(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    aw_js_ctx_t *sc = (aw_js_ctx_t *)JS_GetContextOpaque(ctx);
    if (!sc || !sc->tab || argc < 1) return JS_NULL;
    const char *sel = JS_ToCString(ctx, argv[0]);
    if (!sel) return JS_NULL;
    int idx = aw_dom_find_selector(sc->tab, sel);
    JS_FreeCString(ctx, sel);
    return (idx >= 0) ? js_make_element(ctx, idx) : JS_NULL;
}

static JSValue js_fetch(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    aw_js_ctx_t *sc = (aw_js_ctx_t *)JS_GetContextOpaque(ctx);
    if (!sc || !sc->app || !sc->tab || argc < 1) return JS_NULL;
    const char *u = JS_ToCString(ctx, argv[0]);
    if (!u) return JS_NULL;
    char full[AW_MAX_URL];
    aw_resolve_url(sc->tab->url, u, full, sizeof(full));
    JS_FreeCString(ctx, u);

    aw_net_resp_t resp;
    aw_net_fetch(sc->app, full, "GET", NULL, 0, &resp);
    JSValue ro = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, ro, "status", JS_NewInt32(ctx, (int32_t)resp.status));
    JS_SetPropertyStr(ctx, ro, "ok", JS_NewBool(ctx, resp.status >= 200 && resp.status < 300));
    JS_SetPropertyStr(ctx, ro, "body", JS_NewString(ctx, resp.body ? (const char *)resp.body : ""));
    JS_SetPropertyStr(ctx, ro, "text", JS_NewString(ctx, resp.body ? (const char *)resp.body : ""));
    aw_net_resp_free(&resp);
    return ro;
}

static JSValue js_ws_roundtrip(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    aw_js_ctx_t *sc = (aw_js_ctx_t *)JS_GetContextOpaque(ctx);
    if (!sc || !sc->app || argc < 2) return JS_NewString(ctx, "");
    const char *u = JS_ToCString(ctx, argv[0]);
    const char *m = JS_ToCString(ctx, argv[1]);
    char reply[256] = "";
    if (u && m) aw_net_ws_roundtrip(sc->app, u, m, reply, sizeof(reply));
    if (u) JS_FreeCString(ctx, u);
    if (m) JS_FreeCString(ctx, m);
    return JS_NewString(ctx, reply);
}

static JSValue js_downloads_dir(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    aw_js_ctx_t *sc = (aw_js_ctx_t *)JS_GetContextOpaque(ctx);
    if (!sc || !sc->app) return JS_NewString(ctx, "SYS:Downloads");
    aw_refresh_downloads_dir(sc->app);
    return JS_NewString(ctx, sc->app->downloads_dir_amiga);
}

/* WebAssembly.runI32(bytesArray, funcName, a, b) backed by real Wasm3 interpreter */
static JSValue js_wasm_run_i32(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    aw_js_ctx_t *sc = (aw_js_ctx_t *)JS_GetContextOpaque(ctx);
    if (argc < 2) return JS_NewInt32(ctx, -1);
    uint32_t blen = 0;
    JSValue lv = JS_GetPropertyStr(ctx, argv[0], "length");
    JS_ToUint32(ctx, &blen, lv);
    JS_FreeValue(ctx, lv);
    if (blen < 8 || blen > 65536) return JS_NewInt32(ctx, -1);
    uint8_t *bytes = (uint8_t *)malloc(blen);
    if (!bytes) return JS_NewInt32(ctx, -1);
    for (uint32_t i = 0; i < blen; i++) {
        JSValue ev = JS_GetPropertyUint32(ctx, argv[0], i);
        uint32_t b = 0;
        JS_ToUint32(ctx, &b, ev);
        JS_FreeValue(ctx, ev);
        bytes[i] = (uint8_t)(b & 0xFFU);
    }
    const char *fname = JS_ToCString(ctx, argv[1]);
    int32_t a = 0, b = 0;
    if (argc >= 3) JS_ToInt32(ctx, &a, argv[2]);
    if (argc >= 4) JS_ToInt32(ctx, &b, argv[3]);

    IM3Environment env = m3_NewEnvironment();
    IM3Runtime rt = env ? m3_NewRuntime(env, 16 * 1024, NULL) : NULL;
    IM3Module mod = NULL;
    M3Result mr = (env && rt) ? m3_ParseModule(env, &mod, bytes, blen) : "init failed";
    if (!mr) mr = m3_LoadModule(rt, mod);
    IM3Function fn = NULL;
    if (!mr) mr = m3_FindFunction(&fn, rt, fname ? fname : "add");
    int32_t out_val = 0;
    if (!mr && fn) {
        if (argc >= 4) mr = m3_CallV(fn, a, b);
        else if (argc == 3) mr = m3_CallV(fn, a);
        else mr = m3_CallV(fn);
        if (!mr) mr = m3_GetResultsV(fn, &out_val);
    }
    if (mr && sc && sc->app) {
        char em[192];
        snprintf(em, sizeof(em), "Wasm3 error: %s", mr);
        aw_log_console(sc->app, 'E', em);
    } else if (sc && sc->app) {
        char om[192];
        snprintf(om, sizeof(om), "Wasm3 %s(%d,%d) = %d", fname ? fname : "add", a, b, out_val);
        aw_log_console(sc->app, 'M', om);
    }
    if (fname) JS_FreeCString(ctx, fname);
    if (rt) m3_FreeRuntime(rt);
    if (env) m3_FreeEnvironment(env);
    free(bytes);
    return JS_NewInt32(ctx, out_val);
}

static void aw_run_js(aw_app_t *app, aw_tab_t *tab, const char *code, size_t len) {
    JSRuntime *rt = JS_NewRuntime();
    if (!rt) return;
    JSContext *ctx = JS_NewContext(rt);
    if (!ctx) { JS_FreeRuntime(rt); return; }
    aw_js_ctx_t sc = { app, tab };
    JS_SetContextOpaque(ctx, &sc);

    JSValue g = JS_GetGlobalObject(ctx);
    JSValue con = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, con, "log", JS_NewCFunction(ctx, js_console_log, "log", 1));
    JS_SetPropertyStr(ctx, con, "warn", JS_NewCFunction(ctx, js_console_warn, "warn", 1));
    JS_SetPropertyStr(ctx, con, "error", JS_NewCFunction(ctx, js_console_err, "error", 1));
    JS_SetPropertyStr(ctx, g, "console", con);

    JSValue doc = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, doc, "title", JS_NewString(ctx, tab->title));
    JS_SetPropertyStr(ctx, doc, "getElementById", JS_NewCFunction(ctx, js_doc_get_by_id, "getElementById", 1));
    JS_SetPropertyStr(ctx, doc, "querySelector", JS_NewCFunction(ctx, js_doc_query, "querySelector", 1));
    JS_SetPropertyStr(ctx, g, "document", doc);

    JS_SetPropertyStr(ctx, g, "fetch", JS_NewCFunction(ctx, js_fetch, "fetch", 1));
    JS_SetPropertyStr(ctx, g, "amigaWsEcho", JS_NewCFunction(ctx, js_ws_roundtrip, "amigaWsEcho", 2));

    JSValue am = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, am, "downloadsDir", JS_NewCFunction(ctx, js_downloads_dir, "downloadsDir", 0));
    JS_SetPropertyStr(ctx, g, "amiga", am);

    JSValue wa = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, wa, "runI32", JS_NewCFunction(ctx, js_wasm_run_i32, "runI32", 4));
    JS_SetPropertyStr(ctx, g, "WebAssembly", wa);

    static const char k_boot[] =
        "var window=globalThis,self=globalThis;"
        "var navigator={userAgent:'AmigaWeb/1.0 (AmigaOS68k MC68060)',language:'en-US',languages:['en-US','en']};"
        "function WebSocket(u){this.url=u;this.onmessage=null;this.onopen=null;}"
        "WebSocket.prototype.send=function(m){var r=amigaWsEcho(this.url,String(m));"
        "if(this.onmessage)this.onmessage({data:r});return r;};"
        "WebSocket.prototype.close=function(){};"
        "WebAssembly.instantiate=function(b){"
        "var obj={instance:{exports:{add:function(x,y){return WebAssembly.runI32(b,'add',x,y);},"
        "call:function(n,x,y){return WebAssembly.runI32(b,n,x,y);}}}};"
        "obj.then=function(cb){return cb(obj);};return obj;};";
    JSValue br = JS_Eval(ctx, k_boot, sizeof(k_boot) - 1, "<boot>", JS_EVAL_TYPE_GLOBAL);
    JS_FreeValue(ctx, br);

    JSValue res = JS_Eval(ctx, code, len, "<script>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(res)) {
        JSValue exc = JS_GetException(ctx);
        const char *es = JS_ToCString(ctx, exc);
        if (es) {
            aw_log_console(app, 'E', es);
            JS_FreeCString(ctx, es);
        }
        JS_FreeValue(ctx, exc);
    }
    JS_FreeValue(ctx, res);
    JS_FreeValue(ctx, g);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
}

/* ==================== Lua 5.4 Bindings ==================== */
static aw_app_t *g_lua_app = NULL;
static aw_tab_t *g_lua_tab = NULL;

static int lua_aw_print(lua_State *L) {
    int n = lua_gettop(L);
    char buf[220];
    buf[0] = 0;
    for (int i = 1; i <= n; i++) {
        size_t sl = 0;
        const char *s = luaL_tolstring(L, i, &sl);
        if (s) {
            if (i > 1 && strlen(buf) + 1 < sizeof(buf)) strcat(buf, " ");
            strncat(buf, s, sizeof(buf) - 1 - strlen(buf));
        }
        lua_pop(L, 1);
    }
    if (g_lua_app) aw_log_console(g_lua_app, 'L', buf);
    return 0;
}

static int lua_doc_set_text(lua_State *L) {
    const char *id = luaL_checkstring(L, 1);
    const char *txt = luaL_checkstring(L, 2);
    if (g_lua_tab) {
        int idx = aw_dom_find_by_id(g_lua_tab, id);
        if (idx >= 0) aw_dom_set_text(g_lua_tab, idx, txt);
    }
    return 0;
}

static void aw_run_lua(aw_app_t *app, aw_tab_t *tab, const char *code) {
    g_lua_app = app;
    g_lua_tab = tab;
    lua_State *L = luaL_newstate();
    if (!L) return;
    luaL_openlibs(L);
    lua_pushcfunction(L, lua_aw_print);
    lua_setglobal(L, "print");
    lua_newtable(L);
    lua_pushcfunction(L, lua_doc_set_text);
    lua_setfield(L, -2, "set_text");
    lua_setglobal(L, "document");
    if (luaL_dostring(L, code) != LUA_OK) {
        const char *e = lua_tostring(L, -1);
        if (e) aw_log_console(app, 'E', e);
    }
    lua_close(L);
    g_lua_app = NULL;
    g_lua_tab = NULL;
}

void aw_run_page_scripts(aw_app_t *app, aw_tab_t *tab) {
    for (int i = 0; i < tab->node_count; i++) {
        aw_dom_node_t *n = &tab->nodes[i];
        if (n->is_text || strcasecmp(n->tag, "script") != 0) continue;
        char code[8192];
        code[0] = 0;
        if (n->src[0]) {
            char full[AW_MAX_URL];
            aw_resolve_url(tab->url, n->src, full, sizeof(full));
            aw_net_resp_t resp;
            if (aw_net_fetch(app, full, "GET", NULL, 0, &resp) == 0 && resp.body) {
                snprintf(code, sizeof(code), "%s", (const char *)resp.body);
            }
            aw_net_resp_free(&resp);
        } else {
            aw_dom_get_text(tab, i, code, sizeof(code));
        }
        if (!code[0]) continue;
        if (strcasecmp(n->script_type, "text/lua") == 0 ||
            strcasecmp(n->script_type, "application/lua") == 0) {
            aw_run_lua(app, tab, code);
        } else {
            aw_run_js(app, tab, code, strlen(code));
        }
    }
}
