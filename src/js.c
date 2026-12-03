/* TenketsuJS 0.1 — small JavaScript interpreter (integers only) + JS Console app.
 * Freestanding; included into the kernel. Prefixes: js_ / jsc_
 */

/* ================================================================== arena / helpers */
static char js_err[128];
static void (*js_out)(const char *s);
static char *js_heap;
static uint32_t js_heap_used, js_heap_cap;
static int js_depth, js_line, js_repl_print;
static uint32_t js_rng;

static void js_err_set(int line, const char *msg) {
    char b[16]; int j;
    js_err[0] = 0;
    scat(js_err, "line ");
    if (line < 1) line = 1;
    num_str((uint32_t)line, b);
    scat(js_err, b);
    scat(js_err, ": ");
    j = (int)kstrlen(js_err);
    while (msg && *msg && j < 126) js_err[j++] = *msg++;
    js_err[j] = 0;
}

static uint32_t js_mut, js_fnmade;          /* bumped on every write / function creation (for frame reclaim) */
static void *js_alloc(uint32_t n) {
    uint32_t a;
    if (!js_heap) {
        js_heap = (char *)kmalloc(8u * 1024u * 1024u);
        js_heap_cap = 8u * 1024u * 1024u;
        js_heap_used = 0;
    }
    if (!js_heap) return 0;
    a = (js_heap_used + 3u) & ~3u;
    if (a + n > js_heap_cap) return 0;
    js_heap_used = a + n;
    return js_heap + a;
}

static char *js_strdup(const char *s) {
    int n = (int)kstrlen(s); char *d = (char *)js_alloc((uint32_t)n + 1u); int i;
    if (!d) return 0;
    for (i = 0; i <= n; i++) d[i] = s[i];
    return d;
}

static char *js_strndup(const char *s, int n) {
    char *d = (char *)js_alloc((uint32_t)n + 1u); int i;
    if (!d) return 0;
    for (i = 0; i < n; i++) d[i] = s[i];
    d[n] = 0;
    return d;
}

static int js_streq(const char *a, const char *b) {
    if (!a || !b) return a == b;
    return kstreq(a, b);
}

static int js_atoi(const char *s) {
    int v = 0, neg = 0;
    if (!s) return 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return neg ? -v : v;
}

static void js_itoa(int n, char *out) {
    char b[16]; int i = 0, neg = 0;
    if (n < 0) { neg = 1; n = -n; }
    if (n == 0) { out[0] = '0'; out[1] = 0; return; }
    while (n && i < 15) { b[i++] = (char)('0' + (n % 10)); n /= 10; }
    if (neg) b[i++] = '-';
    while (i) *out++ = b[--i];
    *out = 0;
}

/* ================================================================== values */
enum {
    JV_UNDEF = 0, JV_NULL, JV_BOOL, JV_NUM, JV_STR, JV_ARR, JV_OBJ, JV_FUNC, JV_NATIVE
};

enum {
    JN_LOG = 1, JN_WRITE, JN_ALERT, JN_FLOOR, JN_ABS, JN_MIN, JN_MAX, JN_RANDOM,
    JN_PARSEINT, JN_STRING, JN_NUMBER,
    JN_PUSH, JN_POP, JN_JOIN, JN_AINDEXOF, JN_MAP, JN_FILTER, JN_FOREACH,
    JN_TOUPPER, JN_TOLOWER, JN_SINDEXOF, JN_SLICE, JN_SPLIT, JN_CHARAT
};

typedef struct JsObj JsObj;
typedef struct JsArr JsArr;
typedef struct JsFunc JsFunc;
typedef struct JsEnv JsEnv;
typedef struct JsNode JsNode;

typedef struct {
    int t;
    int n;          /* bool/num/native-id */
    char *s;        /* string */
    JsArr *a;
    JsObj *o;
    JsFunc *f;
} JsVal;

struct JsArr {
    JsVal *v;
    int n, cap;
};

struct JsObj {
    char **k;
    JsVal *v;
    int n, cap;
};

struct JsFunc {
    char **params;
    int nparams;
    JsNode *body;       /* block or expression */
    int expr_body;      /* arrow expression body */
    JsEnv *closure;
    char *name;
};

struct JsEnv {
    char **k;
    JsVal *v;
    int *mut;           /* 0 const, 1 let/var */
    int n, cap;
    JsEnv *parent;
};

static JsVal js_undef(void) { JsVal v; v.t = JV_UNDEF; v.n = 0; v.s = 0; v.a = 0; v.o = 0; v.f = 0; return v; }
static JsVal js_nullv(void) { JsVal v = js_undef(); v.t = JV_NULL; return v; }
static JsVal js_bool(int b) { JsVal v = js_undef(); v.t = JV_BOOL; v.n = b ? 1 : 0; return v; }
static JsVal js_num(int n) { JsVal v = js_undef(); v.t = JV_NUM; v.n = n; return v; }
static JsVal js_str(char *s) { JsVal v = js_undef(); v.t = JV_STR; v.s = s ? s : js_strdup(""); return v; }
static JsVal js_native(int id) { JsVal v = js_undef(); v.t = JV_NATIVE; v.n = id; return v; }

static JsArr *js_arr_new(void) {
    JsArr *a = (JsArr *)js_alloc(sizeof(JsArr));
    if (!a) return 0;
    a->n = 0; a->cap = 0; a->v = 0;
    return a;
}

static int js_arr_push(JsArr *a, JsVal v) {
    if (!a) return 0;
    js_mut++;
    if (a->n >= a->cap) {
        int nc = a->cap ? a->cap * 2 : 4;
        JsVal *nv = (JsVal *)js_alloc((uint32_t)nc * (uint32_t)sizeof(JsVal));
        int i;
        if (!nv) return 0;
        for (i = 0; i < a->n; i++) nv[i] = a->v[i];
        a->v = nv; a->cap = nc;
    }
    a->v[a->n++] = v;
    return 1;
}

static JsObj *js_obj_new(void) {
    JsObj *o = (JsObj *)js_alloc(sizeof(JsObj));
    if (!o) return 0;
    o->n = 0; o->cap = 0; o->k = 0; o->v = 0;
    return o;
}

static int js_obj_set(JsObj *o, const char *k, JsVal v) {
    int i;
    if (!o || !k) return 0;
    js_mut++;
    for (i = 0; i < o->n; i++) if (js_streq(o->k[i], k)) { o->v[i] = v; return 1; }
    if (o->n >= o->cap) {
        int nc = o->cap ? o->cap * 2 : 4;
        char **nk = (char **)js_alloc((uint32_t)nc * (uint32_t)sizeof(char *));
        JsVal *nv = (JsVal *)js_alloc((uint32_t)nc * (uint32_t)sizeof(JsVal));
        int j;
        if (!nk || !nv) return 0;
        for (j = 0; j < o->n; j++) { nk[j] = o->k[j]; nv[j] = o->v[j]; }
        o->k = nk; o->v = nv; o->cap = nc;
    }
    o->k[o->n] = js_strdup(k);
    o->v[o->n] = v;
    o->n++;
    return 1;
}

static int js_obj_get(JsObj *o, const char *k, JsVal *out) {
    int i;
    if (!o || !k) return 0;
    for (i = 0; i < o->n; i++) if (js_streq(o->k[i], k)) { *out = o->v[i]; return 1; }
    return 0;
}

static JsEnv *js_env_new(JsEnv *parent) {
    JsEnv *e = (JsEnv *)js_alloc(sizeof(JsEnv));
    if (!e) return 0;
    e->k = 0; e->v = 0; e->mut = 0; e->n = 0; e->cap = 0; e->parent = parent;
    return e;
}

static int js_env_def(JsEnv *e, const char *k, JsVal v, int mut) {
    int i;
    if (!e || !k) return 0;
    js_mut++;
    for (i = 0; i < e->n; i++) if (js_streq(e->k[i], k)) { e->v[i] = v; e->mut[i] = mut; return 1; }
    if (e->n >= e->cap) {
        int nc = e->cap ? e->cap * 2 : 8;
        char **nk = (char **)js_alloc((uint32_t)nc * (uint32_t)sizeof(char *));
        JsVal *nv = (JsVal *)js_alloc((uint32_t)nc * (uint32_t)sizeof(JsVal));
        int *nm = (int *)js_alloc((uint32_t)nc * (uint32_t)sizeof(int));
        int j;
        if (!nk || !nv || !nm) return 0;
        for (j = 0; j < e->n; j++) { nk[j] = e->k[j]; nv[j] = e->v[j]; nm[j] = e->mut[j]; }
        e->k = nk; e->v = nv; e->mut = nm; e->cap = nc;
    }
    e->k[e->n] = js_strdup(k);
    e->v[e->n] = v;
    e->mut[e->n] = mut;
    e->n++;
    return 1;
}

static int js_env_get(JsEnv *e, const char *k, JsVal *out) {
    while (e) {
        int i;
        for (i = 0; i < e->n; i++) if (js_streq(e->k[i], k)) { *out = e->v[i]; return 1; }
        e = e->parent;
    }
    return 0;
}

static int js_env_set(JsEnv *e, const char *k, JsVal v) {
    JsEnv *c = e; js_mut++;
    while (c) {
        int i;
        for (i = 0; i < c->n; i++) if (js_streq(c->k[i], k)) {
            if (!c->mut[i]) return -1; /* const */
            c->v[i] = v; return 1;
        }
        c = c->parent;
    }
    return 0;
}

static int js_truthy(JsVal v) {
    if (v.t == JV_UNDEF || v.t == JV_NULL) return 0;
    if (v.t == JV_BOOL || v.t == JV_NUM) return v.n != 0;
    if (v.t == JV_STR) return v.s && v.s[0];
    return 1;
}

static int js_to_num(JsVal v) {
    if (v.t == JV_NUM || v.t == JV_BOOL) return v.n;
    if (v.t == JV_STR) return js_atoi(v.s);
    if (v.t == JV_NULL) return 0;
    return 0;
}

static char *js_to_str_alloc(JsVal v); /* fwd */

static void js_val_print_into(JsVal v, char *buf, int cap, int depth);

static char *js_to_str_alloc(JsVal v) {
    char tmp[512];
    js_val_print_into(v, tmp, 512, 0);
    return js_strdup(tmp);
}

static void js_val_print_into(JsVal v, char *buf, int cap, int depth) {
    buf[0] = 0;
    if (depth > 4) { scpy(buf, "...", cap); return; }
    if (v.t == JV_UNDEF) { scpy(buf, "undefined", cap); return; }
    if (v.t == JV_NULL) { scpy(buf, "null", cap); return; }
    if (v.t == JV_BOOL) { scpy(buf, v.n ? "true" : "false", cap); return; }
    if (v.t == JV_NUM) { js_itoa(v.n, buf); return; }
    if (v.t == JV_STR) { scpy(buf, v.s ? v.s : "", cap); return; }
    if (v.t == JV_FUNC || v.t == JV_NATIVE) { scpy(buf, "[function]", cap); return; }
    if (v.t == JV_ARR) {
        int i;
        scat(buf, "[");
        for (i = 0; v.a && i < v.a->n; i++) {
            char part[128];
            if (i) scat(buf, ", ");
            js_val_print_into(v.a->v[i], part, 128, depth + 1);
            if ((int)kstrlen(buf) + (int)kstrlen(part) < cap - 2) scat(buf, part);
        }
        scat(buf, "]");
        return;
    }
    if (v.t == JV_OBJ) {
        int i;
        scat(buf, "{");
        for (i = 0; v.o && i < v.o->n; i++) {
            char part[128];
            if (i) scat(buf, ", ");
            if ((int)kstrlen(buf) + (int)kstrlen(v.o->k[i]) < cap - 4) {
                scat(buf, v.o->k[i]); scat(buf, ": ");
            }
            js_val_print_into(v.o->v[i], part, 128, depth + 1);
            if ((int)kstrlen(buf) + (int)kstrlen(part) < cap - 2) scat(buf, part);
        }
        scat(buf, "}");
        return;
    }
}

static void js_emit(const char *s) { if (js_out && s) js_out(s); }

static void js_emit_val(JsVal v) {
    char b[512];
    js_val_print_into(v, b, 512, 0);
    js_emit(b);
}

/* ================================================================== AST */
enum {
    N_NUM=1, N_STR, N_BOOL, N_NULL, N_UNDEF, N_IDENT, N_THIS,
    N_UNARY, N_BINARY, N_ASSIGN, N_UPDATE, N_TERNARY,
    N_MEMBER, N_INDEX, N_CALL, N_ARRAY, N_OBJECT, N_PROP,
    N_VAR, N_BLOCK, N_IF, N_WHILE, N_FOR, N_FOROF,
    N_BREAK, N_CONTINUE, N_RETURN, N_FUNC, N_ARROW,
    N_EXPRSTMT, N_PROGRAM, N_TEMPLATE
};

struct JsNode {
    int kind, line, op;
    JsVal lit;
    char *name;
    JsNode *a, *b, *c, *d;
    JsNode **list;
    int nlist;
    char **keys;
    int expr_body;
};

static JsNode *js_node(int kind, int line) {
    JsNode *n = (JsNode *)js_alloc(sizeof(JsNode));
    if (!n) return 0;
    n->kind = kind; n->line = line; n->op = 0; n->lit = js_undef();
    n->name = 0; n->a = n->b = n->c = n->d = 0; n->list = 0; n->nlist = 0; n->keys = 0; n->expr_body = 0;
    return n;
}

static int js_list_push(JsNode ***list, int *n, JsNode *x) {
    JsNode **nl; int i, nc;
    if (!x) return 0;
    nc = (*n) + 1;
    nl = (JsNode **)js_alloc((uint32_t)nc * (uint32_t)sizeof(JsNode *));
    if (!nl) return 0;
    for (i = 0; i < *n; i++) nl[i] = (*list)[i];
    nl[*n] = x;
    *list = nl; (*n)++;
    return 1;
}

/* ================================================================== tokenizer */
enum {
    T_EOF=0, T_NUM, T_STR, T_IDENT, T_TRUE, T_FALSE, T_NULL, T_UNDEF,
    T_VAR, T_LET, T_CONST, T_IF, T_ELSE, T_WHILE, T_FOR, T_OF,
    T_FUNCTION, T_RETURN, T_BREAK, T_CONTINUE, T_TYPEOF,
    T_PLUS, T_MINUS, T_STAR, T_SLASH, T_PERCENT,
    T_EQ, T_NE, T_SEQ, T_SNE, T_LT, T_GT, T_LE, T_GE,
    T_AND, T_OR, T_NOT,
    T_ASSIGN, T_PLUSEQ, T_MINUSEQ, T_STAREQ, T_SLASHEQ,
    T_INC, T_DEC, T_Q, T_COLON, T_COMMA, T_SEMI, T_DOT,
    T_LPAREN, T_RPAREN, T_LBRACE, T_RBRACE, T_LBRACK, T_RBRACK,
    T_ARROW, T_TEMPLATE
};

static const char *js_src;
static int js_src_n, js_pos, js_tok, js_tok_line;
static char js_tok_s[256];
static int js_tok_num;

static int js_kw(const char *s) {
    if (kstreq(s, "var")) return T_VAR;
    if (kstreq(s, "let")) return T_LET;
    if (kstreq(s, "const")) return T_CONST;
    if (kstreq(s, "if")) return T_IF;
    if (kstreq(s, "else")) return T_ELSE;
    if (kstreq(s, "while")) return T_WHILE;
    if (kstreq(s, "for")) return T_FOR;
    if (kstreq(s, "of")) return T_OF;
    if (kstreq(s, "function")) return T_FUNCTION;
    if (kstreq(s, "return")) return T_RETURN;
    if (kstreq(s, "break")) return T_BREAK;
    if (kstreq(s, "continue")) return T_CONTINUE;
    if (kstreq(s, "typeof")) return T_TYPEOF;
    if (kstreq(s, "true")) return T_TRUE;
    if (kstreq(s, "false")) return T_FALSE;
    if (kstreq(s, "null")) return T_NULL;
    if (kstreq(s, "undefined")) return T_UNDEF;
    return T_IDENT;
}

static void js_skip_ws(void) {
    for (;;) {
        while (js_pos < js_src_n) {
            char c = js_src[js_pos];
            if (c == ' ' || c == '\t' || c == '\r') { js_pos++; continue; }
            if (c == '\n') { js_line++; js_pos++; continue; }
            break;
        }
        if (js_pos + 1 < js_src_n && js_src[js_pos] == '/' && js_src[js_pos + 1] == '/') {
            js_pos += 2;
            while (js_pos < js_src_n && js_src[js_pos] != '\n') js_pos++;
            continue;
        }
        if (js_pos + 1 < js_src_n && js_src[js_pos] == '/' && js_src[js_pos + 1] == '*') {
            js_pos += 2;
            while (js_pos + 1 < js_src_n && !(js_src[js_pos] == '*' && js_src[js_pos + 1] == '/')) {
                if (js_src[js_pos] == '\n') js_line++;
                js_pos++;
            }
            if (js_pos + 1 < js_src_n) js_pos += 2;
            continue;
        }
        break;
    }
}

static void js_read_string(char q) {
    int o = 0;
    js_pos++;
    while (js_pos < js_src_n && js_src[js_pos] != q) {
        char c = js_src[js_pos++];
        if (c == '\\' && js_pos < js_src_n) {
            char e = js_src[js_pos++];
            if (e == 'n') c = '\n';
            else if (e == 't') c = '\t';
            else if (e == '"' || e == '\'' || e == '\\') c = e;
            else c = e;
        } else if (c == '\n') js_line++;
        if (o < 254) js_tok_s[o++] = c;
    }
    if (js_pos < js_src_n) js_pos++;
    js_tok_s[o] = 0;
    js_tok = T_STR;
}

static void js_next(void) {
    char c;
    js_skip_ws();
    js_tok_line = js_line;
    if (js_pos >= js_src_n) { js_tok = T_EOF; return; }
    c = js_src[js_pos];
    if (c >= '0' && c <= '9') {
        int v = 0;
        while (js_pos < js_src_n && js_src[js_pos] >= '0' && js_src[js_pos] <= '9') {
            v = v * 10 + (js_src[js_pos] - '0');
            js_pos++;
        }
        js_tok_num = v; js_tok = T_NUM; return;
    }
    if (c == '"' || c == '\'') { js_read_string(c); return; }
    if (c == '`') {
        /* template: raw until `, store with ${ markers kept for parser via T_TEMPLATE string of whole */
        int o = 0; js_pos++;
        while (js_pos < js_src_n && js_src[js_pos] != '`') {
            char ch = js_src[js_pos++];
            if (ch == '\\' && js_pos < js_src_n) {
                char e = js_src[js_pos++];
                if (e == 'n') ch = '\n'; else if (e == 't') ch = '\t'; else ch = e;
            } else if (ch == '\n') js_line++;
            if (o < 254) js_tok_s[o++] = ch;
        }
        if (js_pos < js_src_n) js_pos++;
        js_tok_s[o] = 0; js_tok = T_TEMPLATE; return;
    }
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$') {
        int o = 0;
        while (js_pos < js_src_n) {
            char ch = js_src[js_pos];
            if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '$') {
                if (o < 254) js_tok_s[o++] = ch;
                js_pos++;
            } else break;
        }
        js_tok_s[o] = 0;
        js_tok = js_kw(js_tok_s);
        return;
    }
    js_pos++;
    if (c == '=' && js_pos < js_src_n && js_src[js_pos] == '>') { js_pos++; js_tok = T_ARROW; return; }
    if (c == '=' && js_pos < js_src_n && js_src[js_pos] == '=') {
        js_pos++;
        if (js_pos < js_src_n && js_src[js_pos] == '=') { js_pos++; js_tok = T_SEQ; } else js_tok = T_EQ;
        return;
    }
    if (c == '!' && js_pos < js_src_n && js_src[js_pos] == '=') {
        js_pos++;
        if (js_pos < js_src_n && js_src[js_pos] == '=') { js_pos++; js_tok = T_SNE; } else js_tok = T_NE;
        return;
    }
    if (c == '<' && js_pos < js_src_n && js_src[js_pos] == '=') { js_pos++; js_tok = T_LE; return; }
    if (c == '>' && js_pos < js_src_n && js_src[js_pos] == '=') { js_pos++; js_tok = T_GE; return; }
    if (c == '&' && js_pos < js_src_n && js_src[js_pos] == '&') { js_pos++; js_tok = T_AND; return; }
    if (c == '|' && js_pos < js_src_n && js_src[js_pos] == '|') { js_pos++; js_tok = T_OR; return; }
    if (c == '+' && js_pos < js_src_n && js_src[js_pos] == '+') { js_pos++; js_tok = T_INC; return; }
    if (c == '-' && js_pos < js_src_n && js_src[js_pos] == '-') { js_pos++; js_tok = T_DEC; return; }
    if (c == '+' && js_pos < js_src_n && js_src[js_pos] == '=') { js_pos++; js_tok = T_PLUSEQ; return; }
    if (c == '-' && js_pos < js_src_n && js_src[js_pos] == '=') { js_pos++; js_tok = T_MINUSEQ; return; }
    if (c == '*' && js_pos < js_src_n && js_src[js_pos] == '=') { js_pos++; js_tok = T_STAREQ; return; }
    if (c == '/' && js_pos < js_src_n && js_src[js_pos] == '=') { js_pos++; js_tok = T_SLASHEQ; return; }
    if (c == '+') { js_tok = T_PLUS; return; }
    if (c == '-') { js_tok = T_MINUS; return; }
    if (c == '*') { js_tok = T_STAR; return; }
    if (c == '/') { js_tok = T_SLASH; return; }
    if (c == '%') { js_tok = T_PERCENT; return; }
    if (c == '<') { js_tok = T_LT; return; }
    if (c == '>') { js_tok = T_GT; return; }
    if (c == '!') { js_tok = T_NOT; return; }
    if (c == '=') { js_tok = T_ASSIGN; return; }
    if (c == '?') { js_tok = T_Q; return; }
    if (c == ':') { js_tok = T_COLON; return; }
    if (c == ',') { js_tok = T_COMMA; return; }
    if (c == ';') { js_tok = T_SEMI; return; }
    if (c == '.') { js_tok = T_DOT; return; }
    if (c == '(') { js_tok = T_LPAREN; return; }
    if (c == ')') { js_tok = T_RPAREN; return; }
    if (c == '{') { js_tok = T_LBRACE; return; }
    if (c == '}') { js_tok = T_RBRACE; return; }
    if (c == '[') { js_tok = T_LBRACK; return; }
    if (c == ']') { js_tok = T_RBRACK; return; }
    js_tok = T_EOF;
    js_err_set(js_tok_line, "unexpected token");
}

static int js_accept(int t) { if (js_tok == t) { js_next(); return 1; } return 0; }
static int js_expect(int t) {
    if (js_tok == t) { js_next(); return 1; }
    if (!js_err[0]) js_err_set(js_tok_line, "unexpected token");
    return 0;
}

/* ================================================================== parser */
static JsNode *js_parse_stmt(void);
static JsNode *js_parse_expr(void);
static JsNode *js_parse_assign(void);
static JsNode *js_parse_block(void);

static JsNode *js_parse_template(const char *raw, int line) {
    /* Build: concat of string parts and ${expr} evaluations as nested + tree */
    JsNode *acc = 0;
    int i = 0, n = (int)kstrlen(raw);
    while (i <= n) {
        int start = i;
        JsNode *part;
        while (i < n) {
            if (raw[i] == '$' && i + 1 < n && raw[i + 1] == '{') break;
            i++;
        }
        part = js_node(N_STR, line);
        if (!part) return 0;
        part->lit = js_str(js_strndup(raw + start, i - start));
        if (!acc) acc = part;
        else {
            JsNode *bin = js_node(N_BINARY, line);
            if (!bin) return 0;
            bin->op = T_PLUS; bin->a = acc; bin->b = part; acc = bin;
        }
        if (i >= n) break;
        i += 2; /* ${ */
        {
            /* parse expression from substring until matching } */
            const char *save_src = js_src; int save_n = js_src_n, save_pos = js_pos, save_line = js_line;
            int save_tok = js_tok, save_tline = js_tok_line, save_tnum = js_tok_num;
            char save_ts[256]; int k; JsNode *ex; int depth = 1, j = i;
            for (k = 0; k < 256; k++) save_ts[k] = js_tok_s[k];
            while (j < n && depth) {
                if (raw[j] == '{') depth++;
                else if (raw[j] == '}') { depth--; if (!depth) break; }
                j++;
            }
            js_src = raw + i; js_src_n = j - i; js_pos = 0; js_line = line;
            js_next();
            ex = js_parse_expr();
            js_src = save_src; js_src_n = save_n; js_pos = save_pos; js_line = save_line;
            js_tok = save_tok; js_tok_line = save_tline; js_tok_num = save_tnum;
            for (k = 0; k < 256; k++) js_tok_s[k] = save_ts[k];
            if (!ex) return 0;
            {
                JsNode *bin = js_node(N_BINARY, line);
                if (!bin) return 0;
                bin->op = T_PLUS; bin->a = acc; bin->b = ex; acc = bin;
            }
            i = j + 1;
        }
    }
    if (!acc) { acc = js_node(N_STR, line); if (acc) acc->lit = js_str(js_strdup("")); }
    return acc;
}

static JsNode *js_parse_params(void) {
    /* returns N_FUNC skeleton with params only in keys/nlist misuse: use keys as param names */
    JsNode *n = js_node(N_FUNC, js_tok_line);
    if (!n) return 0;
    n->keys = 0; n->nlist = 0;
    if (!js_expect(T_LPAREN)) return 0;
    if (js_tok != T_RPAREN) {
        do {
            if (js_tok != T_IDENT) { js_err_set(js_tok_line, "unexpected token"); return 0; }
            {
                char **nk = (char **)js_alloc((uint32_t)(n->nlist + 1) * (uint32_t)sizeof(char *));
                int i;
                if (!nk) return 0;
                for (i = 0; i < n->nlist; i++) nk[i] = n->keys[i];
                nk[n->nlist] = js_strdup(js_tok_s);
                n->keys = nk; n->nlist++;
            }
            js_next();
        } while (js_accept(T_COMMA));
    }
    if (!js_expect(T_RPAREN)) return 0;
    return n;
}

static JsNode *js_parse_primary(void) {
    int line = js_tok_line;
    JsNode *n;
    if (js_tok == T_NUM) {
        n = js_node(N_NUM, line); if (!n) return 0;
        n->lit = js_num(js_tok_num); js_next(); return n;
    }
    if (js_tok == T_STR) {
        n = js_node(N_STR, line); if (!n) return 0;
        n->lit = js_str(js_strdup(js_tok_s)); js_next(); return n;
    }
    if (js_tok == T_TEMPLATE) {
        char tmp[256]; int i; for (i = 0; i < 256; i++) tmp[i] = js_tok_s[i];
        js_next();
        return js_parse_template(tmp, line);
    }
    if (js_tok == T_TRUE) { n = js_node(N_BOOL, line); if (!n) return 0; n->lit = js_bool(1); js_next(); return n; }
    if (js_tok == T_FALSE) { n = js_node(N_BOOL, line); if (!n) return 0; n->lit = js_bool(0); js_next(); return n; }
    if (js_tok == T_NULL) { n = js_node(N_NULL, line); if (!n) return 0; js_next(); return n; }
    if (js_tok == T_UNDEF) { n = js_node(N_UNDEF, line); if (!n) return 0; js_next(); return n; }
    if (js_tok == T_IDENT) {
        n = js_node(N_IDENT, line); if (!n) return 0;
        n->name = js_strdup(js_tok_s); js_next();
        /* arrow: ident => */
        if (js_tok == T_ARROW) {
            JsNode *ar = js_node(N_ARROW, line);
            if (!ar) return 0;
            ar->keys = (char **)js_alloc(sizeof(char *));
            if (!ar->keys) return 0;
            ar->keys[0] = n->name; ar->nlist = 1;
            js_next();
            if (js_tok == T_LBRACE) { ar->a = js_parse_block(); ar->expr_body = 0; }
            else { ar->a = js_parse_assign(); ar->expr_body = 1; }
            return ar;
        }
        return n;
    }
    if (js_accept(T_LPAREN)) {
        /* could be (params) => or (expr) */
        if (js_tok == T_RPAREN) {
            js_next();
            if (js_tok == T_ARROW) {
                JsNode *ar = js_node(N_ARROW, line);
                if (!ar) return 0;
                ar->nlist = 0; js_next();
                if (js_tok == T_LBRACE) { ar->a = js_parse_block(); ar->expr_body = 0; }
                else { ar->a = js_parse_assign(); ar->expr_body = 1; }
                return ar;
            }
            js_err_set(line, "unexpected token"); return 0;
        }
        if (js_tok == T_IDENT) {
            /* look ahead for arrow params: id , or id ) => */
            char name0[256]; int i; int save_pos, save_line, save_tok, save_tline, save_tnum;
            char save_ts[256];
            for (i = 0; i < 256; i++) name0[i] = js_tok_s[i];
            save_pos = js_pos; save_line = js_line; save_tok = js_tok; save_tline = js_tok_line; save_tnum = js_tok_num;
            for (i = 0; i < 256; i++) save_ts[i] = js_tok_s[i];
            js_next();
            if (js_tok == T_COMMA || (js_tok == T_RPAREN)) {
                int is_arrow = 0;
                if (js_tok == T_RPAREN) {
                    js_next();
                    if (js_tok == T_ARROW) is_arrow = 1;
                } else is_arrow = 1; /* id, ... likely arrow; confirm later */
                if (is_arrow || js_tok == T_COMMA) {
                    /* restore and parse as params */
                    js_pos = save_pos; js_line = save_line; js_tok = save_tok; js_tok_line = save_tline; js_tok_num = save_tnum;
                    for (i = 0; i < 256; i++) js_tok_s[i] = save_ts[i];
                    {
                        JsNode *ar = js_node(N_ARROW, line);
                        if (!ar) return 0;
                        ar->nlist = 0; ar->keys = 0;
                        do {
                            if (js_tok != T_IDENT) { js_err_set(js_tok_line, "unexpected token"); return 0; }
                            {
                                char **nk = (char **)js_alloc((uint32_t)(ar->nlist + 1) * (uint32_t)sizeof(char *));
                                int j;
                                if (!nk) return 0;
                                for (j = 0; j < ar->nlist; j++) nk[j] = ar->keys[j];
                                nk[ar->nlist] = js_strdup(js_tok_s);
                                ar->keys = nk; ar->nlist++;
                            }
                            js_next();
                        } while (js_accept(T_COMMA));
                        if (!js_expect(T_RPAREN)) return 0;
                        if (!js_expect(T_ARROW)) return 0;
                        if (js_tok == T_LBRACE) { ar->a = js_parse_block(); ar->expr_body = 0; }
                        else { ar->a = js_parse_assign(); ar->expr_body = 1; }
                        return ar;
                    }
                }
            }
            /* restore and parse as grouped expression */
            js_pos = save_pos; js_line = save_line; js_tok = save_tok; js_tok_line = save_tline; js_tok_num = save_tnum;
            for (i = 0; i < 256; i++) js_tok_s[i] = save_ts[i];
            (void)name0;
        }
        n = js_parse_expr();
        if (!n) return 0;
        if (!js_expect(T_RPAREN)) return 0;
        return n;
    }
    if (js_accept(T_LBRACK)) {
        n = js_node(N_ARRAY, line); if (!n) return 0;
        if (js_tok != T_RBRACK) {
            do {
                JsNode *e = js_parse_assign();
                if (!e || !js_list_push(&n->list, &n->nlist, e)) return 0;
            } while (js_accept(T_COMMA));
        }
        if (!js_expect(T_RBRACK)) return 0;
        return n;
    }
    if (js_accept(T_LBRACE)) {
        /* object literal — but block vs object: only in expression context here */
        n = js_node(N_OBJECT, line); if (!n) return 0;
        if (js_tok != T_RBRACE) {
            do {
                char *key = 0; JsNode *val;
                if (js_tok == T_IDENT || js_tok == T_STR) {
                    key = js_strdup(js_tok_s); js_next();
                } else if (js_tok == T_NUM) {
                    char b[16]; js_itoa(js_tok_num, b); key = js_strdup(b); js_next();
                } else { js_err_set(js_tok_line, "unexpected token"); return 0; }
                if (!js_expect(T_COLON)) return 0;
                val = js_parse_assign();
                if (!val) return 0;
                {
                    char **nk = (char **)js_alloc((uint32_t)(n->nlist + 1) * (uint32_t)sizeof(char *));
                    int i;
                    if (!nk || !js_list_push(&n->list, &n->nlist, val)) return 0;
                    for (i = 0; i < n->nlist - 1; i++) nk[i] = n->keys ? n->keys[i] : 0;
                    nk[n->nlist - 1] = key;
                    n->keys = nk;
                }
            } while (js_accept(T_COMMA));
        }
        if (!js_expect(T_RBRACE)) return 0;
        return n;
    }
    if (js_tok == T_FUNCTION) {
        char *fname = 0;
        js_next();
        if (js_tok == T_IDENT) { fname = js_strdup(js_tok_s); js_next(); }
        n = js_parse_params();
        if (!n) return 0;
        n->kind = N_FUNC; n->name = fname;
        n->a = js_parse_block();
        return n;
    }
    js_err_set(line, "unexpected token");
    return 0;
}

static JsNode *js_parse_member(void) {
    JsNode *n = js_parse_primary();
    if (!n) return 0;
    for (;;) {
        int line = js_tok_line;
        if (js_accept(T_DOT)) {
            JsNode *m;
            if (js_tok != T_IDENT) { js_err_set(js_tok_line, "unexpected token"); return 0; }
            m = js_node(N_MEMBER, line); if (!m) return 0;
            m->a = n; m->name = js_strdup(js_tok_s); js_next();
            n = m;
        } else if (js_accept(T_LBRACK)) {
            JsNode *m = js_node(N_INDEX, line); if (!m) return 0;
            m->a = n; m->b = js_parse_expr();
            if (!m->b || !js_expect(T_RBRACK)) return 0;
            n = m;
        } else if (js_accept(T_LPAREN)) {
            JsNode *c = js_node(N_CALL, line); if (!c) return 0;
            c->a = n;
            if (js_tok != T_RPAREN) {
                do {
                    JsNode *e = js_parse_assign();
                    if (!e || !js_list_push(&c->list, &c->nlist, e)) return 0;
                } while (js_accept(T_COMMA));
            }
            if (!js_expect(T_RPAREN)) return 0;
            n = c;
        } else break;
    }
    return n;
}

static JsNode *js_parse_unary(void) {
    int line = js_tok_line;
    if (js_tok == T_NOT || js_tok == T_MINUS || js_tok == T_PLUS || js_tok == T_TYPEOF || js_tok == T_INC || js_tok == T_DEC) {
        JsNode *n = js_node(N_UNARY, line); if (!n) return 0;
        n->op = js_tok; js_next();
        n->a = js_parse_unary();
        return n;
    }
    {
        JsNode *n = js_parse_member();
        if (!n) return 0;
        if (js_tok == T_INC || js_tok == T_DEC) {
            JsNode *u = js_node(N_UPDATE, line); if (!u) return 0;
            u->op = js_tok; u->a = n; u->expr_body = 1; /* postfix */
            js_next(); return u;
        }
        return n;
    }
}

static JsNode *js_parse_mul(void) {
    JsNode *n = js_parse_unary();
    if (!n) return 0;
    while (js_tok == T_STAR || js_tok == T_SLASH || js_tok == T_PERCENT) {
        JsNode *b = js_node(N_BINARY, js_tok_line); if (!b) return 0;
        b->op = js_tok; js_next(); b->a = n; b->b = js_parse_unary();
        if (!b->b) return 0; n = b;
    }
    return n;
}

static JsNode *js_parse_add(void) {
    JsNode *n = js_parse_mul();
    if (!n) return 0;
    while (js_tok == T_PLUS || js_tok == T_MINUS) {
        JsNode *b = js_node(N_BINARY, js_tok_line); if (!b) return 0;
        b->op = js_tok; js_next(); b->a = n; b->b = js_parse_mul();
        if (!b->b) return 0; n = b;
    }
    return n;
}

static JsNode *js_parse_rel(void) {
    JsNode *n = js_parse_add();
    if (!n) return 0;
    while (js_tok == T_LT || js_tok == T_GT || js_tok == T_LE || js_tok == T_GE) {
        JsNode *b = js_node(N_BINARY, js_tok_line); if (!b) return 0;
        b->op = js_tok; js_next(); b->a = n; b->b = js_parse_add();
        if (!b->b) return 0; n = b;
    }
    return n;
}

static JsNode *js_parse_eq(void) {
    JsNode *n = js_parse_rel();
    if (!n) return 0;
    while (js_tok == T_EQ || js_tok == T_NE || js_tok == T_SEQ || js_tok == T_SNE) {
        JsNode *b = js_node(N_BINARY, js_tok_line); if (!b) return 0;
        b->op = js_tok; js_next(); b->a = n; b->b = js_parse_rel();
        if (!b->b) return 0; n = b;
    }
    return n;
}

static JsNode *js_parse_and(void) {
    JsNode *n = js_parse_eq();
    if (!n) return 0;
    while (js_tok == T_AND) {
        JsNode *b = js_node(N_BINARY, js_tok_line); if (!b) return 0;
        b->op = T_AND; js_next(); b->a = n; b->b = js_parse_eq();
        if (!b->b) return 0; n = b;
    }
    return n;
}

static JsNode *js_parse_or(void) {
    JsNode *n = js_parse_and();
    if (!n) return 0;
    while (js_tok == T_OR) {
        JsNode *b = js_node(N_BINARY, js_tok_line); if (!b) return 0;
        b->op = T_OR; js_next(); b->a = n; b->b = js_parse_and();
        if (!b->b) return 0; n = b;
    }
    return n;
}

static JsNode *js_parse_ternary(void) {
    JsNode *n = js_parse_or();
    if (!n) return 0;
    if (js_accept(T_Q)) {
        JsNode *t = js_node(N_TERNARY, n->line); if (!t) return 0;
        t->a = n; t->b = js_parse_assign();
        if (!t->b || !js_expect(T_COLON)) return 0;
        t->c = js_parse_assign();
        if (!t->c) return 0;
        return t;
    }
    return n;
}

static JsNode *js_parse_assign(void) {
    JsNode *n = js_parse_ternary();
    if (!n) return 0;
    if (js_tok == T_ASSIGN || js_tok == T_PLUSEQ || js_tok == T_MINUSEQ || js_tok == T_STAREQ || js_tok == T_SLASHEQ) {
        JsNode *a = js_node(N_ASSIGN, js_tok_line); if (!a) return 0;
        a->op = js_tok; js_next(); a->a = n; a->b = js_parse_assign();
        if (!a->b) return 0; return a;
    }
    return n;
}

static JsNode *js_parse_expr(void) {
    JsNode *n = js_parse_assign();
    if (!n) return 0;
    while (js_accept(T_COMMA)) {
        JsNode *b = js_node(N_BINARY, js_tok_line); if (!b) return 0;
        b->op = T_COMMA; b->a = n; b->b = js_parse_assign();
        if (!b->b) return 0; n = b;
    }
    return n;
}

static JsNode *js_parse_block(void) {
    JsNode *n = js_node(N_BLOCK, js_tok_line);
    if (!n || !js_expect(T_LBRACE)) return 0;
    while (js_tok != T_RBRACE && js_tok != T_EOF) {
        JsNode *s = js_parse_stmt();
        if (!s || !js_list_push(&n->list, &n->nlist, s)) return 0;
        if (js_err[0]) return 0;
    }
    if (!js_expect(T_RBRACE)) return 0;
    return n;
}

static JsNode *js_parse_var(int kind_tok) {
    JsNode *n = js_node(N_VAR, js_tok_line);
    if (!n) return 0;
    n->op = kind_tok; /* T_VAR / T_LET / T_CONST */
    js_next();
    do {
        JsNode *d;
        if (js_tok != T_IDENT) { js_err_set(js_tok_line, "unexpected token"); return 0; }
        d = js_node(N_IDENT, js_tok_line); if (!d) return 0;
        d->name = js_strdup(js_tok_s); js_next();
        if (js_accept(T_ASSIGN)) {
            d->a = js_parse_assign();
            if (!d->a) return 0;
        }
        if (!js_list_push(&n->list, &n->nlist, d)) return 0;
    } while (js_accept(T_COMMA));
    return n;
}

static JsNode *js_parse_stmt(void) {
    int line = js_tok_line;
    JsNode *n;
    if (js_tok == T_SEMI) { js_next(); n = js_node(N_BLOCK, line); return n; }
    if (js_tok == T_LBRACE) return js_parse_block();
    if (js_tok == T_VAR || js_tok == T_LET || js_tok == T_CONST) {
        n = js_parse_var(js_tok); js_accept(T_SEMI); return n;
    }
    if (js_tok == T_IF) {
        js_next();
        n = js_node(N_IF, line); if (!n) return 0;
        if (!js_expect(T_LPAREN)) return 0;
        n->a = js_parse_expr(); if (!n->a || !js_expect(T_RPAREN)) return 0;
        n->b = js_parse_stmt(); if (!n->b) return 0;
        if (js_accept(T_ELSE)) { n->c = js_parse_stmt(); if (!n->c) return 0; }
        return n;
    }
    if (js_tok == T_WHILE) {
        js_next();
        n = js_node(N_WHILE, line); if (!n) return 0;
        if (!js_expect(T_LPAREN)) return 0;
        n->a = js_parse_expr(); if (!n->a || !js_expect(T_RPAREN)) return 0;
        n->b = js_parse_stmt(); return n;
    }
    if (js_tok == T_FOR) {
        js_next();
        if (!js_expect(T_LPAREN)) return 0;
        /* for (x of arr) or classic */
        if ((js_tok == T_VAR || js_tok == T_LET || js_tok == T_CONST || js_tok == T_IDENT)) {
            int save_pos = js_pos, save_line = js_line, save_tok = js_tok, save_tline = js_tok_line, save_tnum = js_tok_num;
            char save_ts[256]; int i; int kt = js_tok; char iname[256];
            for (i = 0; i < 256; i++) save_ts[i] = js_tok_s[i];
            if (kt == T_VAR || kt == T_LET || kt == T_CONST) {
                js_next();
                if (js_tok == T_IDENT) {
                    for (i = 0; i < 256; i++) iname[i] = js_tok_s[i];
                    js_next();
                    if (js_tok == T_OF) {
                        n = js_node(N_FOROF, line); if (!n) return 0;
                        n->name = js_strdup(iname); n->op = kt;
                        js_next();
                        n->a = js_parse_expr();
                        if (!n->a || !js_expect(T_RPAREN)) return 0;
                        n->b = js_parse_stmt(); return n;
                    }
                }
            } else if (kt == T_IDENT) {
                for (i = 0; i < 256; i++) iname[i] = js_tok_s[i];
                js_next();
                if (js_tok == T_OF) {
                    n = js_node(N_FOROF, line); if (!n) return 0;
                    n->name = js_strdup(iname); n->op = 0;
                    js_next();
                    n->a = js_parse_expr();
                    if (!n->a || !js_expect(T_RPAREN)) return 0;
                    n->b = js_parse_stmt(); return n;
                }
            }
            js_pos = save_pos; js_line = save_line; js_tok = save_tok; js_tok_line = save_tline; js_tok_num = save_tnum;
            for (i = 0; i < 256; i++) js_tok_s[i] = save_ts[i];
        }
        n = js_node(N_FOR, line); if (!n) return 0;
        if (js_tok != T_SEMI) {
            if (js_tok == T_VAR || js_tok == T_LET || js_tok == T_CONST) n->a = js_parse_var(js_tok);
            else n->a = js_parse_expr();
            if (!n->a) return 0;
        }
        if (!js_expect(T_SEMI)) return 0;
        if (js_tok != T_SEMI) { n->b = js_parse_expr(); if (!n->b && js_err[0]) return 0; }
        if (!js_expect(T_SEMI)) return 0;
        if (js_tok != T_RPAREN) { n->c = js_parse_expr(); if (!n->c && js_err[0]) return 0; }
        if (!js_expect(T_RPAREN)) return 0;
        n->d = js_parse_stmt(); return n;
    }
    if (js_tok == T_BREAK) { js_next(); js_accept(T_SEMI); return js_node(N_BREAK, line); }
    if (js_tok == T_CONTINUE) { js_next(); js_accept(T_SEMI); return js_node(N_CONTINUE, line); }
    if (js_tok == T_RETURN) {
        n = js_node(N_RETURN, line); if (!n) return 0; js_next();
        if (js_tok != T_SEMI && js_tok != T_RBRACE && js_tok != T_EOF) n->a = js_parse_expr();
        js_accept(T_SEMI); return n;
    }
    if (js_tok == T_FUNCTION) {
        char *fname = 0;
        js_next();
        if (js_tok != T_IDENT) { js_err_set(js_tok_line, "unexpected token"); return 0; }
        fname = js_strdup(js_tok_s); js_next();
        n = js_parse_params(); if (!n) return 0;
        n->kind = N_FUNC; n->name = fname;
        n->a = js_parse_block(); return n;
    }
    n = js_node(N_EXPRSTMT, line); if (!n) return 0;
    n->a = js_parse_expr(); if (!n->a) return 0;
    js_accept(T_SEMI);
    return n;
}

static JsNode *js_parse_program(void) {
    JsNode *n = js_node(N_PROGRAM, 1);
    if (!n) return 0;
    while (js_tok != T_EOF) {
        JsNode *s = js_parse_stmt();
        if (!s || js_err[0]) return 0;
        if (!js_list_push(&n->list, &n->nlist, s)) return 0;
    }
    return n;
}

/* ================================================================== evaluator */
static JsEnv *js_global;
static int js_have_ret, js_have_brk, js_have_cont;
static JsVal js_ret_val;

static JsVal js_eval(JsNode *n, JsEnv *env);
static JsVal js_call_val(JsVal fn, JsVal thisv, JsVal *args, int nargs, int line);

static JsVal js_get_prop(JsVal obj, const char *prop) {
    JsVal out = js_undef();
    if (!prop) return out;
    if (obj.t == JV_ARR) {
        if (kstreq(prop, "length")) return js_num(obj.a ? obj.a->n : 0);
        if (kstreq(prop, "push")) return js_native(JN_PUSH);
        if (kstreq(prop, "pop")) return js_native(JN_POP);
        if (kstreq(prop, "join")) return js_native(JN_JOIN);
        if (kstreq(prop, "indexOf")) return js_native(JN_AINDEXOF);
        if (kstreq(prop, "map")) return js_native(JN_MAP);
        if (kstreq(prop, "filter")) return js_native(JN_FILTER);
        if (kstreq(prop, "forEach")) return js_native(JN_FOREACH);
        {
            int idx = js_atoi(prop);
            if (prop[0] >= '0' && prop[0] <= '9' && obj.a && idx >= 0 && idx < obj.a->n) return obj.a->v[idx];
        }
        return out;
    }
    if (obj.t == JV_STR) {
        if (kstreq(prop, "length")) return js_num(obj.s ? (int)kstrlen(obj.s) : 0);
        if (kstreq(prop, "toUpperCase")) return js_native(JN_TOUPPER);
        if (kstreq(prop, "toLowerCase")) return js_native(JN_TOLOWER);
        if (kstreq(prop, "indexOf")) return js_native(JN_SINDEXOF);
        if (kstreq(prop, "slice")) return js_native(JN_SLICE);
        if (kstreq(prop, "split")) return js_native(JN_SPLIT);
        if (kstreq(prop, "charAt")) return js_native(JN_CHARAT);
        return out;
    }
    if (obj.t == JV_OBJ) {
        if (js_obj_get(obj.o, prop, &out)) return out;
        return out;
    }
    return out;
}

static int js_set_prop(JsVal obj, const char *prop, JsVal v) {
    if (obj.t == JV_ARR && obj.a) {
        int idx = js_atoi(prop);
        if (prop[0] >= '0' && prop[0] <= '9') {
            if (idx < 0) return 0;
            while (obj.a->n <= idx) js_arr_push(obj.a, js_undef());
            obj.a->v[idx] = v; js_mut++; return 1;
        }
        return 0;
    }
    if (obj.t == JV_OBJ && obj.o) return js_obj_set(obj.o, prop, v);
    return 0;
}

static int js_eq_strict(JsVal a, JsVal b) {
    if (a.t != b.t) return 0;
    if (a.t == JV_NUM || a.t == JV_BOOL) return a.n == b.n;
    if (a.t == JV_STR) return js_streq(a.s, b.s);
    if (a.t == JV_NULL || a.t == JV_UNDEF) return 1;
    if (a.t == JV_ARR) return a.a == b.a;
    if (a.t == JV_OBJ) return a.o == b.o;
    if (a.t == JV_FUNC) return a.f == b.f;
    if (a.t == JV_NATIVE) return a.n == b.n;
    return 0;
}

static int js_eq_loose(JsVal a, JsVal b) {
    if (a.t == JV_NULL && b.t == JV_UNDEF) return 1;
    if (a.t == JV_UNDEF && b.t == JV_NULL) return 1;
    if ((a.t == JV_NUM || a.t == JV_BOOL) && (b.t == JV_NUM || b.t == JV_BOOL)) return js_to_num(a) == js_to_num(b);
    if (a.t == JV_STR && b.t == JV_STR) return js_streq(a.s, b.s);
    if ((a.t == JV_STR && (b.t == JV_NUM || b.t == JV_BOOL)) || (b.t == JV_STR && (a.t == JV_NUM || a.t == JV_BOOL)))
        return js_to_num(a) == js_to_num(b);
    return js_eq_strict(a, b);
}

static JsVal js_binop(int op, JsVal a, JsVal b) {
    if (op == T_PLUS) {
        if (a.t == JV_STR || b.t == JV_STR) {
            char *sa = js_to_str_alloc(a), *sb = js_to_str_alloc(b);
            char *r; int na, nb;
            if (!sa || !sb) return js_undef();
            na = (int)kstrlen(sa); nb = (int)kstrlen(sb);
            r = (char *)js_alloc((uint32_t)(na + nb + 1));
            if (!r) return js_undef();
            { int i; for (i = 0; i < na; i++) r[i] = sa[i]; for (i = 0; i < nb; i++) r[na + i] = sb[i]; r[na + nb] = 0; }
            return js_str(r);
        }
        return js_num(js_to_num(a) + js_to_num(b));
    }
    if (op == T_MINUS) return js_num(js_to_num(a) - js_to_num(b));
    if (op == T_STAR) return js_num(js_to_num(a) * js_to_num(b));
    if (op == T_SLASH) {
        int d = js_to_num(b); if (!d) return js_num(0);
        return js_num(js_to_num(a) / d);
    }
    if (op == T_PERCENT) {
        int d = js_to_num(b); if (!d) return js_num(0);
        return js_num(js_to_num(a) % d);
    }
    if (op == T_LT) return js_bool(js_to_num(a) < js_to_num(b));
    if (op == T_GT) return js_bool(js_to_num(a) > js_to_num(b));
    if (op == T_LE) return js_bool(js_to_num(a) <= js_to_num(b));
    if (op == T_GE) return js_bool(js_to_num(a) >= js_to_num(b));
    if (op == T_EQ) return js_bool(js_eq_loose(a, b));
    if (op == T_NE) return js_bool(!js_eq_loose(a, b));
    if (op == T_SEQ) return js_bool(js_eq_strict(a, b));
    if (op == T_SNE) return js_bool(!js_eq_strict(a, b));
    return js_undef();
}

static int js_str_index(const char *s, const char *p) {
    int i, n, m;
    if (!s) s = ""; if (!p) p = "";
    n = (int)kstrlen(s); m = (int)kstrlen(p);
    if (!m) return 0;
    for (i = 0; i + m <= n; i++) {
        int k = 0; while (k < m && s[i + k] == p[k]) k++;
        if (k == m) return i;
    }
    return -1;
}

static JsVal js_call_native(int id, JsVal thisv, JsVal *args, int nargs, int line) {
    (void)line;
    if (id == JN_LOG || id == JN_WRITE) {
        int i; char buf[512]; buf[0] = 0;
        for (i = 0; i < nargs; i++) {
            char part[256];
            if (i && id == JN_LOG) scat(buf, " ");
            js_val_print_into(args[i], part, 256, 0);
            if ((int)kstrlen(buf) + (int)kstrlen(part) < 500) scat(buf, part);
        }
        js_emit(buf); js_emit("\n");
        return js_undef();
    }
    if (id == JN_ALERT) {
        char part[256]; char buf[280];
        js_val_print_into(nargs > 0 ? args[0] : js_undef(), part, 256, 0);
        scpy(buf, "[alert] ", 280); scat(buf, part); scat(buf, "\n");
        js_emit(buf); return js_undef();
    }
    if (id == JN_FLOOR || id == JN_ABS) {
        int x = nargs > 0 ? js_to_num(args[0]) : 0;
        if (id == JN_ABS) return js_num(x < 0 ? -x : x);
        return js_num(x);
    }
    if (id == JN_MIN || id == JN_MAX) {
        int i, r;
        if (nargs < 1) return js_num(0);
        r = js_to_num(args[0]);
        for (i = 1; i < nargs; i++) {
            int x = js_to_num(args[i]);
            if (id == JN_MIN) { if (x < r) r = x; } else { if (x > r) r = x; }
        }
        return js_num(r);
    }
    if (id == JN_RANDOM) {
        js_rng ^= js_rng << 13; js_rng ^= js_rng >> 17; js_rng ^= js_rng << 5;
        return js_num((int)(js_rng & 0x7fffffff));
    }
    if (id == JN_PARSEINT) {
        if (nargs < 1) return js_num(0);
        if (args[0].t == JV_NUM) return js_num(args[0].n);
        return js_num(js_atoi(args[0].t == JV_STR ? args[0].s : js_to_str_alloc(args[0])));
    }
    if (id == JN_STRING) return js_str(js_to_str_alloc(nargs > 0 ? args[0] : js_undef()));
    if (id == JN_NUMBER) return js_num(nargs > 0 ? js_to_num(args[0]) : 0);
    if (id == JN_PUSH) {
        int i; if (thisv.t != JV_ARR || !thisv.a) return js_num(0);
        for (i = 0; i < nargs; i++) js_arr_push(thisv.a, args[i]);
        return js_num(thisv.a->n);
    }
    if (id == JN_POP) {
        if (thisv.t != JV_ARR || !thisv.a || thisv.a->n < 1) return js_undef();
        return thisv.a->v[--thisv.a->n];
    }
    if (id == JN_JOIN) {
        const char *sep = (nargs > 0 && args[0].t == JV_STR) ? args[0].s : ",";
        char buf[512]; int i; buf[0] = 0;
        if (thisv.t != JV_ARR || !thisv.a) return js_str(js_strdup(""));
        for (i = 0; i < thisv.a->n; i++) {
            char part[128];
            if (i) scat(buf, sep);
            js_val_print_into(thisv.a->v[i], part, 128, 0);
            if ((int)kstrlen(buf) + (int)kstrlen(part) < 500) scat(buf, part);
        }
        return js_str(js_strdup(buf));
    }
    if (id == JN_AINDEXOF) {
        int i; JsVal needle = nargs > 0 ? args[0] : js_undef();
        if (thisv.t != JV_ARR || !thisv.a) return js_num(-1);
        for (i = 0; i < thisv.a->n; i++) if (js_eq_strict(thisv.a->v[i], needle)) return js_num(i);
        return js_num(-1);
    }
    if (id == JN_MAP || id == JN_FILTER || id == JN_FOREACH) {
        JsArr *out; int i;
        if (thisv.t != JV_ARR || !thisv.a) return js_undef();
        if (nargs < 1) return js_undef();
        out = (id == JN_FOREACH) ? 0 : js_arr_new();
        for (i = 0; i < thisv.a->n; i++) {
            JsVal ca[3]; JsVal r;
            ca[0] = thisv.a->v[i]; ca[1] = js_num(i); ca[2] = thisv;
            r = js_call_val(args[0], js_undef(), ca, 3, line);
            if (js_err[0]) return js_undef();
            if (id == JN_MAP) js_arr_push(out, r);
            else if (id == JN_FILTER) { if (js_truthy(r)) js_arr_push(out, thisv.a->v[i]); }
        }
        if (id == JN_FOREACH) return js_undef();
        { JsVal v = js_undef(); v.t = JV_ARR; v.a = out; return v; }
    }
    if (id == JN_TOUPPER || id == JN_TOLOWER) {
        const char *s = (thisv.t == JV_STR && thisv.s) ? thisv.s : "";
        int n = (int)kstrlen(s); char *d = (char *)js_alloc((uint32_t)n + 1u); int i;
        if (!d) return js_str(js_strdup(""));
        for (i = 0; i < n; i++) {
            char c = s[i];
            if (id == JN_TOUPPER && c >= 'a' && c <= 'z') c = (char)(c - 32);
            if (id == JN_TOLOWER && c >= 'A' && c <= 'Z') c = (char)(c + 32);
            d[i] = c;
        }
        d[n] = 0; return js_str(d);
    }
    if (id == JN_SINDEXOF) {
        const char *s = (thisv.t == JV_STR && thisv.s) ? thisv.s : "";
        const char *p = (nargs > 0) ? (args[0].t == JV_STR ? args[0].s : js_to_str_alloc(args[0])) : "";
        return js_num(js_str_index(s, p));
    }
    if (id == JN_SLICE) {
        const char *s = (thisv.t == JV_STR && thisv.s) ? thisv.s : "";
        int n = (int)kstrlen(s), a = nargs > 0 ? js_to_num(args[0]) : 0, b = nargs > 1 ? js_to_num(args[1]) : n;
        if (a < 0) a = n + a; if (b < 0) b = n + b;
        if (a < 0) a = 0; if (b > n) b = n; if (b < a) b = a;
        return js_str(js_strndup(s + a, b - a));
    }
    if (id == JN_SPLIT) {
        const char *s = (thisv.t == JV_STR && thisv.s) ? thisv.s : "";
        const char *sep = (nargs > 0 && args[0].t == JV_STR) ? args[0].s : "";
        JsArr *arr = js_arr_new(); int i = 0, n = (int)kstrlen(s), m = (int)kstrlen(sep);
        if (!m) {
            for (i = 0; i < n; i++) { char t[2]; t[0] = s[i]; t[1] = 0; js_arr_push(arr, js_str(js_strdup(t))); }
        } else {
            int start = 0;
            while (start <= n) {
                int f = -1, j;
                for (j = start; j + m <= n; j++) {
                    int k = 0; while (k < m && s[j + k] == sep[k]) k++;
                    if (k == m) { f = j; break; }
                }
                if (f < 0) { js_arr_push(arr, js_str(js_strndup(s + start, n - start))); break; }
                js_arr_push(arr, js_str(js_strndup(s + start, f - start)));
                start = f + m;
            }
        }
        { JsVal v = js_undef(); v.t = JV_ARR; v.a = arr; return v; }
    }
    if (id == JN_CHARAT) {
        const char *s = (thisv.t == JV_STR && thisv.s) ? thisv.s : "";
        int i = nargs > 0 ? js_to_num(args[0]) : 0; char t[2];
        if (i < 0 || i >= (int)kstrlen(s)) return js_str(js_strdup(""));
        t[0] = s[i]; t[1] = 0; return js_str(js_strdup(t));
    }
    return js_undef();
}

static JsVal js_call_val(JsVal fn, JsVal thisv, JsVal *args, int nargs, int line) {
    JsEnv *e; int i; JsVal r;
    if (js_depth > 200) { js_err_set(line, "stack overflow"); return js_undef(); }
    if (fn.t == JV_NATIVE) return js_call_native(fn.n, thisv, args, nargs, line);
    if (fn.t != JV_FUNC || !fn.f) { js_err_set(line, "not a function"); return js_undef(); }
    uint32_t mark = js_heap_used, mutA = js_mut;
    js_depth++;
    e = js_env_new(fn.f->closure);
    if (!e) { js_depth--; js_err_set(line, "out of memory"); return js_undef(); }
    for (i = 0; i < fn.f->nparams; i++)
        js_env_def(e, fn.f->params[i], i < nargs ? args[i] : js_undef(), 1);
    uint32_t mut0 = js_mut, fn0 = js_fnmade;
    {
        int old_ret = js_have_ret; JsVal old_rv = js_ret_val;
        (void)thisv;
        js_have_ret = 0; js_ret_val = js_undef();
        if (fn.f->expr_body) r = js_eval(fn.f->body, e);
        else {
            r = js_eval(fn.f->body, e);
            if (js_have_ret) r = js_ret_val;
            else r = js_undef();
        }
        js_have_ret = old_ret; js_ret_val = old_rv;
    }
    js_depth--;
    /* nothing was written anywhere and no function (closure) was made: the frame is garbage - give it back */
    if (js_mut == mut0 && js_fnmade == fn0 && !js_err[0] && (r.t == JV_NUM || r.t == JV_BOOL || r.t == JV_UNDEF || r.t == JV_NULL)) { js_heap_used = mark; js_mut = mutA; }
    return r;
}

static JsVal js_lvalue_get(JsNode *n, JsEnv *env, JsVal *holder, char *keybuf, int keycap, int *is_prop) {
    *is_prop = 0;
    if (n->kind == N_IDENT) {
        JsVal v;
        if (!js_env_get(env, n->name, &v)) {
            char msg[80]; scpy(msg, n->name, 80); scat(msg, " is not defined");
            js_err_set(n->line, msg);
            return js_undef();
        }
        return v;
    }
    if (n->kind == N_MEMBER) {
        JsVal o = js_eval(n->a, env);
        *holder = o; *is_prop = 1; scpy(keybuf, n->name, keycap);
        return js_get_prop(o, n->name);
    }
    if (n->kind == N_INDEX) {
        JsVal o = js_eval(n->a, env); JsVal k = js_eval(n->b, env); char *ks;
        *holder = o; *is_prop = 1;
        ks = js_to_str_alloc(k); scpy(keybuf, ks ? ks : "0", keycap);
        return js_get_prop(o, keybuf);
    }
    js_err_set(n->line, "invalid assignment");
    return js_undef();
}

static void js_lvalue_set(JsNode *n, JsEnv *env, JsVal holder, const char *key, int is_prop, JsVal v) {
    if (n->kind == N_IDENT) {
        int r = js_env_set(env, n->name, v);
        if (r == 0) {
            /* allow implicit global in non-strict */
            js_env_def(js_global, n->name, v, 1);
        } else if (r < 0) js_err_set(n->line, "assignment to constant");
        return;
    }
    if (is_prop) {
        if (!js_set_prop(holder, key, v)) js_err_set(n->line, "cannot set property");
    }
}

static JsVal js_eval(JsNode *n, JsEnv *env) {
    if (!n) return js_undef();
    if (js_err[0]) return js_undef();
    if (js_depth > 200) { js_err_set(n->line, "stack overflow"); return js_undef(); }
    if (js_have_ret || js_have_brk || js_have_cont) return js_undef();

    switch (n->kind) {
    case N_NUM: case N_STR: case N_BOOL: return n->lit;
    case N_NULL: return js_nullv();
    case N_UNDEF: return js_undef();
    case N_IDENT: {
        JsVal v;
        if (!js_env_get(env, n->name, &v)) {
            char msg[80]; scpy(msg, n->name, 80); scat(msg, " is not defined"); js_err_set(n->line, msg);
            return js_undef();
        }
        return v;
    }
    case N_UNARY: {
        if (n->op == T_INC || n->op == T_DEC) {
            JsVal holder, cur, nv; char key[64]; int is_prop = 0;
            cur = js_lvalue_get(n->a, env, &holder, key, 64, &is_prop);
            if (js_err[0]) return js_undef();
            nv = js_num(js_to_num(cur) + (n->op == T_INC ? 1 : -1));
            js_lvalue_set(n->a, env, holder, key, is_prop, nv);
            return nv;
        }
        {
            JsVal a = js_eval(n->a, env);
            if (n->op == T_NOT) return js_bool(!js_truthy(a));
            if (n->op == T_MINUS) return js_num(-js_to_num(a));
            if (n->op == T_PLUS) return js_num(js_to_num(a));
            if (n->op == T_TYPEOF) {
                if (a.t == JV_UNDEF) return js_str(js_strdup("undefined"));
                if (a.t == JV_NULL) return js_str(js_strdup("object"));
                if (a.t == JV_BOOL) return js_str(js_strdup("boolean"));
                if (a.t == JV_NUM) return js_str(js_strdup("number"));
                if (a.t == JV_STR) return js_str(js_strdup("string"));
                if (a.t == JV_FUNC || a.t == JV_NATIVE) return js_str(js_strdup("function"));
                return js_str(js_strdup("object"));
            }
        }
        return js_undef();
    }
    case N_UPDATE: {
        JsVal holder, cur, nv; char key[64]; int is_prop = 0;
        cur = js_lvalue_get(n->a, env, &holder, key, 64, &is_prop);
        if (js_err[0]) return js_undef();
        nv = js_num(js_to_num(cur) + (n->op == T_INC ? 1 : -1));
        js_lvalue_set(n->a, env, holder, key, is_prop, nv);
        return cur;
    }
    case N_BINARY: {
        if (n->op == T_AND) {
            JsVal a = js_eval(n->a, env); if (!js_truthy(a)) return a; return js_eval(n->b, env);
        }
        if (n->op == T_OR) {
            JsVal a = js_eval(n->a, env); if (js_truthy(a)) return a; return js_eval(n->b, env);
        }
        if (n->op == T_COMMA) { js_eval(n->a, env); return js_eval(n->b, env); }
        {
            JsVal a = js_eval(n->a, env); JsVal b = js_eval(n->b, env);
            return js_binop(n->op, a, b);
        }
    }
    case N_TERNARY:
        return js_truthy(js_eval(n->a, env)) ? js_eval(n->b, env) : js_eval(n->c, env);
    case N_ASSIGN: {
        JsVal holder, cur, val; char key[64]; int is_prop = 0;
        val = js_eval(n->b, env); if (js_err[0]) return js_undef();
        if (n->a->kind == N_IDENT) {
            if (n->op != T_ASSIGN) {
                if (!js_env_get(env, n->a->name, &cur)) {
                    char msg[80]; scpy(msg, n->a->name, 80); scat(msg, " is not defined");
                    js_err_set(n->line, msg); return js_undef();
                }
                if (n->op == T_PLUSEQ) val = js_binop(T_PLUS, cur, val);
                else if (n->op == T_MINUSEQ) val = js_binop(T_MINUS, cur, val);
                else if (n->op == T_STAREQ) val = js_binop(T_STAR, cur, val);
                else if (n->op == T_SLASHEQ) val = js_binop(T_SLASH, cur, val);
            }
            {
                int r = js_env_set(env, n->a->name, val);
                if (r < 0) js_err_set(n->line, "assignment to constant");
                else if (r == 0) js_env_def(js_global, n->a->name, val, 1);
            }
            return val;
        }
        if (n->a->kind != N_MEMBER && n->a->kind != N_INDEX) {
            js_err_set(n->line, "invalid assignment"); return js_undef();
        }
        if (n->op != T_ASSIGN) {
            cur = js_lvalue_get(n->a, env, &holder, key, 64, &is_prop);
            if (js_err[0]) return js_undef();
            if (n->op == T_PLUSEQ) val = js_binop(T_PLUS, cur, val);
            else if (n->op == T_MINUSEQ) val = js_binop(T_MINUS, cur, val);
            else if (n->op == T_STAREQ) val = js_binop(T_STAR, cur, val);
            else if (n->op == T_SLASHEQ) val = js_binop(T_SLASH, cur, val);
        } else {
            holder = js_eval(n->a->a, env);
            if (n->a->kind == N_MEMBER) scpy(key, n->a->name, 64);
            else scpy(key, js_to_str_alloc(js_eval(n->a->b, env)), 64);
            is_prop = 1;
        }
        js_lvalue_set(n->a, env, holder, key, is_prop, val);
        return val;
    }
    case N_MEMBER: {
        JsVal o = js_eval(n->a, env);
        return js_get_prop(o, n->name);
    }
    case N_INDEX: {
        JsVal o = js_eval(n->a, env); JsVal k = js_eval(n->b, env);
        return js_get_prop(o, js_to_str_alloc(k));
    }
    case N_CALL: {
        JsVal args[16]; int i, na = n->nlist; JsVal fn, thisv = js_undef();
        if (na > 16) na = 16;
        if (n->a && n->a->kind == N_MEMBER) {
            thisv = js_eval(n->a->a, env);
            fn = js_get_prop(thisv, n->a->name);
        } else if (n->a && n->a->kind == N_INDEX) {
            thisv = js_eval(n->a->a, env);
            fn = js_get_prop(thisv, js_to_str_alloc(js_eval(n->a->b, env)));
        } else {
            fn = js_eval(n->a, env);
        }
        for (i = 0; i < na; i++) args[i] = js_eval(n->list[i], env);
        return js_call_val(fn, thisv, args, na, n->line);
    }
    case N_ARRAY: {
        JsArr *a = js_arr_new(); int i; JsVal v = js_undef();
        for (i = 0; i < n->nlist; i++) js_arr_push(a, js_eval(n->list[i], env));
        v.t = JV_ARR; v.a = a; return v;
    }
    case N_OBJECT: {
        JsObj *o = js_obj_new(); int i; JsVal v = js_undef();
        for (i = 0; i < n->nlist; i++) js_obj_set(o, n->keys[i], js_eval(n->list[i], env));
        v.t = JV_OBJ; v.o = o; return v;
    }
    case N_FUNC: case N_ARROW: {
        JsFunc *f = (JsFunc *)js_alloc(sizeof(JsFunc)); JsVal v = js_undef(); js_fnmade++;
        if (!f) return js_undef();
        f->nparams = n->nlist; f->params = n->keys; f->body = n->a;
        f->expr_body = (n->kind == N_ARROW) ? n->expr_body : 0;
        f->closure = env; f->name = n->name;
        v.t = JV_FUNC; v.f = f;
        if (n->kind == N_FUNC && n->name) js_env_def(env, n->name, v, 1);
        return v;
    }
    case N_VAR: {
        int i, mut = (n->op != T_CONST);
        for (i = 0; i < n->nlist; i++) {
            JsNode *d = n->list[i];
            JsVal val = d->a ? js_eval(d->a, env) : js_undef();
            js_env_def(env, d->name, val, mut);
        }
        return js_undef();
    }
    case N_BLOCK: {
        JsEnv *local = js_env_new(env); int i;
        for (i = 0; i < n->nlist; i++) {
            js_eval(n->list[i], local);
            if (js_err[0] || js_have_ret || js_have_brk || js_have_cont) break;
        }
        return js_undef();
    }
    case N_IF:
        if (js_truthy(js_eval(n->a, env))) return js_eval(n->b, env);
        if (n->c) return js_eval(n->c, env);
        return js_undef();
    case N_WHILE:
        js_depth++;
        while (!js_err[0]) {
            if (!js_truthy(js_eval(n->a, env))) break;
            js_have_cont = 0;
            js_eval(n->b, env);
            if (js_have_ret) break;
            if (js_have_brk) { js_have_brk = 0; break; }
            if (js_have_cont) { js_have_cont = 0; continue; }
        }
        js_depth--;
        return js_undef();
    case N_FOR: {
        JsEnv *local = js_env_new(env);
        if (n->a) js_eval(n->a, local);
        js_depth++;
        while (!js_err[0]) {
            if (n->b && !js_truthy(js_eval(n->b, local))) break;
            js_have_cont = 0;
            if (n->d) js_eval(n->d, local);
            if (js_have_ret) break;
            if (js_have_brk) { js_have_brk = 0; break; }
            if (js_have_cont) js_have_cont = 0;
            if (n->c) js_eval(n->c, local);
        }
        js_depth--;
        return js_undef();
    }
    case N_FOROF: {
        JsVal arr = js_eval(n->a, env); int i; JsEnv *local = js_env_new(env);
        if (arr.t != JV_ARR || !arr.a) { js_err_set(n->line, "not iterable"); return js_undef(); }
        js_depth++;
        for (i = 0; i < arr.a->n && !js_err[0]; i++) {
            if (n->op == T_VAR || n->op == T_LET || n->op == T_CONST)
                js_env_def(local, n->name, arr.a->v[i], n->op != T_CONST);
            else {
                if (!js_env_set(local, n->name, arr.a->v[i]))
                    js_env_def(local, n->name, arr.a->v[i], 1);
            }
            js_have_cont = 0;
            js_eval(n->b, local);
            if (js_have_ret) break;
            if (js_have_brk) { js_have_brk = 0; break; }
            if (js_have_cont) js_have_cont = 0;
        }
        js_depth--;
        return js_undef();
    }
    case N_BREAK: js_have_brk = 1; return js_undef();
    case N_CONTINUE: js_have_cont = 1; return js_undef();
    case N_RETURN:
        js_ret_val = n->a ? js_eval(n->a, env) : js_undef();
        js_have_ret = 1; return js_ret_val;
    case N_EXPRSTMT: {
        JsVal v = js_eval(n->a, env);
        if (js_repl_print && v.t != JV_UNDEF) {
            js_emit_val(v); js_emit("\n");
        }
        return v;
    }
    case N_PROGRAM: {
        int i; JsVal v = js_undef();
        for (i = 0; i < n->nlist; i++) {
            v = js_eval(n->list[i], env);
            if (js_err[0] || js_have_ret) break;
        }
        return v;
    }
    default: break;
    }
    return js_undef();
}

static void js_init_builtins(void) {
    JsObj *console, *document, *math;
    JsVal v;
    js_global = js_env_new(0);
    console = js_obj_new(); js_obj_set(console, "log", js_native(JN_LOG));
    v = js_undef(); v.t = JV_OBJ; v.o = console; js_env_def(js_global, "console", v, 0);
    document = js_obj_new(); js_obj_set(document, "write", js_native(JN_WRITE));
    v.t = JV_OBJ; v.o = document; js_env_def(js_global, "document", v, 0);
    math = js_obj_new();
    js_obj_set(math, "floor", js_native(JN_FLOOR));
    js_obj_set(math, "abs", js_native(JN_ABS));
    js_obj_set(math, "min", js_native(JN_MIN));
    js_obj_set(math, "max", js_native(JN_MAX));
    js_obj_set(math, "random", js_native(JN_RANDOM));
    js_obj_set(math, "PI", js_num(3));
    v.t = JV_OBJ; v.o = math; js_env_def(js_global, "Math", v, 0);
    js_env_def(js_global, "parseInt", js_native(JN_PARSEINT), 0);
    js_env_def(js_global, "String", js_native(JN_STRING), 0);
    js_env_def(js_global, "Number", js_native(JN_NUMBER), 0);
    js_env_def(js_global, "alert", js_native(JN_ALERT), 0);
    js_env_def(js_global, "undefined", js_undef(), 0);
    js_env_def(js_global, "null", js_nullv(), 0);
    js_rng = ticks ? ticks : 1u;
}

static void js_reset(void) {
    js_heap_used = 0;
    js_err[0] = 0;
    js_depth = 0;
    js_have_ret = js_have_brk = js_have_cont = 0;
    js_global = 0;
    if (!js_heap) {
        js_heap = (char *)kmalloc(8u * 1024u * 1024u);
        js_heap_cap = 8u * 1024u * 1024u;
    }
    js_init_builtins();
}

static int js_run_keep(const char *src, int len) {
    JsNode *prog;
    js_err[0] = 0;
    js_depth = 0;
    js_have_ret = js_have_brk = js_have_cont = 0;
    if (!js_global) js_reset();
    if (!src) src = "";
    if (len < 0) len = (int)kstrlen(src);
    js_src = src; js_src_n = len; js_pos = 0; js_line = 1;
    js_next();
    prog = js_parse_program();
    if (!prog || js_err[0]) return -1;
    js_eval(prog, js_global);
    if (js_err[0]) return -1;
    return 0;
}

static int js_run(const char *src, int len) {
    js_reset();
    return js_run_keep(src, len);
}

/* ================================================================== JS Console app */
#define JSC_LINES 200
#define JSC_COLS 96
#define JSC_HIST 32
#define JSC_IN 240

static char jsc_out[JSC_LINES][JSC_COLS];
static int jsc_nlines, jsc_scroll;
static char jsc_in[JSC_IN];
static int jsc_in_n;
static char jsc_hist[JSC_HIST][JSC_IN];
static int jsc_hn, jsc_hpos;
static int jsc_cw, jsc_ch;

static void jsc_append_line(const char *s) {
    int i, n;
    if (!s) return;
    while (*s) {
        n = 0;
        while (s[n] && s[n] != '\n' && n < JSC_COLS - 1) n++;
        if (jsc_nlines < JSC_LINES) {
            for (i = 0; i < n; i++) jsc_out[jsc_nlines][i] = s[i];
            jsc_out[jsc_nlines][n] = 0;
            jsc_nlines++;
        } else {
            for (i = 1; i < JSC_LINES; i++) {
                int j; for (j = 0; j < JSC_COLS; j++) jsc_out[i - 1][j] = jsc_out[i][j];
            }
            for (i = 0; i < n; i++) jsc_out[JSC_LINES - 1][i] = s[i];
            jsc_out[JSC_LINES - 1][n] = 0;
        }
        s += n;
        if (*s == '\n') s++;
        else if (*s) { /* wrap long line */ }
        else break;
    }
    jsc_scroll = 0;
}

static void jsc_out_fn(const char *s) { jsc_append_line(s); }

static void jsc_clear_out(void) {
    int i;
    jsc_nlines = 0; jsc_scroll = 0;
    for (i = 0; i < JSC_LINES; i++) jsc_out[i][0] = 0;
}

static const char *jsc_demo =
    "function fib(n) {\n"
    "  if (n < 2) return n;\n"
    "  return fib(n - 1) + fib(n - 2);\n"
    "}\n"
    "console.log('fib(10) =', fib(10));\n"
    "var nums = [1, 2, 3, 4, 5];\n"
    "console.log('squares:', nums.map(x => x * x));\n"
    "console.log('evens:', nums.filter(x => x % 2 == 0));\n"
    "var person = { name: 'Tenketsu', ver: 1 };\n"
    "console.log('hello from', person.name);\n"
    "function makeCounter() {\n"
    "  var c = 0;\n"
    "  return function() { c = c + 1; return c; };\n"
    "}\n"
    "var counter = makeCounter();\n"
    "console.log('counter', counter(), counter(), counter());\n";

static void jsc_banner(void) {
    jsc_clear_out();
    jsc_append_line("TenketsuJS 0.1 ready.");
    jsc_append_line("Numbers are 32-bit integers; division truncates.");
    jsc_append_line("Try: 1 + 2   or click Run example");
}

static void jsc_open(void) {
    jsc_in[0] = 0; jsc_in_n = 0; jsc_hpos = -1;
    js_out = jsc_out_fn;
    js_repl_print = 1;
    js_reset();
    jsc_banner();
}

static void jsc_run_line(const char *line) {
    char show[JSC_IN + 4];
    if (!line || !line[0]) return;
    scpy(show, "> ", JSC_IN + 4); scat(show, line);
    jsc_append_line(show);
    if (jsc_hn < JSC_HIST) { scpy(jsc_hist[jsc_hn], line, JSC_IN); jsc_hn++; }
    else {
        int i; for (i = 1; i < JSC_HIST; i++) scpy(jsc_hist[i - 1], jsc_hist[i], JSC_IN);
        scpy(jsc_hist[JSC_HIST - 1], line, JSC_IN);
    }
    jsc_hpos = -1;
    js_out = jsc_out_fn;
    js_repl_print = 1;
    if (js_run_keep(line, (int)kstrlen(line)) < 0) {
        if (js_err[0]) jsc_append_line(js_err);
        else jsc_append_line("error");
    }
}

static void jsc_run_demo(void) {
    js_out = jsc_out_fn;
    js_repl_print = 0;
    jsc_append_line("> (run example)");
    js_reset();
    if (js_run_keep(jsc_demo, (int)kstrlen(jsc_demo)) < 0) {
        if (js_err[0]) jsc_append_line(js_err);
    }
    js_repl_print = 1;
}

static void jsc_draw(int x, int y, int w, int h) {
    int pad = 16, hdr = 52, btn_h = 28, input_h = 36;
    int out_y, out_h, lh = F_MONO.h, vis, start, i, yy;
    jsc_cw = w; jsc_ch = h;

    ftext(x + pad, y + 12, "TenketsuJS 0.1 - JavaScript engine written from scratch (integers only for now)", C_TXT, &F_SM);
    button(x + pad, y + 34, 110, btn_h, "Run example", 1);
    button(x + pad + 120, y + 34, 70, btn_h, "Clear", 0);

    out_y = hdr;
    out_h = h - hdr - input_h - 20;
    rrect(x + pad, y + out_y, w - 2 * pad, out_h, 12, C_PANEL, 230);

    vis = (out_h - 16) / lh;
    if (vis < 1) vis = 1;
    start = jsc_nlines - vis - jsc_scroll;
    if (start < 0) start = 0;
    yy = y + out_y + 8;
    for (i = 0; i < vis && start + i < jsc_nlines; i++) {
        ftext(x + pad + 10, yy, jsc_out[start + i], C_TXT, &F_MONO);
        yy += lh;
    }

    rrect(x + pad, y + h - input_h - 12, w - 2 * pad, input_h, 12, C_PANEL, 230);
    if (jsc_in_n)
        ftext(x + pad + 12, y + h - input_h - 4, jsc_in, C_TXT, &F_MONO);
    else
        ftext(x + pad + 12, y + h - input_h - 4, "enter JavaScript...", C_FAINT, &F_MONO);
}

static void jsc_mouse(int lx, int ly, int kind) {
    if (kind != 1) return;
    if (inr(lx, ly, 16, 34, 110, 28)) { jsc_run_demo(); return; }
    if (inr(lx, ly, 136, 34, 70, 28)) { jsc_banner(); js_reset(); return; }
    /* scroll via click in output: upper half up, lower down */
    {
        int out_y = 52, out_h = jsc_ch - 52 - 36 - 20;
        if (inr(lx, ly, 16, out_y, jsc_cw - 32, out_h)) {
            if (ly < out_y + out_h / 2) jsc_scroll++;
            else if (jsc_scroll > 0) jsc_scroll--;
        }
    }
}

static void jsc_key(char c) {
    if (c == K_UP) {
        if (jsc_hn <= 0) return;
        if (jsc_hpos < 0) jsc_hpos = jsc_hn - 1;
        else if (jsc_hpos > 0) jsc_hpos--;
        scpy(jsc_in, jsc_hist[jsc_hpos], JSC_IN);
        jsc_in_n = (int)kstrlen(jsc_in);
        return;
    }
    if (c == K_DOWN) {
        if (jsc_hpos < 0) return;
        if (jsc_hpos < jsc_hn - 1) {
            jsc_hpos++;
            scpy(jsc_in, jsc_hist[jsc_hpos], JSC_IN);
            jsc_in_n = (int)kstrlen(jsc_in);
        } else {
            jsc_hpos = -1; jsc_in[0] = 0; jsc_in_n = 0;
        }
        return;
    }
    if (c == '\n') {
        jsc_run_line(jsc_in);
        jsc_in[0] = 0; jsc_in_n = 0;
        return;
    }
    if (c == '\b') {
        if (jsc_in_n > 0) { jsc_in_n--; jsc_in[jsc_in_n] = 0; }
        return;
    }
    if (c >= 32 && c < 127 && jsc_in_n < JSC_IN - 1) {
        jsc_in[jsc_in_n++] = c; jsc_in[jsc_in_n] = 0;
    }
}

static void jsc_tick(void) { }

static const ExtApp EXT_J[1] = {
    { "JavaScript", "javascript", "TenketsuJS console (integers)", 640, 460, 0, 0xFACC15, 0xA16207, "JS",
      jsc_open, jsc_draw, jsc_mouse, jsc_key, jsc_tick }
};
